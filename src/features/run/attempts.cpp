#include "attempts.h"

#include "callback.h"

#include <algorithm>
#include <cstdio>

// the history graph of a chamber, and what this session's attempts add up to.
namespace p2sr::attempts {
	std::int32_t median_ticks( const std::int32_t* ticks, std::size_t count ) noexcept {
		if( !ticks || count == 0 || count > max_store_history )
			return no_time;

		// sort a copy.
		std::array< std::int32_t, max_store_history > sorted{ };
		std::copy( ticks, ticks + count, sorted.begin( ) );
		std::sort( sorted.begin( ), sorted.begin( ) + static_cast< std::ptrdiff_t >( count ) );

		// the middle one, or the two middle ones' average.
		const std::size_t middle = count / 2;

		if( count % 2 )
			return sorted[ middle ];

		return static_cast< std::int32_t >(
		    ( static_cast< std::int64_t >( sorted[ middle - 1 ] ) + sorted[ middle ] + 1 ) / 2 );
	}

	bool build_graph( const std::int32_t* ticks, std::size_t count, std::int32_t pb_ticks,
	                  history_graph_t& graph ) noexcept {
		graph = { };

		if( !ticks || count == 0 )
			return false;

		// the newest bars, still oldest first.
		const std::size_t   shown       = std::min( count, max_graph_bars );
		const std::int32_t* first       = ticks + ( count - shown );
		const auto [ fastest, slowest ] = std::minmax_element( first, first + shown );

		// the PB is the floor even when its attempt is older than the bars.
		const std::int32_t base  = pb_ticks != no_time && pb_ticks < *fastest ? pb_ticks : *fastest;
		const std::int32_t range = *slowest - base;
		bool               marked{ };

		for( std::size_t index = 0; index < shown; ++index ) {
			graph_bar_t& bar = graph.m_bars[ index ];
			bar.m_ticks      = first[ index ];
			bar.m_height     = range > 0 ? static_cast< float >( bar.m_ticks - base ) / static_cast< float >( range )
			                             : 0.0f;

			// a tie never beats the PB, so the oldest bar with its time is it.
			bar.m_pb = !marked && bar.m_ticks == pb_ticks;
			marked   = marked || bar.m_pb;
		}

		graph.m_count = shown;

		return true;
	}

	bool chamber_graph( const Store& store, const char* map, const char* category, history_graph_t& graph ) {
		std::array< std::int32_t, max_graph_bars > ticks{ };
		const std::size_t                          count = store.history( map, category, ticks.data( ), ticks.size( ) );
		chamber_stats_t                            stats{ };
		store.chamber( map, category, stats );

		return build_graph( ticks.data( ), count, stats.m_pb_ticks, graph );
	}

	void count_attempt( attempt_counts_t& counts, attempt_result_t result, std::size_t segment ) noexcept {
		++counts.m_attempts;

		if( result == attempt_result_t::finished )
			++counts.m_finished;
		else
			++counts.m_resets[ std::min( segment, reset_segment_count - 1 ) ];
	}

	void count_attempt( chamber_session_t& chamber, attempt_result_t result, std::int32_t ticks,
	                    std::size_t segment ) noexcept {
		count_attempt( chamber.m_counts, result, segment );

		// a finished one has a time to keep.
		if( result != attempt_result_t::finished || ticks == no_time || ticks < 0 )
			return;

		chamber.m_recent[ chamber.m_timed % max_session_times ] = ticks;
		++chamber.m_timed;

		// the best so far?
		if( chamber.m_best_ticks == no_time || ticks < chamber.m_best_ticks )
			chamber.m_best_ticks = ticks;
	}

	std::int32_t median_ticks( const chamber_session_t& chamber ) noexcept {
		// the ring's order doesn't matter to a median.
		return median_ticks( chamber.m_recent.data( ), std::min< std::size_t >( chamber.m_timed, max_session_times ) );
	}

	// -- SessionStats --

	SessionStats::SessionStats( ) : SelfAdding{ "session_attempts", stage_t::timer } {
		needs< timer::Timer >( );
	}

	SessionStats::~SessionStats( ) {
		remove( );
	}

	void SessionStats::install( ) {
		if( !install( { &events( ), &get< timer::Timer >( ) } ) )
			fail( "there is no room for its listeners" );
	}

	// as the attempt HUD and the CM browser show them.
	std::string SessionStats::status( ) const {
		const attempt_counts_t& runs     = session( false );
		const attempt_counts_t& practice = session( true );

		char line[ 160 ];
		std::snprintf( line, sizeof( line ),
		               "session attempts: run %u (%u finished, %u reset), practice %u (%u finished, %u reset)",
		               static_cast< unsigned >( runs.m_attempts ), static_cast< unsigned >( runs.m_finished ),
		               static_cast< unsigned >( runs.m_attempts - runs.m_finished ),
		               static_cast< unsigned >( practice.m_attempts ), static_cast< unsigned >( practice.m_finished ),
		               static_cast< unsigned >( practice.m_attempts - practice.m_finished ) );

		return line;
	}

	bool SessionStats::install( const session_sources_t& sources ) {
		if( !sources.m_events || !sources.m_timer )
			return false;

		remove( );
		m_sources = sources;
		m_chambers.clear( );

		Events& events = *m_sources.m_events;

		const bool added =
		    events.add_listener< timer_finish_event_t >( member_callback< &SessionStats::on_finish >, this ) &&
		    events.add_listener< timer_reset_event_t >( member_callback< &SessionStats::on_reset >, this );
		if( !added )
			remove( );

		return added;
	}

	void SessionStats::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		m_sources = { };
	}

	const chamber_session_t* SessionStats::chamber( const char* map, bool practice ) const noexcept {
		const auto found = m_chambers.find( { find_cm_map( map ), practice } );
		return found != m_chambers.end( ) ? &found->second : nullptr;
	}

	void SessionStats::on_finish( const timer_finish_event_t& event ) {
		if( event.m_timer == timer_kind_t::challenge_mode )
			end( attempt_result_t::finished, event.m_ticks );
	}

	void SessionStats::on_reset( const timer_reset_event_t& event ) {
		if( event.m_timer == timer_kind_t::challenge_mode )
			end( attempt_result_t::reset, event.m_ticks );
	}

	void SessionStats::end( attempt_result_t result, std::int32_t ticks ) {
		// the timer records an attempt only on a known map.
		const timer::Timer& timer = *m_sources.m_timer;
		if( !timer.map( )[ 0 ] )
			return;

		// for the session, and for its chamber when it has one.
		const std::size_t segment  = timer.split_count( );
		const bool        practice = timer.practice( );
		count_attempt( m_session[ practice ? 1 : 0 ], result, segment );

		if( const cm_map_t* map = find_cm_map( timer.map( ) ) )
			count_attempt( m_chambers[ { map, practice } ], result, ticks, segment );

		++m_revision;
	}
}
