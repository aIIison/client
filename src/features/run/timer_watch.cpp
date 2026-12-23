#include "run/timer.h"

#include "text.h"

#include <algorithm>

// a challenge mode demo's run on the timer, shown as a live attempt is.
namespace p2sr::timer {
	std::size_t splits_reached( const split_t* splits, std::size_t count, std::int32_t ticks ) noexcept {
		std::size_t reached = 0;
		while( splits && reached < count && splits[ reached ].m_ticks <= ticks )
			++reached;

		return reached;
	}

	bool Timer::watch( const char* map, watched_poll_fn_t poll, void* poll_context ) {
		if( !map || !map[ 0 ] || !m_enabled.load( std::memory_order_relaxed ) )
			return false;

		// a live attempt still running ends as the level's end would end it.
		if( m_state == timer_state_t::running && !m_watching )
			end_running( );

		// nothing of the last watch stays.
		m_watching           = true;
		m_watch_seen         = false;
		m_watch_base         = 0;
		m_watch_idle         = 0;
		m_watch_offset       = 0;
		m_watch_ticks        = no_time;
		m_watch_split_count  = 0;
		m_watch_start        = no_time;
		m_watch_poll         = poll;
		m_watch_poll_context = poll_context;
		m_saved              = false;

		// the chamber's PB, golds and comparison as they are now: the demo
		// may be of the attempt that just set them.
		copy_text( m_map, map );
		clear( );
		load_pb( );
		pick_pb( );
		load_comparison( );

		return true;
	}

	bool Timer::set_watched_run( const watched_run_t& run ) {
		if( !m_watching )
			return false;

		// its clock and its splits.
		m_watch_offset      = run.m_offset;
		m_watch_ticks       = run.m_ticks;
		m_watch_start       = run.m_start_tick;
		m_watch_split_count = run.m_splits ? std::min( run.m_split_count, m_watch_splits.size( ) ) : 0;
		std::copy_n( run.m_splits, m_watch_split_count, m_watch_splits.data( ) );

		// the splits are taken again at the next frame.
		m_split_count = 0;
		update_checkpoints( );
		++m_revision;

		return true;
	}

	void Timer::stop_watching( ) {
		if( !m_watching )
			return;

		m_watching          = false;
		m_watch_split_count = 0;
		m_watch_poll        = nullptr;
		m_state             = timer_state_t::idle;
		m_ticks             = 0;
		m_split_count       = 0;
		update_checkpoints( );
		++m_revision;
	}

	void Timer::follow_watch( const game_state_t& state ) {
		// the splits, once the demo's reader has them.
		watched_run_t run{ };
		if( m_watch_poll && m_watch_poll( m_watch_poll_context, run ) ) {
			m_watch_poll = nullptr;
			set_watched_run( run );
		}

		// a seek back stops playback and loads the map again; only a longer
		// stop (the demo's end, or a demo that never started) ends the watch.
		if( !state.m_demo_playback || state.m_loading ) {
			if( !state.m_loading && ++m_watch_idle > ( m_watch_seen ? watch_gap_frames : watch_start_frames ) )
				stop_watching( );

			return;
		}

		// the game's tick during playback is the demo's own: counted from
		// the first frame shown, it holds through a seek back.
		m_watch_idle = 0;

		if( !m_watch_seen ) {
			m_watch_seen = true;
			m_watch_base = state.m_tick;
		}

		// the run's own start tick says the time, when it is known.
		if( m_watch_start != no_time ) {
			show_watched( state.m_tick - m_watch_start );
			return;
		}

		const std::int32_t position = state.m_tick - m_watch_base;
		show_watched( ( position > 0 ? position : 0 ) + m_watch_offset );
	}

	void Timer::show_watched( std::int32_t ticks ) {
		// at the end the run's final time shows.
		const bool         finished = m_watch_ticks != no_time && ticks >= m_watch_ticks - watch_end_ticks;
		const std::int32_t shown    = finished ? m_watch_ticks : std::max( ticks, 0 );

		// the splits change only when one is reached, or a rewind went back
		// past one: then they are taken again from the first.
		const std::size_t reached = splits_reached( m_watch_splits.data( ), m_watch_split_count, shown );
		const bool        changed = reached != m_split_count;

		if( reached < m_split_count )
			m_split_count = 0;

		while( m_split_count < reached ) {
			measure_split( m_watch_splits[ m_split_count ].m_name, m_watch_splits[ m_split_count ].m_ticks );
			++m_split_count;
		}

		if( changed )
			update_checkpoints( );

		m_state = finished ? timer_state_t::finished : timer_state_t::running;
		m_ticks = shown;
	}
}
