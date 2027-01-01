#include "fullgame.h"

#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

// the timer's visits and splits, and the runs it compares them with and keeps.
namespace p2sr::fullgame {
	// -- the store --

	// it comes from the store's cache: read once as a run starts, never per tick.
	void Timer::load_comparison( const chapter_setup_t& setup ) {
		m_pb_ticks       = no_time;
		m_pb_split_count = 0;
		m_gold_count     = 0;

		// what the store has for this category and setup.
		Store* store = m_sources.m_store;
		if( !store )
			return;

		const char* map = m_category->m_first_map;
		char        key[ max_store_category ];
		store_category( *m_category, key, sizeof( key ), setup );

		// the PB, its splits and the golds.
		chamber_stats_t stats{ };
		if( store->chamber( map, key, stats ) )
			m_pb_ticks = stats.m_pb_ticks;

		m_pb_split_count = store->pb_splits( map, key, m_pb_splits.data( ), m_pb_splits.size( ) );
		m_gold_count     = store->gold_splits( map, key, m_golds.data( ), m_golds.size( ) );
	}

	void Timer::store_run( attempt_result_t result, std::int32_t ticks ) {
		Store* store = m_sources.m_store;
		if( !store )
			return;

		// the run.
		attempt_t attempt{ };
		copy_text( attempt.m_map, m_category->m_first_map );
		store_category( *m_category, attempt.m_category, sizeof( attempt.m_category ), m_run_setup );
		attempt.m_result      = result;
		attempt.m_ticks       = ticks;
		attempt.m_started_at  = m_started_at;
		attempt.m_coop        = m_run_coop;
		attempt.m_practice    = m_practice;
		attempt.m_reconnected = m_reconnected;

		// and its splits.
		std::array< split_t, max_store_splits > splits{ };

		for( std::size_t index = 0; index < m_split_count; ++index )
			splits[ index ] = m_splits[ index ].m_split;

		store->record_attempt( attempt, splits.data( ), m_split_count );
	}

	// -- the visits --

	run_rules_t Timer::rules( ) const noexcept {
		run_rules_t rules{ };
		rules.m_category       = m_category;
		rules.m_start          = m_run_start;
		rules.m_setup          = m_run_setup;
		rules.m_chapter_splits = m_chapter_splits;
		rules.m_loads_count    = !m_load_removal;
		rules.m_coop_levels    = m_category->m_coop && coop_events( );
		rules.m_followed       = m_following;

		return rules;
	}

	void Timer::forget_marks( ) {
		m_practice          = false;
		m_reconnected       = false;
		m_not_legal         = 0;
		m_skipped_map       = false;
		m_furthest_map[ 0 ] = '\0';
		m_visited.reset( );
	}

	// a run goes on. from a level to the next there is no menu, so one in between was a lost connection, or the player left.
	void Timer::note_reconnect( ) noexcept {
		if( m_from_menu && m_category->m_session == session_t::coop )
			m_reconnected = true;
	}

	void Timer::reach_map( bool allow_skip ) {
		if( !allow_skip && skips_to( m_furthest_map, m_map ) )
			m_skipped_map = true;

		if( furthest_map( *m_category, m_furthest_map, m_map ) == m_map )
			copy_text( m_furthest_map, m_map );
	}

	void Timer::visit_level( ) {
		// one that was there as its map loaded is noted already (on_map_loaded).
		reach_map( false );

		if( !m_category->m_required_courses )
			return;

		// a hub visit can start any course. keep the chambers already played across those visits.
		if( const cm_map_t* chamber = find_cm_map( m_map ) )
			m_visited[ chamber - cm_maps ] = true;
	}

	void Timer::start_history( bool goes_on ) {
		// a guest that comes back takes the run's splits anew, but was in its levels only once.
		if( !goes_on )
			m_history = { };

		m_history.m_offset = m_level_ticks;
		m_history.m_splits = 0;
		m_history.m_over   = "";
		m_counted_before   = 0;
	}

	void Timer::end_visit( std::int32_t ticks, std::int32_t total, visit_end_t how ) {
		visit_t visit{ };
		copy_text( visit.m_map, m_map );
		visit.m_end   = how;
		visit.m_split = m_history.m_splits;
		visit.m_ticks = ticks;
		visit.m_total = total;

		// a finish splits first, and the last split is this level's.
		if( m_state == timer::timer_state_t::finished && visit.m_split > 0 )
			--visit.m_split;

		add_visit( m_history, visit, wakeup_paused_ticks( ) );
	}

	std::int32_t Timer::followed_visit( std::int32_t ticks ) const noexcept {
		return m_counted_before + std::max( ticks - m_count_ticks, 0 );
	}

	void Timer::end_last_visit( std::int32_t total ) {
		if( !m_in_level )
			return;

		// a followed one counted up to its last frame.
		if( m_following && m_counting )
			end_visit( followed_visit( m_ticks ), total, visit_end_t::run_over );
		else if( !m_following && m_own_map )
			end_visit( total - m_level_ticks - extra_ticks( ), total, visit_end_t::run_over );
	}

	// -- the splits --

	void Timer::map_split( const char* map, std::int32_t ticks ) {
		if( m_chapter_splits ) {
			// a map outside every chapter belongs to the one played before it.
			const std::uint8_t chapter = map_chapter( map );
			if( chapter == 0 || chapter == m_segment_chapter )
				return;

			segment_split( ticks );
			m_segment_chapter = chapter;
		}
		else
			segment_split( ticks );

		// the next split begins here.
		copy_text( m_segment_map, map );
	}

	void Timer::segment_split( std::int32_t ticks ) {
		char name[ max_store_split_name ];

		if( m_chapter_splits )
			chapter_split_name( m_segment_chapter, m_category->m_coop, m_segment_map, name, sizeof( name ) );
		else
			map_split_name( m_segment_map, name, sizeof( name ) );

		split( name, ticks );
	}

	void Timer::split( const char* name, std::int32_t ticks ) {
		++m_history.m_splits;

		if( m_split_count >= m_splits.size( ) )
			return;

		// the run's time, and this segment's since the split before.
		const std::int32_t before = m_split_count == 0 ? 0 : m_splits[ m_split_count - 1 ].m_split.m_ticks;

		timer::live_split_t& live = m_splits[ m_split_count ];
		live                      = { };
		unique_split_name( m_splits.data( ), m_split_count, name, live.m_split.m_name, sizeof( live.m_split.m_name ) );
		live.m_split.m_ticks = ticks;
		live.m_segment       = ticks - before;

		// how it compares with the PB and the best segment.
		const split_t* pb   = timer::find_split( m_pb_splits.data( ), m_pb_split_count, live.m_split.m_name );
		const split_t* gold = timer::find_split( m_golds.data( ), m_gold_count, live.m_split.m_name );

		live.m_pb_delta = pb ? timer::delta( ticks, pb->m_ticks ) : no_time;
		live.m_gold     = gold ? gold->m_ticks : no_time;
		live.m_new_gold = timer::beats_gold( live.m_segment, live.m_gold );

		++m_split_count;

		// a watched run's splits are never sent.
		if( !m_sources.m_events || m_watching )
			return;

		timer_split_event_t event{ };
		event.m_timer   = timer_kind_t::fullgame;
		event.m_name    = live.m_split.m_name;
		event.m_index   = static_cast< std::int32_t >( m_split_count - 1 );
		event.m_ticks   = ticks;
		event.m_segment = live.m_segment;
		event.m_trigger = false;  // fullgame splits come from map or chapter changes, never from split triggers
		m_sources.m_events->dispatch( event );
	}

	std::int32_t Timer::sum_of_best( ) const noexcept {
		const std::size_t counted = counts( ) ? m_split_count : 0;

		// the PB's splits are the route.
		if( m_pb_split_count > 0 )
			return timer::sum_of_best( m_pb_splits.data( ), m_pb_split_count, m_golds.data( ), m_gold_count,
			                           m_splits.data( ), counted );

		// without a PB, a first run's own once it finished.
		if( m_state != timer::timer_state_t::finished )
			return no_time;

		return timer::finished_sum_of_best( m_golds.data( ), m_gold_count, m_splits.data( ), counted );
	}
}
