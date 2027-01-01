#include "fullgame.h"

#include "text.h"

#include <algorithm>
#include <cstring>

// a fullgame run's demos on the timer, shown as a live run is: its time from the demos' own ticks (the rules
// time a run by its demos, so loads add nothing), a split on each map change and the final one at its end.
// the coop level events don't fire in a demo, so a coop level counts all its demo.
namespace p2sr::fullgame {
	bool Timer::watch( watched_poll_fn_t poll, void* context, const watch_bounds_t& bounds ) {
		if( !poll || !installed( ) || !enabled( ) )
			return false;

		// a live run still going ends, a coop host's too.
		if( running( ) ) {
			end( attempt_result_t::reset, m_ticks, "a watched run" );
			m_following = false;
		}

		back_to_own_category( );

		m_state         = timer::timer_state_t::idle;
		m_ticks         = 0;
		m_watching      = true;
		m_watch_poll    = poll;
		m_watch_context = context;
		m_watch_bounds  = bounds;

		load_comparison( setup( ) );

		// every demo's split, from a replay through them all.
		const std::size_t demos = bounds.m_times.size( );
		m_watch_splits.assign( demos, no_time );
		replay_watch( demos );

		// and the end's.
		if( m_watch_end != no_time ) {
			const std::size_t splits = m_split_count;
			segment_split( bounds.m_start_ticks + m_watch_end );

			if( m_split_count > splits )
				m_watch_splits[ static_cast< std::size_t >( bounds.m_end_demo ) ] =
				    m_splits[ m_split_count - 1 ].m_split.m_ticks;
		}

		// back to the first demo's start.
		m_watch_map[ 0 ] = '\0';
		m_watch_end      = no_time;
		m_watch_ended    = false;
		m_watch_demo     = static_cast< std::size_t >( -1 );  // so demo 0 comes next
		m_split_count    = 0;

		return true;
	}

	void Timer::stop_watching( ) {
		if( !m_watching )
			return;

		m_watching    = false;
		m_watch_poll  = nullptr;
		m_ticks       = 0;
		m_split_count = 0;
	}

	void Timer::follow_watch( const game_state_t& state ) {
		// do the demos still play?
		watched_t run{ };
		if( !m_watch_poll( m_watch_context, run ) ) {
			stop_watching( );
			return;
		}

		if( !state.m_demo_playback || state.m_loading || !state.m_map[ 0 ] )
			return;

		// a jump to any demo but the next: the splits before it.
		if( run.m_demo != m_watch_demo && run.m_demo != m_watch_demo + 1 )
			replay_watch( run.m_demo );

		m_watch_demo = run.m_demo;

		// the list's time where the demo begins (carried) and now (ticks). the run's time is start more.
		const watch_bounds_t& bounds  = m_watch_bounds;
		const std::int32_t    start   = bounds.m_start_ticks;
		std::int32_t          carried = 0;
		std::int32_t          ticks   = run.m_tick;

		if( run.m_demo < bounds.m_times.size( ) ) {
			const demo_time_t& time = bounds.m_times[ run.m_demo ];
			carried                 = time.m_before;
			ticks                   = carried + std::clamp( run.m_tick - time.m_skip, 0, time.m_ticks );
		}

		// is the run over by now?
		if( bounds.m_end_demo >= 0 && run.m_demo == static_cast< std::size_t >( bounds.m_end_demo ) )
			m_watch_end = carried + bounds.m_end_tick;

		const bool ended = m_watch_end != no_time && ticks >= m_watch_end - timer::watch_end_ticks;

		// a new map splits where its demo begins, as the live run splits on a map change.
		if( std::strcmp( m_watch_map, state.m_map ) != 0 )
			watch_map( state.m_map, start + carried, !ended );

		// the end splits too, as the live run's end rule does; a seek back before it takes that split back.
		if( ended != m_watch_ended ) {
			m_watch_ended = ended;

			if( ended )
				segment_split( start + m_watch_end );
			else if( m_split_count > 0 )
				--m_split_count;
		}

		// past the end the final time holds.
		m_ticks = start + ( ended ? m_watch_end : ticks );
	}

	void Timer::watch_map( const char* map, std::int32_t ticks, bool split ) {
		if( !m_watch_map[ 0 ] ) {
			copy_text( m_segment_map, map );
			m_segment_chapter = map_chapter( map );
		}
		else if( split )
			map_split( map, ticks );

		copy_text( m_watch_map, map );
	}

	void Timer::replay_watch( std::size_t demo ) {
		const watch_bounds_t& bounds = m_watch_bounds;
		const std::size_t     demos  = bounds.m_times.size( );

		// the demo the run ends in; past them all when they don't show it.
		const std::size_t end = bounds.m_end_demo >= 0 ? static_cast< std::size_t >( bounds.m_end_demo ) : demos;

		// from the start of the run, with its end known when demo is past it.
		m_split_count    = 0;
		m_watch_map[ 0 ] = '\0';
		m_watch_ended    = false;
		m_watch_end      = no_time;

		if( demo > end && end < demos )
			m_watch_end = bounds.m_times[ end ].m_before + bounds.m_end_tick;

		for( std::size_t at = 0; at <= demo && at <= end && at < demos; ++at ) {
			const demo_time_t& time = bounds.m_times[ at ];
			if( time.m_map.empty( ) || time.m_map == m_watch_map )
				continue;

			const std::size_t splits = m_split_count;
			watch_map( time.m_map.c_str( ), bounds.m_start_ticks + time.m_before, true );

			// the split goes to the demo it ends in: the one before this.
			if( m_split_count > splits && at - 1 < m_watch_splits.size( ) )
				m_watch_splits[ at - 1 ] = m_splits[ m_split_count - 1 ].m_split.m_ticks;
		}
	}
}
