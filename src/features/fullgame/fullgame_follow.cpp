#include "fullgame.h"

#include "text.h"

#include <algorithm>
#include <cstring>

// a coop guest's run: the host's, as the coop link sends it.
namespace p2sr::fullgame {
	bool Timer::follow_start( const char* category, std::int32_t tick, const run_id_t& id ) {
		const category_t* host_category = find_category( category, true );
		if( !host_category || !installed( ) || !enabled( ) )
			return false;

		// a new run of the host's resets the one going, followed or not.
		if( running( ) )
			end( attempt_result_t::reset, m_ticks, "the coop host's next run" );

		m_host_category = true;

		if( host_category != m_category ) {
			m_category = host_category;
			judge_map( );
			apply_rules( );
		}

		// start( ) takes the run to begin in a level, as a rule fires in one; the guest may still be loading.
		const bool in_level = m_in_level;
		m_host_starts       = true;
		m_host_run_id       = id;
		start( tick );
		m_host_starts = false;
		m_host_run_id = { };

		if( !running( ) ) {
			back_to_own_category( );
			return false;
		}

		m_in_level = in_level;

		// a guest that comes back may have missed the hub between two courses. a run of every chamber is judged by
		// them at its finish.
		if( m_category->m_required_courses )
			m_furthest_map[ 0 ] = '\0';

		// one that is still loading isn't on the host's map yet.
		if( m_in_level && m_own_map )
			visit_level( );

		// the host's run counts from its start tick: a coop course starts at the host's resume, any other run
		// after it.
		if( m_in_level ) {
			m_resumed     = true;
			m_resume_tick = tick;
		}

		// the category's start time at that tick, on the map the host started on.
		return follow_level( m_level_ticks, tick, m_category->m_first_map );
	}

	bool Timer::follow_level( std::int32_t ticks, std::int32_t tick, const char* map ) {
		if( !running( ) || !m_following )
			return false;

		// kept for the level the guest may still be loading.
		m_follow_set   = true;
		m_follow_ticks = ticks;
		m_follow_tick  = tick;
		copy_text( m_follow_map, map );

		if( m_in_level && !m_transitioned && host_counted( ) )
			follow_count( ticks, tick );

		return true;
	}

	bool Timer::follow_resume( std::int32_t ticks, std::int32_t tick, const char* map ) {
		if( !running( ) || !m_following )
			return false;

		// the host's resume is the level's, whenever the guest's own comes.
		if( m_in_level && !m_transitioned && std::strcmp( map, m_map ) == 0 ) {
			m_resumed     = true;
			m_resume_tick = tick;
		}

		return follow_level( ticks, tick, map );
	}

	bool Timer::follow_split( const char* name, std::int32_t ticks ) {
		if( !running( ) || !m_following )
			return false;

		if( !name || !name[ 0 ] )
			return false;

		split( name, ticks );

		// between levels the time stands at the host's.
		if( !m_counting )
			m_ticks = ticks;

		return true;
	}

	bool Timer::follow_id( const run_id_t& id ) {
		if( !running( ) || !m_following || id == m_run_id || id == run_id_t{ } )
			return false;

		// one of the host's own can't change any more.
		if( m_host_id )
			return false;

		m_earlier_id = m_run_id;
		m_run_id     = id;
		m_host_id    = true;

		return true;
	}

	void Timer::follow_reconnect( ) noexcept {
		if( running( ) && m_following )
			m_reconnected = true;
	}

	bool Timer::follow_stop( std::int32_t ticks, bool finished, const char* why ) {
		if( !running( ) || !m_following )
			return false;

		end( finished ? attempt_result_t::finished : attempt_result_t::reset, ticks, why );
		m_counting = false;

		// a finish stays on the screen, in the host's category, until the next map. a reset has nothing to show.
		if( !finished )
			back_to_own_category( );

		return true;
	}

	void Timer::follow_lost( ) {
		if( !running( ) || !m_following )
			return;

		const bool finished = m_end_pending;

		// the last split would have come with the host's finish.
		if( finished ) {
			m_ticks = m_end_pending_ticks;
			copy_text( m_segment_map, m_category->m_ends[ m_end_pending_index ].m_map );
			segment_split( m_ticks );
		}

		follow_stop( m_ticks, finished, "losing the coop host" );
	}

	void Timer::back_to_own_category( ) {
		if( !m_host_category || running( ) )
			return;

		m_host_category = false;
		read_settings( );
	}

	// a followed run is the host's time: only in-level ticks from its count, whatever the guest's own loads and settings.
	void Timer::follow_frame( const game_state_t& state ) {
		if( m_in_level && m_counting && !state.m_loading )
			m_ticks = followed_ticks( state.m_tick );

		// still on the host's server, so its game goes on from that level. one that left has no more loads.
		if( m_guest && m_transitioned && state.m_loading )
			await_end( );
	}

	bool Timer::host_counted( ) const noexcept {
		return m_follow_set && std::strcmp( m_follow_map, m_map ) == 0;
	}

	std::int32_t Timer::followed_ticks( std::int32_t tick ) const noexcept {
		const std::int32_t since = tick > m_count_tick ? tick - m_count_tick : 0;

		return m_count_ticks + since;
	}

	// the guest's own resume may never come when the game can't fire it.
	bool Timer::follow_holds( ) const noexcept {
		const bool coop_run = m_category->m_coop && !m_challenge_mode;

		return m_following && coop_run && coop_events( );
	}

	void Timer::follow_count( std::int32_t ticks, std::int32_t tick ) {
		const bool holds = follow_holds( );

		// a host count from before the level's resume (its level start) counts from the resume: the host's
		// time stood still until then.
		const std::int32_t from = holds && m_resumed ? std::max( tick, m_resume_tick ) : tick;

		// what the count before it counted of the level stays the visit's.
		m_counted_before = m_counting ? followed_visit( followed_ticks( from ) ) : 0;
		m_count_ticks    = ticks;
		m_count_tick     = from;

		m_counting = !holds || m_resumed;
		if( !m_counting )
			m_ticks = ticks;
	}
}
