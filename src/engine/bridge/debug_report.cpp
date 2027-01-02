#include "debug_commands.h"

#include "engine_bridge.h"
#include "report.h"

#include <cstdint>

// what the development commands left on, for the demos.

namespace p2sr {
	void DebugCommands::report( Report& report ) const {
		const bool streams = m_event_level > 0 || m_draw || m_pause_trace || m_fade_trace;

		report.state( "debug_events", streams ? "on" : "off" );
		report.value( "events", m_event_level );
		report.value( "world_guides", m_draw );
		report.value( "pause_trace", m_pause_trace );
		report.value( "fade_trace", m_fade_trace );
		report.value( "test_launch", m_test_launch );

		// whose values the client reads as the player's.
		const std::int32_t slot = m_bridge.m_guest.view_slot( );
		report.state( "player_state_source", slot < 0 ? "normal" : "other_slot" );
		report.value( "slot", slot );

		// who gives each player's inputs. the client's are the recorded partner's, a takeover's or an instant restart's,
		// which say so themselves.
		const bool replaced = m_bridge.m_command_sources[ 0 ].m_source || m_bridge.m_command_sources[ 1 ].m_source;
		report.state( "command_source", replaced ? "replaced" : "human" );
		report.value( "blue", source_word( 0 ) );
		report.value( "orange", source_word( 1 ) );
		report.value( "debug_ticks", m_drive.m_ticks );
		report.value( "debug_placed", m_drive.m_placed );

		// the players this client doesn't draw, or not whole.
		const PlayerFade& fade   = m_bridge.m_player_fade;
		const bool        blue   = fade.shown( 0 ) < 1.0f;
		const bool        orange = fade.shown( 1 ) < 1.0f;
		report.state( "player_fade", blue || orange ? "on" : "off" );
		report.value( "blue", blue );
		report.value( "orange", orange );
		report.value( "debug", m_faded[ 0 ] || m_faded[ 1 ] );

		const FinishedCourses& courses = m_bridge.m_finished_courses;
		report.state( "coop_hub_setup", courses.on( ) ? "on" : "off" );
		report.value( "courses", courses.wanted( ) );
		report.value( "written", courses.written( ) );
		report.value( "debug", m_courses );
	}

	const char* DebugCommands::source_word( std::int32_t player ) const noexcept {
		if( !m_bridge.m_command_sources[ player ].m_source )
			return "human";

		return m_drive.m_player == player ? "debug" : "client";
	}
}
