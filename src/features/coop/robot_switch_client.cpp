#include "robot_switch.h"

#include "bridge/engine_bridge.h"
#include "challenge_mode/cm_model.h"
#include "client.h"
#include "client/part_callbacks.h"
#include "console.h"
#include "fullgame/fullgame.h"
#include "remote_view.h"
#include "run/instant_restart.h"
#include "takeover/takeover.h"
#include "visuals/splitscreen_fullscreen.h"

// what the Switch robot key asks of the client, and its command.
namespace p2sr::coop {
	namespace {
		// p2sr_switch_robot: what the Switch robot bind runs.
		void switch_robot_command( const sdk::CCommand& ) {
			if( !g_client.get< RobotSwitch >( ).request( ) )
				return;

			// the view follows the controls: this runs after the switch, which is queued before it.
			if( g_client.get< SplitscreenFullscreen >( ).on( ) )
				g_client.run_command( SplitscreenFullscreen::relayout_command );
		}
	}

	void RobotSwitch::install( ) {
		if( !install( client_sources( ) ) )
			fail( "there is no room for its listener" );
	}

	robot_switch_sources_t RobotSwitch::client_sources( ) const {
		robot_switch_sources_t sources{ };
		sources.m_context = &client( );

		// what it follows, and where it runs its command.
		sources.m_events = &events( );
		sources.m_run    = member_callback< &Client::run_command >;
		sources.m_print  = &console_print_line;

		// whether it may switch now.
		sources.m_splitscreen   = component_callback< &RobotSwitch::in_splitscreen_level >;
		sources.m_loading       = component_callback< &RobotSwitch::level_loads >;
		sources.m_solo_category = component_callback< &RobotSwitch::solo_category_chosen >;
		sources.m_controlled    = engine_callback< &EngineBridge::controlled_slot >;
		sources.m_own           = component_callback< &instant_restart::InstantRestart::own_player >;
		sources.m_run_plays     = component_callback< &takeover::Takeover::in_run >;
		sources.m_mode          = member_callback< &Client::mode >;
		sources.m_cheats        = component_callback< &RobotSwitch::game_cheats_on >;

		// what it does before the switch.
		sources.m_release = component_callback< &RobotSwitch::release_held_buttons >;

		return sources;
	}

	bool RobotSwitch::in_splitscreen_level( ) const {
		const char* map = client( ).game_state( ).m_map;

		// is a coop level loaded?
		if( !map[ 0 ] || !cm::coop_map( map ) )
			return false;

		// are both players on this computer?
		return game( ).coop_partner( ) == coop_partner_t::splitscreen;
	}

	bool RobotSwitch::level_loads( ) const {
		return client( ).game_state( ).m_loading;
	}

	bool RobotSwitch::solo_category_chosen( ) const {
		return get< fullgame::Timer >( ).category( ).m_session == fullgame::session_t::splitscreen;
	}

	// not before the engine is up.
	bool RobotSwitch::game_cheats_on( ) const {
		const sdk::ConVar* cheats = game( ).find_variable( "sv_cheats" );

		return cheats && cheats->GetInt( ) != 0;
	}

	void RobotSwitch::release_held_buttons( ) {
		game( ).release_buttons( );

		// the partner view is held by a button too.
		get< RemoteView >( ).reapply( );
	}

	void RobotSwitch::first_frame( ) {
		game( ).add_command( switch_command,
		                     "Solo Co-op: hand the controls to the other robot of a splitscreen coop game.",
		                     &switch_robot_command );
	}
}
