#include "coop_part.h"

#include "console.h"
#include "coop/coop_spawn.h"
#include "feature_table.h"
#include "fullgame/fullgame.h"
#include "game_part.h"
#include "game_state.h"
#include "menus/pause_screen.h"
#include "menus_part.h"
#include "part_callbacks.h"
#include "practice/practice.h"
#include "run/instant_restart.h"
#include "run/restart.h"
#include "run/timer.h"
#include "run_part.h"
#include "takeover/takeover.h"
#include "text.h"
#include "workshop/local_maps.h"

#include <cstdint>
#include <cstdio>

// Solo Co-op, the partner view, and the link to a partner's client.
namespace p2sr {

	// -- Solo Co-op's Switch robot key --

	void CoopPart::install_robot_switch( ) {
		coop::robot_switch_sources_t sources{ };
		sources.m_context = m_client;

		// what it follows, and where it runs its command.
		sources.m_events = &m_client->events( );
		sources.m_run    = member_callback< &Client::run_command >;
		sources.m_print  = &console_print_line;

		// whether it may switch now.
		sources.m_splitscreen   = coop_callback< &CoopPart::in_splitscreen_level >;
		sources.m_loading       = coop_callback< &CoopPart::level_loads >;
		sources.m_solo_category = coop_callback< &CoopPart::solo_category_chosen >;
		sources.m_controlled    = engine_callback< &EngineBridge::controlled_slot >;
		sources.m_own           = component_callback< &instant_restart::InstantRestart::own_player >;
		sources.m_run_plays     = component_callback< &takeover::Takeover::in_run >;
		sources.m_mode          = member_callback< &Client::mode >;
		sources.m_cheats        = coop_callback< &CoopPart::cheats_on >;

		// what it does before the switch.
		sources.m_release = coop_callback< &CoopPart::release_held_buttons >;

		const bool installed = m_robot_switch.install( sources );

		m_client->require( installed, "the Switch robot key couldn't start: no room for its event listener" );
	}

	bool CoopPart::in_splitscreen_level( ) const {
		const char* map = m_client->game_state( ).m_map;

		// is a coop level loaded?
		if( !map[ 0 ] || !cm::coop_map( map ) )
			return false;

		// are both players on this computer?
		return m_client->game( ).m_engine.coop_partner( ) == coop_partner_t::splitscreen;
	}

	bool CoopPart::level_loads( ) const {
		return m_client->game_state( ).m_loading;
	}

	bool CoopPart::solo_category_chosen( ) const {
		const auto& category = m_client->get< fullgame::Timer >( ).category( );

		return category.m_session == fullgame::session_t::splitscreen;
	}

	// null before the engine is up.
	const sdk::ConVar* CoopPart::server_cheats( ) const {
		return m_client->game( ).m_engine.find_variable( "sv_cheats" );
	}

	bool CoopPart::cheats_on( ) const {
		const sdk::ConVar* cheats = server_cheats( );

		return cheats && cheats->GetInt( ) != 0;
	}

	void CoopPart::release_held_buttons( ) {
		m_client->game( ).m_engine.release_buttons( );

		// the partner view is held by a button too.
		m_remote_view.reapply( );
	}

	// -- the partner view kept open --

	// held through the console, and let go of while a demo plays.
	void CoopPart::install_remote_view( ) {
		// what it follows, and how it holds the view.
		coop::remote_view_sources_t sources{ };
		sources.m_context = m_client;
		sources.m_events  = &m_client->events( );
		sources.m_config  = &m_client->config( );
		sources.m_run     = member_callback< &Client::run_command >;
		sources.m_demo    = coop_callback< &CoopPart::demo_plays >;

		const bool installed = m_remote_view.install( sources );

		m_client->require(
		    installed,
		    "the Always show partner's view row couldn't start: its setting or listeners couldn't be added" );
	}

	bool CoopPart::demo_plays( ) const {
		return m_client->game_state( ).m_demo_playback;
	}

	// -- the link to a partner on the client --

	// both players see the host's timer. the lines go through the engine bridge's coop channel.
	void CoopPart::install_link( ) {
		// without the timer there is nothing to share.
		if( !m_client->get< timer::Timer >( ).works( ) ) {
			m_client->require( feature_t::coop_link, false,
			                   "coop_link unavailable: it shares the CM timer, which couldn't start" );

			return;
		}

		const bool installed = m_coop_link.install( link_sources( ) );

		m_client->require( feature_t::coop_link, installed,
		                   "coop_link couldn't start: no room for its event listeners" );

		if( m_client->feature_available( feature_t::coop_link ) )
			connect_link( );
	}

	coop::link_sources_t CoopPart::link_sources( ) const {
		coop::link_sources_t sources{ };
		sources.m_context = m_client;

		// the timers both players see.
		sources.m_events   = &m_client->events( );
		sources.m_timer    = &m_client->get< timer::Timer >( );
		sources.m_fullgame = &m_client->get< fullgame::Timer >( );

		// this player, whose mode is the guest's too when it hosts.
		sources.m_role = coop_callback< &CoopPart::coop_role >;
		sources.m_mode = member_callback< &Client::mode >;

		// the partner, and which protocol its client speaks.
		sources.m_partner  = engine_callback< &EngineBridge::coop_partner >;
		sources.m_protocol = engine_callback< &EngineBridge::coop_partner_protocol >;

		// the channel.
		sources.m_send            = engine_callback< &EngineBridge::send_coop_sync >;
		sources.m_ask             = engine_callback< &EngineBridge::send_coop_ask >;
		sources.m_set_setting     = engine_callback< &EngineBridge::set_coop_setting >;
		sources.m_partner_setting = engine_callback< &EngineBridge::coop_partner_setting >;

		return sources;
	}

	coop_role_t CoopPart::coop_role( ) const {
		return m_client->game_state( ).m_coop_role;
	}

	// who gets what comes over the link.
	void CoopPart::connect_link( ) {
		EngineBridge& engine = m_client->game( ).m_engine;

		// the bridge hands its lines to the link.
		engine.set_coop_sync_listener( member_callback< &coop::Link::receive >, &m_coop_link );
		engine.set_coop_ask_listener( member_callback< &coop::Link::receive_ask >, &m_coop_link );

		connect_spawn_fix( );
		connect_workshop_partner( );

		// the host's mode.
		m_coop_link.set_mode_listener( member_callback< &Client::apply_mode >, m_client );

		// a restart: the host makes it, the guest hears the answer.
		m_coop_link.set_restart_listener( coop_callback< &CoopPart::restart_for_guest >, m_client );
		m_coop_link.set_restart_answer_listener( component_callback< &restart::Restart::host_answered >, m_client );

		// a guest's bookmark, the same way.
		m_coop_link.set_teleport_listener( coop_callback< &CoopPart::load_guest_bookmark >, m_client );
		m_coop_link.set_teleport_answer_listener( component_callback< &practice::Practice::host_answered >, m_client );

		// savestates: the host makes them for its guest too, and the guest's timer follows every one.
		m_coop_link.set_savestate_listener( coop_callback< &CoopPart::use_guest_savestate >, m_client );
		m_coop_link.set_savestate_answer_listener(
		    component_callback< &practice::Practice::savestate_answered >, coop_callback< &CoopPart::follow_host_savestate >,
		    m_client );
	}

	// the coop spawn fix talks to orange's client, whether or not the link's own row is on.
	void CoopPart::connect_spawn_fix( ) {
		CoopSpawn& fix = m_client->get< CoopSpawn >( );

		// what the fix sends.
		coop_spawn_link_t spawn{ };
		spawn.m_context = m_client;
		spawn.m_send    = link_callback< &coop::Link::send_spawn >;
		spawn.m_post    = link_callback< &coop::Link::post_spawn >;
		spawn.m_partner = link_callback< &coop::Link::partner_spawn >;
		fix.set_link( spawn );

		// and what it gets.
		m_coop_link.set_spawn_listener( member_callback< &CoopSpawn::receive >, &fix );
	}

	// the host runs its own Restart, unless it is in a menu or loading.
	coop::restart_answer_t CoopPart::restart_for_guest( ) {
		const game_state_t& state = m_client->game_state( );

		// is there a level to restart?
		if( !state.m_map[ 0 ] || state.m_loading )
			return coop::restart_answer_t::busy;

		// is the host in a menu?
		if( state.m_paused || m_client->get< pause::PauseScreen >( ).showing( ) )
			return coop::restart_answer_t::busy;

		// restart it.
		if( !m_client->get< restart::Restart >( ).request( ) )
			return coop::restart_answer_t::refused;

		return coop::restart_answer_t::done;
	}

	// the host's practice tools move the guest's player, or say why not.
	coop_teleport_answer_t CoopPart::load_guest_bookmark( const coop::teleport_request_t& request ) {
		practice::Practice& practice = m_client->get< practice::Practice >( );

		return practice.guest_load( request.m_position, request.m_angles, request.m_velocity );
	}

	// the host's practice tools save or load for the guest, or say why not.
	coop_savestate_reply_t CoopPart::use_guest_savestate( const coop::savestate_request_t& request ) {
		return m_client->get< practice::Practice >( ).guest_savestate( request.m_load, request.m_slot );
	}

	// the guest: the host's game saved or loaded.
	void CoopPart::follow_host_savestate( coop_savestate_news_t news, std::size_t slot, const char* why ) {
		if( news == coop_savestate_news_t::loaded )
			m_client->game( ).m_engine.expect_host_load( );

		m_client->get< practice::Practice >( ).host_savestate( news, slot, why );
	}

	// -- starting Solo Co-op --

	bool CoopPart::start_solo_coop( const char* map, bool challenge ) {
		if( !map || !m_client->get< workshop::LocalMaps >( ).for_two( map ) )
			return false;

		// a workshop map has no challenge mode, and its file may be gone.
		const bool official = cm::coop_map( map );
		if( !official && ( challenge || !m_client->get< workshop::LocalMaps >( ).here( map ) ) )
			return false;

		const game_state_t& state = m_client->game_state( );
		RunPart&            run   = m_client->run( );

		// a Solo Co-op session changes its level: leaving it first loads the map and never joins it.
		if( state.m_map[ 0 ] && state.m_splitscreen )
			return m_client->menus( ).resume_game( ) && run.start_map( map, challenge );

		// any other session is left first, as in RunPart::start_map.
		char command[ 96 ];
		std::snprintf( command, sizeof( command ), "disconnect; ss_map %s", map );

		if( !m_client->run_command( command ) )
			return false;

		// challenge mode is set once the level starts, and before it spawns for the end flags.
		copy_text( run.m_start_map, map );
		run.m_start_challenge = challenge;
		m_client->game( ).m_engine.challenge_at_level_init( map, challenge );

		return true;
	}

	// the game tells a coop map by its name, which a workshop map doesn't have. what was told goes with the next map.
	void CoopPart::prepare_level( const char* map ) {
		const bool coop = m_client->get< workshop::LocalMaps >( ).coop( map );

		if( coop || m_community_coop ) {
			m_client->game( ).m_engine.set_community_coop( coop );

			// a guest is sent the text, which only the console keeps in step.
			m_client->run_command( coop ? "cm_is_current_community_map_coop 1" : "cm_is_current_community_map_coop 0" );
		}

		m_community_coop = coop;
	}

	// -- the match session's keeping --

	// once sv_cheats was on, the game marks the session for good, and no later level end sends a
	// result (docs/re/coop.md, "The session's cheat mark"). a clean level takes the mark away.
	void CoopPart::clear_session_cheats( const char* map ) {
		const sdk::ConVar* cheats = server_cheats( );

		if( !cheats )
			return;

		// is this level a clean run?
		const bool clean = cm::clears_cheat_mark( m_client->mode( ), m_client->game_state( ), map, cheats->GetInt( ) );

		if( !clean || !m_match_lobby.cheat_marked( ) )
			return;

		// take the mark off the server, then off the session.
		const bool cleared = m_client->game( ).m_engine.clear_cheats_flagged( ) && m_match_lobby.clear_cheat_mark( );

		if( cleared )
			console_detail( "[p2sr] sv_cheats is off at the level's start, so the session's cheat mark is cleared\n" );
		else
			console_print( "[p2sr] the session's cheat mark couldn't be cleared; this level's end sends no result\n" );
	}

	coop_lobby::coop_progress_t CoopPart::coop_progress( ) const {
		const std::int32_t complete = m_match_lobby.maps_complete( );

		// the game couldn't say.
		if( complete < 0 )
			return coop_lobby::coop_progress_t::unknown;

		return complete ? coop_lobby::coop_progress_t::kept : coop_lobby::coop_progress_t::cleared;
	}
}
