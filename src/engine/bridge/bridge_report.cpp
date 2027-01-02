#include "engine_bridge.h"

#include "report.h"

#include <cstdint>
#include <cstring>
#include <limits>

// what the bridge says it is doing, for the demos.

namespace p2sr {
	void EngineBridge::report( Report& report ) const {
		report_level( report );
		report_world_draw( report );

		m_rush.report( report );
		m_savestates.report( report );
		m_commands.report( report, "cvar_access_overrides" );
		m_debug.report( report );

		// a second action of one key is let go of with it.
		report.state( "multi_action_release", m_key_releases.installed( ) ? "on" : "unavailable" );
	}

	// how the level starts, and what of the game's own around it is left out.
	void EngineBridge::report_level( Report& report ) const {
		const bool  started = m_challenge_map[ 0 ] && std::strcmp( m_level.map( ), m_challenge_map ) == 0;
		const char* start   = "stock";

		if( started )
			start = m_challenge_at_init ? "challenge" : "no_challenge";

		report.state( "cm_start_override", start );

		report.state( "coop_transition_skip", m_transition_video.installed( ) ? "on" : "unavailable" );
		report.state( "coop_intro_skip", m_intro_video.installed( ) ? "on" : "unavailable" );

		// a coop run that starts later than the game would start it: at the server tick a recording began, once known.
		const std::int32_t tick  = m_run_start.wanted( );
		const bool         known = tick != ( std::numeric_limits< std::int32_t >::max )( );
		const char*        hold  = "off";

		if( m_run_start.waits( ) )
			hold = known ? "held" : "waits_for_data";

		report.state( "coop_replay_start_hold", hold );
		report.value( "tick", known ? tick : -1 );
		report.value( "level_held", m_start_hold.held( ) );
	}

	// shapes and labels in the world. without the scene's depth they show through walls.
	void EngineBridge::report_world_draw( Report& report ) const {
		const bool  in_scene = m_scene_depth.installed( ) && m_scene_quiet < 2;
		const char* word     = "inactive";

		if( m_world_draw.busy( ) )
			word = in_scene ? m_scene_depth.state_word( m_game_state->m_splitscreen ) : "full_strength";

		report.state( "world_overlay_depth", word );
	}
}
