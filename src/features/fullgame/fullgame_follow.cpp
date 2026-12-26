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
		if( running( ) ) {
			m_following = false;
			end( attempt_result_t::reset, m_ticks );
		}

		if( host_category != m_category ) {
			m_category = host_category;
			judge_map( );
			apply_rules( );
		}

		// start( ) takes the run to begin in a level, as a rule fires in one; the guest may still be loading.
		const bool in_level = m_in_level;
		m_host_run_id       = id;
		start( tick );
		m_host_run_id = { };

		if( !running( ) )
			return false;

		m_in_level  = in_level;
		m_following = true;

		// a guest that is still loading isn't on the host's map yet.
		if( !m_in_level )
			m_furthest_map[ 0 ] = '\0';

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

	bool Timer::follow_stop( std::int32_t ticks, bool finished ) {
		if( !running( ) || !m_following )
			return false;

		m_counting = false;
		end( finished ? attempt_result_t::finished : attempt_result_t::reset, ticks );

		// the player's own category applies again.
		read_settings( );

		return true;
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

		m_count_ticks = ticks;
		m_count_tick  = tick;

		// a host count from before the level's resume (its level start) counts from the resume: the host's
		// time stood still until then.
		if( holds && m_resumed )
			m_count_tick = std::max( tick, m_resume_tick );

		m_counting = !holds || m_resumed;
		if( !m_counting )
			m_ticks = ticks;
	}
}
