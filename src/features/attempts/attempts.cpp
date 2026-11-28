#include "attempts.h"

#include "cm_maps.h"

#include <algorithm>

namespace p2sr::attempts {
	std::int32_t median_ticks( const std::int32_t* ticks, std::size_t count ) noexcept {
		if( !ticks || count == 0 || count > max_store_history )
			return no_time;

		std::array< std::int32_t, max_store_history > sorted{ };
		std::copy( ticks, ticks + count, sorted.begin( ) );
		std::sort( sorted.begin( ), sorted.begin( ) + static_cast< std::ptrdiff_t >( count ) );

		const std::size_t middle = count / 2;
		if( count % 2 )
			return sorted[ middle ];

		return static_cast< std::int32_t >( ( static_cast< std::int64_t >( sorted[ middle - 1 ] ) + sorted[ middle ] + 1 ) / 2 );
	}

	bool build_graph( const std::int32_t* ticks, std::size_t count, std::int32_t pb_ticks, history_graph_t& graph ) noexcept {
		graph = { };
		if( !ticks || count == 0 )
			return false;

		// the newest bars, still oldest first.
		const std::size_t   shown       = std::min( count, max_graph_bars );
		const std::int32_t* first       = ticks + ( count - shown );
		const auto [ fastest, slowest ] = std::minmax_element( first, first + shown );

		// the PB is the floor even when its attempt is older than the bars.
		const std::int32_t floor = pb_ticks != no_time && pb_ticks < *fastest ? pb_ticks : *fastest;
		const std::int32_t range = *slowest - floor;
		bool               marked{ };
		for( std::size_t index = 0; index < shown; ++index ) {
			graph_bar_t& bar = graph.m_bars[ index ];
			bar.m_ticks      = first[ index ];
			bar.m_height     = range > 0 ? static_cast< float >( bar.m_ticks - floor ) / static_cast< float >( range ) : 0.0f;

			// a tie never beats the PB, so the oldest bar with its time is it.
			bar.m_pb = !marked && bar.m_ticks == pb_ticks;
			marked   = marked || bar.m_pb;
		}
		graph.m_count        = shown;
		graph.m_median_ticks = median_ticks( first, shown );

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

	void count_attempt( chamber_session_t& chamber, attempt_result_t result, std::int32_t ticks, std::size_t segment ) noexcept {
		count_attempt( chamber.m_counts, result, segment );
		if( result != attempt_result_t::finished || ticks == no_time || ticks < 0 )
			return;

		chamber.m_recent[ chamber.m_timed % max_session_times ] = ticks;
		chamber.m_total_ticks += ticks;
		++chamber.m_timed;
		if( chamber.m_best_ticks == no_time || ticks < chamber.m_best_ticks )
			chamber.m_best_ticks = ticks;
	}

	std::uint32_t finish_rate( const attempt_counts_t& counts ) noexcept {
		if( counts.m_attempts == 0 )
			return 0;

		return static_cast< std::uint32_t >( static_cast< std::uint64_t >( counts.m_finished ) * 100 / counts.m_attempts );
	}

	std::int32_t mean_ticks( const chamber_session_t& chamber ) noexcept {
		if( chamber.m_timed == 0 )
			return no_time;

		return static_cast< std::int32_t >( ( chamber.m_total_ticks + chamber.m_timed / 2 ) / chamber.m_timed );
	}

	std::int32_t median_ticks( const chamber_session_t& chamber ) noexcept {
		// the ring's order doesn't matter to a median.
		return median_ticks( chamber.m_recent.data( ), std::min< std::size_t >( chamber.m_timed, max_session_times ) );
	}

	// ---- SessionStats -----------------------------------------------------------

	SessionStats::~SessionStats( ) {
		remove( );
	}

	bool SessionStats::install( const session_sources_t& sources ) {
		if( !sources.m_events || !sources.m_timer )
			return false;

		remove( );
		m_sources = sources;
		m_chambers.assign( cm_map_count * 2, chamber_session_t{ } );

		Events&    events = *m_sources.m_events;
		const bool added  = events.add_listener< cm_timer_start_event_t >( &on_start, this ) && events.add_listener< cm_timer_stop_event_t >( &on_stop, this ) &&
		                   events.add_listener< restart_event_t >( &on_restart, this ) && events.add_listener< level_end_event_t >( &on_level_end, this ) &&
		                   events.add_listener< mode_changed_event_t >( &on_mode_changed, this );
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
		const std::size_t index = chamber_index( map, practice );
		return index < m_chambers.size( ) ? &m_chambers[ index ] : nullptr;
	}

	std::size_t SessionStats::chamber_index( const char* map, bool practice ) const noexcept {
		const cm_map_t* found = map ? find_cm_map( map ) : nullptr;
		if( !found || m_chambers.empty( ) )
			return m_chambers.size( );

		return static_cast< std::size_t >( found - cm_maps ) * 2 + ( practice ? 1 : 0 );
	}

	void SessionStats::on_start( void* context, const cm_timer_start_event_t& ) {
		auto* stats = static_cast< SessionStats* >( context );

		// a start while running: the timer ends that attempt as a reset.
		if( stats->running( ) )
			stats->end( attempt_result_t::reset, stats->m_sources.m_timer->ticks( ) );
		stats->m_practice = stats->m_practice_mode;
	}

	void SessionStats::on_stop( void* context, const cm_timer_stop_event_t& event ) {
		auto* stats = static_cast< SessionStats* >( context );
		if( stats->running( ) )
			stats->end( event.m_finished ? attempt_result_t::finished : attempt_result_t::reset, event.m_ticks );
	}

	void SessionStats::on_restart( void* context, const restart_event_t& ) {
		auto* stats = static_cast< SessionStats* >( context );
		if( stats->running( ) )
			stats->end( attempt_result_t::reset, stats->m_sources.m_timer->ticks( ) );
	}

	void SessionStats::on_level_end( void* context, const level_end_event_t& ) {
		auto* stats = static_cast< SessionStats* >( context );
		if( stats->running( ) )
			stats->end( attempt_result_t::reset, stats->m_sources.m_timer->ticks( ) );
	}

	void SessionStats::on_mode_changed( void* context, const mode_changed_event_t& event ) {
		auto* stats = static_cast< SessionStats* >( context );

		// the timer's rule: an attempt that touched practice mode is a practice one.
		stats->m_practice_mode = event.m_mode == run_mode_t::practice;
		if( stats->running( ) )
			stats->m_practice = stats->m_practice || stats->m_practice_mode;
	}

	void SessionStats::end( attempt_result_t result, std::int32_t ticks ) {
		// the timer records an attempt only on a known map.
		const timer::Timer& timer = *m_sources.m_timer;
		if( !timer.map( )[ 0 ] )
			return;

		const std::size_t segment = timer.split_count( );
		count_attempt( m_session[ m_practice ? 1 : 0 ], result, segment );
		if( const std::size_t index = chamber_index( timer.map( ), m_practice ); index < m_chambers.size( ) )
			count_attempt( m_chambers[ index ], result, ticks, segment );
		++m_revision;
	}
}
