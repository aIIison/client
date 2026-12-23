#include "coop_part.h"

#include "boards/playback.h"
#include "console.h"
#include "demos/demo_commands.h"
#include "demos/demos_screen.h"
#include "demos/stamp_summary.h"
#include "feature_table.h"
#include "game_options/game_options_screen.h"
#include "game_part.h"
#include "game_state.h"
#include "hud/hud_editor.h"
#include "import/livesplit_import.h"
#include "import/sar_import_screen.h"
#include "loading/boot_screen.h"
#include "loading/loading_screen.h"
#include "menus_part.h"
#include "modpacks/modpacks.h"
#include "run_part.h"
#include "settings/feature_settings.h"
#include "shell.h"
#include "text.h"
#include "tools_part.h"
#include "ui.h"
#include "update_check/update_check.h"

#include <cstdint>
#include <cstdio>

namespace p2sr {

	namespace {
		// either player restarts: the host runs its own Restart for
		// a guest's request, unless it is in a menu or loading; the guest
		// hears the answer.
		coop::restart_answer_t partner_restarts( void* context ) {
			auto&               client = *static_cast< Client* >( context );
			const game_state_t& state  = client.game_state( );
			if( !state.m_map[ 0 ] || state.m_loading || state.m_paused || client.menus( ).m_pause.showing( ) )
				return coop::restart_answer_t::busy;
			return client.run( ).m_restart.request( ) ? coop::restart_answer_t::done : coop::restart_answer_t::refused;
		}
	}

	void CoopPart::install_robot_switch( ) {
		// Solo Co-op's Switch robot key: the facts it asks about are
		// the client's, the release is the engine bridge's.
		coop::robot_switch_sources_t robot_sources{ };
		robot_sources.m_events      = &m_client->events( );
		robot_sources.m_run         = member_callback< &Client::run_command >;
		robot_sources.m_context     = m_client;
		robot_sources.m_splitscreen = []( void* context ) {
			const auto& client = *static_cast< const Client* >( context );
			return client.game_state( ).m_map[ 0 ] && cm::coop_map( client.game_state( ).m_map ) &&
			       client.game( ).m_engine.coop_partner( ) == coop_partner_t::splitscreen;
		};
		robot_sources.m_solo_category = []( void* context ) {
			return static_cast< const Client* >( context )->run( ).m_fullgame.category( ).m_session ==
			       fullgame::session_t::splitscreen;
		};
		robot_sources.m_mode   = []( void* context ) { return static_cast< const Client* >( context )->mode( ); };
		robot_sources.m_cheats = []( void* context ) {
			const con_var_t* cheats =
			    static_cast< const Client* >( context )->game( ).m_engine.find_variable( "sv_cheats" );
			return cheats && cheats->value_integer( ) != 0;
		};
		robot_sources.m_release = []( void* context ) {
			auto& client = *static_cast< Client* >( context );
			client.game( ).m_engine.release_buttons( );
			client.coop( ).m_remote_view.reapply( );
		};
		robot_sources.m_print = &console_print_line;

		m_client->require( m_robot_switch.install( robot_sources ),
		                   "the Switch robot key couldn't start: no room for its event listener" );
	}

	void CoopPart::install_remote_view( ) {
		// co-op's partner view kept open: held through the console,
		// let go of during demo playback.
		coop::remote_view_sources_t view_sources{ };
		view_sources.m_events  = &m_client->events( );
		view_sources.m_config  = &m_client->config( );
		view_sources.m_run     = member_callback< &Client::run_command >;
		view_sources.m_context = m_client;
		view_sources.m_demo    = []( void* context ) {
            return static_cast< const Client* >( context )->game_state( ).m_demo_playback;
		};

		m_client->require(
		    m_remote_view.install( view_sources ),
		    "the Always show partner's view row couldn't start: its setting or listeners couldn't be added" );
	}

	void CoopPart::install_link( ) {
		// the coop link: with a partner on the client too, both show
		// the host's timer. it follows the CM timer and talks through the
		// engine bridge's coop channel, whose lines it takes as a guest.
		const bool timer_ready = m_client->feature_available( feature_t::cm_timer );

		coop::link_sources_t link_sources{ };
		link_sources.m_events  = &m_client->events( );
		link_sources.m_timer   = &m_client->run( ).m_timer;
		link_sources.m_context = m_client;
		link_sources.m_role    = []( void* context ) {
            return static_cast< Client* >( context )->game_state( ).m_coop_role;
		};
		link_sources.m_partner = member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::coop_partner >;
		link_sources.m_send    = member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::send_coop_sync >;
		link_sources.m_set_setting =
		    member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::set_coop_setting >;
		link_sources.m_partner_setting =
		    member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::coop_partner_setting >;

		// coop fullgame runs too; the timer refuses to follow until it is installed below.
		link_sources.m_fullgame = &m_client->run( ).m_fullgame;

		// the host's Run / Practice mode is its guest's too.
		link_sources.m_mode = member_callback< &Client::mode >;

		// the guest's bookmarks need a host of their protocol.
		link_sources.m_protocol =
		    member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::coop_partner_protocol >;
		link_sources.m_ask = member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::send_coop_ask >;

		m_client->require( feature_t::coop_link, timer_ready && m_coop_link.install( link_sources ),
		                   timer_ready ? "coop_link couldn't start: no room for its event listeners"
		                               : "coop_link unavailable: it shares the CM timer, which couldn't start" );
		if( m_client->feature_available( feature_t::coop_link ) )
			connect_link( );
	}

	// what comes over the link goes to the bridge, the fixes, restart and
	// the practice tools.
	void CoopPart::connect_link( ) {
		m_client->game( ).m_engine.set_coop_sync_listener( &coop::Link::sync_listener, &m_coop_link );
		m_client->game( ).m_engine.set_coop_ask_listener( &coop::Link::ask_listener, &m_coop_link );
		// the coop spawn fix talks to orange's client through the
		// link, whether or not the link's own row is on.
		coop_spawn_link_t spawn{ };
		spawn.m_send    = member_callback< &Client::coop, &CoopPart::m_coop_link, &coop::Link::send_spawn >;
		spawn.m_post    = member_callback< &Client::coop, &CoopPart::m_coop_link, &coop::Link::post_spawn >;
		spawn.m_partner = member_callback< &Client::coop, &CoopPart::m_coop_link, &coop::Link::partner_spawn >;
		spawn.m_context = m_client;
		m_client->game( ).m_fixes.coop_spawn( ).set_link( spawn );
		m_coop_link.set_spawn_listener( &CoopSpawn::line_listener, &m_client->game( ).m_fixes.coop_spawn( ) );
		m_coop_link.set_mode_listener( &Client::follow_host_mode, m_client );
		m_coop_link.set_restart_listener( &partner_restarts, m_client );
		m_coop_link.set_restart_answer_listener(
		    member_callback< &Client::run, &RunPart::m_restart, &restart::Restart::host_answered >, m_client );
		// a guest's bookmark: the host's practice tools move the
		// guest's player, or say why not; the guest hears the answer.
		m_coop_link.set_teleport_listener(
		    []( void* context, const coop::teleport_request_t& request ) {
			    return static_cast< Client* >( context )->tools( ).m_practice_tools.guest_load(
			        request.m_position, request.m_angles, request.m_velocity );
		    },
		    m_client );
		m_coop_link.set_teleport_answer_listener(
		    member_callback< &Client::tools, &ToolsPart::m_practice_tools, &practice::Practice::host_answered >,
		    m_client );
	}

	bool CoopPart::start_solo_coop( const char* map, bool challenge ) {
		if( !map || !cm::coop_map( map ) )
			return false;

		// a Solo Co-op session changes its level, as Select chamber does: seen
		// in game, leaving one first loads the map and never joins it.
		if( m_client->game_state( ).m_map[ 0 ] && m_client->game_state( ).m_splitscreen )
			return m_client->menus( ).resume_game( ) && m_client->run( ).start_map( map, challenge );

		// a map command from a challenge mode session ends in a fatal error
		// (see start_map); leaving the map first doesn't.
		char command[ 96 ];
		std::snprintf( command, sizeof( command ), "disconnect; ss_map %s", map );
		if( !m_client->run_command( command ) )
			return false;

		// challenge mode is set once its level starts, as for
		// start_map, and before it spawns, for the end flags.
		copy_text( m_client->run( ).m_start_map, map );
		m_client->run( ).m_start_challenge = challenge;
		m_client->game( ).m_engine.challenge_at_level_init( map, challenge );
		return true;
	}

	// once sv_cheats was on in a match session, the game marks the session
	// for good, and every later level end sends ChallengeModeCheatSession
	// instead of the result (docs/re/coop.md, "The session's cheat mark").
	// a level that starts in run mode with the server's sv_cheats off is a
	// clean run, so the mark goes; sv_cheats going on again marks it again.
	// which levels: cm::clears_cheat_mark.
	void CoopPart::clear_session_cheats( const char* map ) {
		const con_var_t* cheats = m_client->game( ).m_engine.find_variable( "sv_cheats" );
		if( !cheats ||
		    !cm::clears_cheat_mark( m_client->mode( ), m_client->game_state( ), map, cheats->value_integer( ) ) ||
		    !m_match_lobby.cheat_marked( ) )
			return;

		if( m_client->game( ).m_engine.clear_cheats_flagged( ) && m_match_lobby.clear_cheat_mark( ) )
			console_detail( "[p2sr] sv_cheats is off at the level's start, so the session's cheat mark is cleared\n" );
		else
			console_print( "[p2sr] the session's cheat mark couldn't be cleared; this level's end sends no result\n" );
	}

	coop_lobby::coop_progress_t CoopPart::coop_progress( void* context ) {
		const std::int32_t complete = static_cast< const Client* >( context )->coop( ).m_match_lobby.maps_complete( );
		if( complete < 0 )
			return coop_lobby::coop_progress_t::unknown;
		return complete ? coop_lobby::coop_progress_t::kept : coop_lobby::coop_progress_t::cleared;
	}
}
