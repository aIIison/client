#include "engine_bridge.h"

#include "client/globals.h"
#include "client/hud.h"
#include "client/ui_game_data.h"
#include "console.h"
#include "game_modules.h"
#include "game_profile.h"
#include "inputsystem/input_system.h"
#include "interface_factory.h"
#include "server/challenge_mode.h"
#include "server/game_rules.h"
#include "server/global_state.h"
#include "unhurt_robots.h"
#include "vstdlib/key_values_system.h"

// putting the bridge into the running game, on the game thread, and taking it
// out again. a part that can't be installed adds its line to p2sr_status and
// the rest goes on.

namespace p2sr {
	namespace {
		// the events only the server sees: a coop guest of a stock host
		// can't fire them.
		constexpr bool server_only( event_t event ) noexcept {
			switch( event ) {
			case event_t::player_spawn:
			case event_t::cm_timer_start:
			case event_t::cm_timer_stop:
			case event_t::entity_input:
			case event_t::portal_placed:
			case event_t::cm_flags:
			case event_t::crouch_fly:
			case event_t::server_tick:
				return true;

			default:
				return false;
			}
		}
	}

	void EngineBridge::install_game_thread( ) {
		m_game_thread_ready = true;

		connect_game( );
		add_commands( );

		// the console's output for the client's own console; without
		// it that console stays off and the stock one stays.
		if( !m_console_capture.install( m_interfaces.cvar( ) ) )
			add_problem( "engine bridge: the console's output can't be captured; the client's console is off and the "
			             "game's own stays" );

		if( m_engine_client && m_interfaces.base_client( ) )
			install_client( );

		install_server( );

		// what a savestate load keeps held, read from the client's
		// button commands before install_coop wraps them.
		auto* const input_system =
		    m_modules.m_input_system
		        ? static_cast< sdk::IInputSystem* >(
		              sdk::InterfaceFactory{ m_modules.m_input_system }.get( sdk::IInputSystem::version ) )
		        : nullptr;
		const char* held_problem{ };
		m_held_input.find( cvar( ), input_system, held_problem );

		// where the client's entities have their fields, for a coop guest, the players' fade and the ghost's model.
		sdk::IBaseClientDLL* const base_client = m_interfaces.base_client( );
		sdk::find_client_fields( base_client ? base_client->GetAllClasses( ) : nullptr );

		install_coop( );

		install_world( );
		install_savestates( input_system, held_problem );

		update_availability( );
		set_state( bridge_state_t::running );
	}

	void EngineBridge::connect_game( ) {
		// the game thread is the one that prints straight to the console.
		m_modules.refresh( );
		console_connect( m_modules.m_tier0 );

		if( !game::active( ) )
			game::detect( m_modules );

		m_interfaces.connect( m_modules );
		m_engine_client = m_interfaces.engine_client( );
		if( !m_engine_client )
			add_problem( "engine bridge: no engine client interface; level, frame and demo events and the key bindings "
			             "are off" );

		install_ui_sound( );

		// the texts the scripts are compiled from, for the demos.
		const Module vscript = sdk::vscript( );

		if( !m_script_compiler.install( sdk::InterfaceFactory{ vscript }.get< sdk::IScriptManager >( ), vscript ) )
			add_problem( "engine bridge: the game's script manager couldn't be hooked; the demos don't say which "
			             "scripts were compiled" );

		// the signed-in Steam account, for the boards from the main menu on.
		if( !m_steam_user.connect( sdk::module_files::steam_api ) )
			add_problem(
			    "engine bridge: the Steam API's user exports weren't found; your Steam ID is known once a map loads" );

		// the video config the game options read; a plain static in the
		// material system, so finding it once is enough.
		m_material_system = m_interfaces.material_system( );
		if( !m_material_system || !m_material_system->GetCurrentConfigForVideoCard( ) )
			add_problem(
			    "engine bridge: the material system's video config wasn't found; the display mode stays unknown" );
	}

	void EngineBridge::add_commands( ) {
		if( !m_commands.connect( m_interfaces.cvar( ) ) ) {
			add_problem(
			    "engine bridge: the console couldn't be reached; p2sr_status and p2sr_debug_events are missing" );

			return;
		}

		m_commands.add( "p2sr_status", "Print the client's state, its features and every problem.", &status_command );

		if( m_trace )
			m_commands.add( "p2sr_trace",
			                "Record frame times; p2sr_trace 0 writes logs/frame_metrics.csv in the user data folder.",
			                &trace_command );

		m_debug.add( );
		m_commands.add( "p2sr_challenge_mode",
		                "Start a challenge mode run of a chamber the way the game's challenge mode menu does: "
		                "p2sr_challenge_mode <map>.",
		                &challenge_mode_command );

		connect_variables( );

		if( m_keep_config_out_of_cloud )
			turn_cloud_config_off( );
	}

	// the console variables the bridge reads, and those the client's menus and
	// key binds set: flags that would refuse them come off. disconnect( )
	// restores the flags.
	void EngineBridge::connect_variables( ) {
		m_bonus_challenge = m_commands.find_variable( "sv_bonus_challenge" );
		m_cheats          = m_commands.find_variable( "sv_cheats" );

		speed_variables_t speed{ };
		speed.m_timescale = m_commands.find_variable( "host_timescale" );
		speed.m_frame     = m_commands.find_variable( "host_framerate" );
		speed.m_cheats    = m_cheats;
		m_rush.connect( speed );

		m_player_avoidance = m_commands.find_variable( "portal_use_player_avoidance" );
		if( !m_player_avoidance )
			add_problem( "engine bridge: portal_use_player_avoidance wasn't found; the robots are taken to block "
			             "each other" );

		// the match session's cheat mark follows it (docs/re/coop.md);
		// development-only and hidden, so the console couldn't set it back.
		m_commands.remove_flags( "sv_cheats_flagged", sdk::FCVAR_DEVELOPMENTONLY | sdk::FCVAR_HIDDEN );
		m_cheats_flagged = m_commands.find_variable( "sv_cheats_flagged" );

		// the game's own challenge mode menu sets it; development-only and
		// hidden, so the console couldn't. visible, the client's menu and
		// test scripts start challenge mode the same way.
		if( m_bonus_challenge )
			m_commands.remove_flags( "sv_bonus_challenge", sdk::FCVAR_DEVELOPMENTONLY | sdk::FCVAR_HIDDEN );

		// the coop lobby holds the game's own auto start while it hosts
		// (frontend/match_lobby.h); development-only, so the console couldn't.
		m_commands.remove_flags( "ui_lobby_noautostart", sdk::FCVAR_DEVELOPMENTONLY );

		// the Video page's Portal gun field of view; development-only,
		// so the console couldn't set it.
		m_commands.remove_flags( "cl_viewmodelfov", sdk::FCVAR_DEVELOPMENTONLY );

		// Solo Co-op's Switch robot key (docs/re/coop.md); development-only,
		// so the console couldn't. it stays a cheat: sv_cheats still decides.
		m_commands.remove_flags( "in_forceuser", sdk::FCVAR_DEVELOPMENTONLY );

		// Slow walk's speeds (game_options/cvar_rows.h): cheats, so challenge mode
		// refused them without sv_cheats. SAR, which the rules allow, frees them the
		// same way; the rules still cap them at the game's 175 (run/rules.h).
		for( const char* name : { "cl_forwardspeed", "cl_backspeed", "cl_sidespeed" } )
			m_commands.remove_flags( name, sdk::FCVAR_CHEAT | sdk::FCVAR_DEVELOPMENTONLY | sdk::FCVAR_HIDDEN );

		m_force_user    = m_commands.find_variable( "in_forceuser" );
		m_second_name   = m_commands.find_variable( "name2" );
		m_forward_speed = m_commands.find_variable( "cl_forwardspeed" );
		m_side_speed    = m_commands.find_variable( "cl_sidespeed" );
		m_captions.connect( m_commands, *m_engine_client );

		auto* const input_system = sdk::InterfaceFactory{ m_modules.m_input_system }.get< sdk::IInputSystem >( );

		if( !m_game_config.install( m_interfaces.cvar( ), m_engine_client, input_system ) )
			add_problem( "engine bridge: the game's config writer wasn't found; a crash loses the options and keys "
			             "changed since the start, and a savestate's load puts them back" );
	}

	// a test run's config stays out of the player's Steam Cloud (docs/re/cloud_config.md).
	// set directly: SetValue's callback would write it into the player's registry. never put
	// back: the game writes its config at quit, before the hooks come out.
	void EngineBridge::turn_cloud_config_off( ) {
		sdk::ConVar* cloud = m_commands.find_variable( "cl_cloud_settings" );
		if( cloud && cloud->m_pParent ) {
			cloud->m_pParent->m_nValue = 0;
			cloud->m_pParent->m_fValue = 0.0f;
		}
		else {
			add_problem( "engine bridge: cl_cloud_settings wasn't found; this test run's config may reach the "
			             "player's Steam Cloud" );
		}
	}

	void EngineBridge::install_client( ) {
		set_hooked( event_t::frame );
		hook_client( );
		install_demo_recorder( );

		if( !m_key_releases.install( m_modules ) )
			add_problem( "engine bridge: the game's input can't be followed; a key with several actions may keep "
			             "some of them held" );

		// the demo start fix's view of the demo player. installed, it may
		// still name a piece it does without.
		const char* problem{ };
		m_demo_player.install( m_engine_client, problem );

		if( problem )
			add_problem( problem );

		// what the client rushes is silent, a demo's skip too.
		if( !m_rush.install( m_interfaces.engine_sound( ) ) )
			add_problem( "engine bridge: the game's sound mixer isn't known on this build; what the client rushes is "
			             "heard: the wait for a run's start, the way to a takeover's point and a demo's skips" );

		m_demo_player.set_skip_listener(
		    []( void* rush ) { static_cast< Rush* >( rush )->set( rush_t::demo_skip, true ); }, &m_rush );

		if( !m_aliases.install( ) )
			add_problem( "aliases: the game's alias list wasn't found; a key bound to an alias records no Action "
			             "commands in a run's demo" );

		if( !m_game_config.hook_writer( ) )
			add_problem( "engine bridge: the game's config writer isn't hooked on this build; a quit with a viewsnap "
			             "armed or a custom action on saves the values they hold until the next start" );
	}

	// what the client draws in the world: the ghost's model and the overlay.
	void EngineBridge::install_world( ) {
		if( m_interfaces.base_client( ) ) {
			const char* problem{ };

			PlayerModel::sources_t sources{ };
			sources.m_model_info      = m_model_info;
			sources.m_model_render    = m_interfaces.model_render( );
			sources.m_material_system = m_material_system;

			if( !m_player_model.install( sources, problem ) && problem )
				add_problem( problem );
		}

		// the world overlay against the scene's depth; without it the
		// UI draws the overlay whole over the picture.
		if( m_screen_lines ) {
			const char* problem{ };

			SceneDepth::sources_t sources{ };
			sources.m_materials       = m_material_system;
			sources.m_lines           = m_screen_lines;
			sources.m_project         = &scene_frame;
			sources.m_project_context = this;

			if( !m_scene_depth.install( sources, problem ) && problem )
				add_problem( problem );
		}
	}

	// instant savestates, when the client hooked the engine as it loaded.
	void EngineBridge::install_savestates( sdk::IInputSystem* input_system, const char* held_problem ) {
		if( m_savestates.connect( m_commands,
		                          savestates::engine_t{ file_system( ), m_interfaces.base_client( ),
		                                                m_interfaces.engine_sound( ), input_system,
		                                                m_held_input.spans( ), m_held_input.span_count( ) } ) &&
		    !savestates::keeps_held_input( ) )
			add_problem( held_problem
			                 ? held_problem
			                 : "savestates: the held keys can't be kept through a load; a load lets go of every key" );

		if( !m_savestates.available( ) )
			return;

		if( !m_online_guest.install( ) )
			add_problem(
			    "savestates: a guest's connection wasn't recognized in this engine; they stay off in online coop" );
	}

	void EngineBridge::hook_client( ) {
		hook_levels( );

		// the client's own globals give the tick on a coop guest.
		m_client_globals = &sdk::gpGlobals;
		if( !m_client_globals )
			add_problem( "engine bridge: the client's globals weren't found; the tick on a coop guest stays 0" );

		// the stock crosshair's ShouldDraw: its answer, each time the
		// HUD asks, says whether the game draws its crosshair.
		if( !m_ShouldDraw.install_in_table< &ShouldDraw >( &sdk::CHUDQuickInfo::ShouldDraw, sdk::client( ) ) )
			add_problem( "engine bridge: the stock crosshair's draw check wasn't found; the custom crosshair draws "
			             "whenever a map is shown" );

		find_single_player_start( );
	}

	// the level hooks: map_loaded and level_start follow the client's level init,
	// level_end its level shutdown, and the client's shutdown fires client_shutdown,
	// then takes every hook out while the game's modules are still loaded.
	void EngineBridge::hook_levels( ) {
		sdk::IBaseClientDLL* base_client = m_interfaces.base_client( );
		const Module&        client      = m_modules.m_client;

		// at quit the hooks come out.
		if( m_Shutdown.install< &Shutdown >( &base_client->Shutdown, client ) )
			set_hooked( event_t::client_shutdown );
		else
			add_problem( "engine bridge: the client's Shutdown couldn't be hooked; hooks stay in at quit and "
			             "client_shutdown is off" );

		// a level needs both of its hooks: one without the other goes again.
		const bool level_init =
		    m_LevelInitPostEntity.install< &LevelInitPostEntity >( &base_client->LevelInitPostEntity, client );
		const bool level_end = m_LevelShutdown.install< &LevelShutdown >( &base_client->LevelShutdown, client );
		if( level_init && level_end ) {
			for( const event_t event :
			     { event_t::map_loaded, event_t::level_start, event_t::level_end, event_t::restart } )
				set_hooked( event );
		}
		else {
			m_LevelInitPostEntity.remove( );
			m_LevelShutdown.remove( );
			add_problem( "engine bridge: the client's level hooks failed; map_loaded, level_start, level_end and "
			             "restart are off" );
		}
	}

	// the front end's single-player start, which the challenge mode menu
	// uses. both calls must land in the client module.
	void EngineBridge::find_single_player_start( ) {
		const Module client    = sdk::client( );
		const auto   game_data = &sdk::CUIGameData::Get;
		const auto   play      = &sdk::CUIGameData::InitiateSinglePlayerPlay;

		m_starts_single_player = client.contains( game_data.m_address ) && client.contains( play.m_address );
		if( !m_starts_single_player )
			add_problem( "engine bridge: the game's single-player start wasn't found; Continue sets sv_bonus_challenge "
			             "after the level starts instead" );
	}

	void EngineBridge::install_ui_sound( ) {
		if( !m_interfaces.engine_sound( ) )
			return;

		const auto find   = &sdk::FindOrPrecacheSound;
		m_marks_ui_sounds = static_cast< bool >( find );

		if( !m_marks_ui_sounds )
			add_problem( "engine bridge: the engine's UI sound mark wasn't found; a menu sound in the pause menu plays "
			             "when the game resumes" );
	}

	void EngineBridge::install_server( ) {
		// the server's own interfaces.
		const sdk::InterfaceFactory factory{ m_modules.m_server };
		auto*                       game_dll    = factory ? factory.get< sdk::IServerGameDLL >( ) : nullptr;
		auto*                       player_info = factory ? factory.get< sdk::IPlayerInfoManager >( ) : nullptr;

		m_server_globals = player_info ? player_info->GetGlobalVars( ) : nullptr;
		if( !game_dll || !m_server_globals ) {
			add_problem(
			    "engine bridge: the server module or its interfaces weren't found; every server event is off" );

			return;
		}

		// once per server tick: players, spawns and the challenge mode timer.
		if( !m_GameFrame.install< &GameFrame >( &game_dll->GameFrame, m_modules.m_server ) ) {
			add_problem( "engine bridge: the server's GameFrame couldn't be hooked; every server event is off" );
			return;
		}

		set_hooked( event_t::player_spawn );
		set_hooked( event_t::server_tick );

		// each of the rest reports its own problem and leaves the others on.
		hook_level_init( *game_dll );
		hook_entity_inputs( );
		hook_portal_placement( );
		hook_run_start( );
		hook_usercmds( );
		hook_challenge_mode_end( );
		find_seconds_taken( );
		find_player_placement( );
		find_global_states( );

		if( !UnhurtRobots::install( m_modules.m_server ) )
			add_problem( "engine bridge: the robots' damage couldn't be hooked; a recorded partner explodes at what would "
			             "kill it, and lives on" );

		// the players' funnel fields; nothing is scanned.
		set_hooked( event_t::crouch_fly );

		if( !m_interfaces.engine_trace( ) )
			add_problem( "engine bridge: the engine's trace wasn't found; what is in the recorded partner's way can't "
			             "be checked" );
	}

	// the level's start, before its entities spawn: challenge mode for
	// a coop map's end flags.
	void EngineBridge::hook_level_init( sdk::IServerGameDLL& game_dll ) {
		if( !m_LevelInit.install< &LevelInit >( &game_dll.LevelInit, m_modules.m_server ) )
			add_problem( "engine bridge: the server's LevelInit couldn't be hooked; a coop map started in challenge "
			             "mode has no end flags" );
	}

	// entity inputs: AcceptInput is shared by every entity class. the
	// hooks that move a function's first bytes go in on the game thread, the
	// only one that runs these.
	void EngineBridge::hook_entity_inputs( ) {
		if( m_AcceptInput.install< &AcceptInput >( &sdk::CBaseEntity::AcceptInput ) )
			set_hooked( event_t::entity_input );
		else
			add_problem(
			    "engine bridge: the server's AcceptInput wasn't found or couldn't be hooked; entity_input is off" );
	}

	void EngineBridge::hook_portal_placement( ) {
		if( m_PlaceAfterShot.install< &PlaceAfterShot >( &sdk::CProp_Portal::PlaceAfterShot ) )
			set_hooked( event_t::portal_placed );
		else
			add_problem(
			    "engine bridge: the portal placement wasn't found or couldn't be hooked; portal_placed is off" );
	}

	void EngineBridge::hook_run_start( ) {
		if( !m_StartRun.install< &StartRun >( &sdk::CPortalMPGameRules::StartRun ) )
			add_problem( "engine bridge: the game's start of a coop run wasn't found; a map's own timers are behind "
			             "the recorded partner's run" );

		if( !m_unsaved_marks.install( m_interfaces.engine_server( ), m_modules.m_engine, sdk::KeyValuesSystem( ) ) )
			add_problem( "engine bridge: the engine's commands to players couldn't be hooked; with a coop lobby open, "
			             "Solo Co-op can save coop maps as finished" );
	}

	// every user command a player sends: without it the input HUD sees
	// only the last command of each tick.
	void EngineBridge::hook_usercmds( ) {
		if( !m_ProcessUsercmds.install< &ProcessUsercmds >( &sdk::CBasePlayer::ProcessUsercmds ) )
			add_problem( "engine bridge: the server's user command processing wasn't found; the input HUD sees one "
			             "command per tick" );
	}

	// the end flags: one class overrides the touch handler, so it has
	// exactly one vtable slot.
	void EngineBridge::hook_challenge_mode_end( ) {
		const auto touch = &sdk::CChallengeModeEndNode::Touch;

		if( m_Touch.install_in_table< &Touch >( touch, sdk::server( ) ) ) {
			m_sad_horn = touch.mark( 1 ).value< std::int32_t >( );
			set_hooked( event_t::cm_flags );
		}
		else {
			add_problem( "engine bridge: the challenge mode end flags weren't found; cm_flags and cm_timer_stop's "
			             "finish are off" );
		}
	}

	// the challenge mode timer reads the statistic UpdateSecondsTaken writes.
	void EngineBridge::find_seconds_taken( ) {
		m_seconds_taken = sdk::CBasePlayer::UpdateSecondsTaken.find( ).mark( 1 ).value< std::int32_t >( );

		if( m_seconds_taken.known( ) && m_bonus_challenge && m_Touch.installed( ) ) {
			set_hooked( event_t::cm_timer_start );
			set_hooked( event_t::cm_timer_stop );
		}
		else {
			add_problem( "engine bridge: the challenge mode timer's statistic or sv_bonus_challenge wasn't found; "
			             "cm_timer_start and cm_timer_stop are off" );
		}
	}

	// placing a player every tick.
	void EngineBridge::find_player_placement( ) {
		m_places_players = &sdk::CBaseEntity::SetAbsOrigin && &sdk::CBaseEntity::SetAbsVelocity;

		if( !m_places_players )
			add_problem( "engine bridge: the server's SetAbsOrigin or SetAbsVelocity wasn't found; the recorded "
			             "partner is placed by teleports" );
	}

	// the coop progress reset's dialogue flags.
	void EngineBridge::find_global_states( ) {
		m_sets_global_states = &sdk::GlobalEntity_GetIndex && &sdk::GlobalEntity_SetCounter;

		if( !m_sets_global_states )
			add_problem( "engine bridge: the server's global states weren't found; the coop progress reset keeps the "
			             "dialogue flags" );
	}

	void EngineBridge::turn_off( event_t event, const char* problem ) noexcept {
		m_hooked[ static_cast< std::size_t >( event ) ] = false;
		m_events->set_available( event, false );
		add_problem( problem );
	}

	// the first player on the server had their fields looked for. what misses one of them is turned off.
	void EngineBridge::check_found_fields( ) noexcept {
		if( m_fields_checked )
			return;

		m_fields_checked   = true;
		const auto& entity = sdk::CBaseEntity::fields( );
		const auto& player = sdk::CBasePlayer::fields( );

		if( !entity.movement_known( ) )
			turn_off( event_t::player_spawn, "engine bridge: the server's player fields weren't found; the players' "
			                                 "movement is unknown and player_spawn is off" );

		if( !entity.names_known( ) )
			turn_off( event_t::entity_input, "engine bridge: the entities' names weren't found; entity_input is off" );

		if( !player.iNumPortalsPlaced.known( ) )
			turn_off( event_t::portal_placed,
			          "engine bridge: the player's portals placed weren't found; portal_placed is off" );

		if( !player.m_hTractorBeam.known( ) )
			turn_off( event_t::crouch_fly,
			          "engine bridge: the player's funnel fields weren't found; crouch_fly is off" );

		if( !player.m_InAirState.known( ) )
			add_problem( "engine bridge: the player's jump field wasn't found; a recorded partner may crouch in a jump" );

		if( !entity.m_fFlags.known( ) || !player.m_hViewEntity.known( ) )
			add_problem( "engine bridge: the player's flags or view entity field wasn't found; a player the game holds "
			             "counts as free" );

		if( !entity.m_vecViewOffset.known( ) )
			add_problem(
			    "engine bridge: the player's view offset field wasn't found; the HUD's position shows no eye" );
	}

	void EngineBridge::remove_hooks( ) {
		// nothing watches for a match session from here on.
		if( m_finished_courses.written( ) && m_level.loaded( ) )
			put_back_courses( );

		m_hooks_removed = true;

		// the server first: its hooks reach into the client's state.
		m_Touch.remove( );
		m_DispatchUserMessage.remove( );
		m_ShouldDraw.remove( );

		for( auto& drawn : m_crosshair_drawn )
			drawn.store( -1, std::memory_order_relaxed );

		UnhurtRobots::remove( );
		m_ProcessUsercmds.remove( );
		m_command_sources[ 0 ] = m_command_sources[ 1 ] = { };
		m_StartRun.remove( );
		m_unsaved_marks.remove( );
		m_finished_courses.want( FinishedCourses::off );
		m_rush.remove( );
		m_PlaceAfterShot.remove( );
		m_AcceptInput.remove( );
		m_GameFrame.remove( );
		m_LevelInit.remove( );
		// then the engine's, and what the client draws and loads.
		m_demo_recorder_data.remove( );
		m_SetSignonState.remove( );
		m_online_guest.remove( );
		m_StopRecording.remove( );
		m_StartRecording.remove( );
		m_demo_player.remove( );
		m_key_releases.remove( );
		m_command_watch.remove( );
		m_player_model.remove( );
		m_player_fade.remove( );
		m_save_redirect.remove( );
		m_scene_depth.remove( );
		m_search_paths.remove( );
		m_search_paths.connect( nullptr );
		m_asset_mounts.remove( );
		m_file_system = nullptr;
		// the client's own hooks last. its Shutdown's stays for whoever
		// called this: that hook may be running now.
		m_LevelShutdown.remove( );
		m_LevelInitPostEntity.remove( );
		m_FrameStageNotify.remove( );

		m_debug.stop( );
		remove_coop_level_timing( );

		// the console's callbacks and commands.
		if( m_variable_callback && m_interfaces.cvar( ) )
			m_interfaces.cvar( )->RemoveGlobalChangeCallback( &variable_changed );

		m_variable_callback = false;
		m_variable_listener = nullptr;
		m_guest.disconnect( );
		m_game_config.remove( );
		name_second_player( nullptr );
		m_second_name = nullptr;
		m_captions.disconnect( );
		m_script_compiler.remove( );
		m_console_capture.remove( );
		m_commands.disconnect( );
		m_interfaces.disconnect( );
		// nothing of the game's is used from here on.
		m_engine_client   = nullptr;
		m_material_system = nullptr;
		m_server_globals  = nullptr;
		m_client_globals  = nullptr;
		m_demo_recorder   = nullptr;
		m_engine_server   = nullptr;
		m_model_info      = nullptr;

		for( std::size_t index = 0; index < event_count; ++index ) {
			m_hooked[ index ] = false;

			if( m_events && static_cast< event_t >( index ) != event_t::mode_changed )
				m_events->set_available( static_cast< event_t >( index ), false );
		}
	}

	// an event can fire when its hook is in, and, for the server-only ones, when the server
	// runs in this process (single player or coop host). a coop guest fires some of those
	// from what the client sees instead (coop_guest.cpp); the rest stay off there.
	void EngineBridge::update_availability( ) {
		if( !m_events )
			return;

		for( std::size_t index = 0; index < event_count; ++index ) {
			const auto event = static_cast< event_t >( index );
			if( event == event_t::mode_changed )
				continue;

			const bool guest = m_role == coop_role_t::guest && server_only( event );
			m_events->set_available( event, guest ? m_guest.fires( event ) : m_hooked[ index ] );
		}
	}
}
