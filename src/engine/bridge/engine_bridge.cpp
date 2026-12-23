#include "engine_bridge.h"

#include "console.h"
#include "engine_signatures.h"
#include "game_profile.h"
#include "interface_factory.h"
#include "interfaces/input_system.h"
#include "os.h"
#include "text.h"
#include "vmt.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <limits>

namespace p2sr {
	EngineBridge* EngineBridge::m_instance{ };

	std::atomic< EngineBridge::frame_stage_notify_fn_t >    EngineBridge::m_original_frame_stage_notify{ };
	std::atomic< EngineBridge::client_void_fn_t >           EngineBridge::m_original_client_shutdown{ };
	std::atomic< EngineBridge::client_void_fn_t >           EngineBridge::m_original_level_init_post_entity{ };
	std::atomic< EngineBridge::client_void_fn_t >           EngineBridge::m_original_level_shutdown{ };
	std::atomic< EngineBridge::game_frame_fn_t >            EngineBridge::m_original_game_frame{ };
	std::atomic< EngineBridge::level_init_fn_t >            EngineBridge::m_original_level_init{ };
	std::atomic< EngineBridge::start_recording_fn_t >       EngineBridge::m_original_start_recording{ };
	std::atomic< EngineBridge::stop_recording_fn_t >        EngineBridge::m_original_stop_recording{ };
	std::atomic< EngineBridge::set_signon_state_fn_t >      EngineBridge::m_original_set_signon_state{ };
	std::atomic< EngineBridge::accept_input_fn_t >          EngineBridge::m_original_accept_input{ };
	std::atomic< EngineBridge::accept_input_pointer_fn_t >  EngineBridge::m_original_accept_input_pointer{ };
	std::atomic< EngineBridge::coop_start_fn_t >            EngineBridge::m_original_coop_start{ };
	std::atomic< EngineBridge::portal_placement_fn_t >      EngineBridge::m_original_portal_placement{ };
	std::atomic< EngineBridge::end_touch_fn_t >             EngineBridge::m_original_end_touch{ };
	std::atomic< EngineBridge::process_usercmds_fn_t >      EngineBridge::m_original_process_usercmds{ };
	std::atomic< EngineBridge::dispatch_user_message_fn_t > EngineBridge::m_original_dispatch_user_message{ };
	std::atomic< EngineBridge::should_draw_fn_t >           EngineBridge::m_original_crosshair_should_draw{ };

	namespace {
		// the search path id of the folder demos are recorded into.
		constexpr const char* demo_path_id{ "P2SR_DEMOS" };
		// and of the folder run saves are kept in.
		constexpr const char* run_save_path_id{ "P2SR_SAVES" };

		// Portal 2's default cl_forwardspeed and cl_sidespeed, used when the
		// cvars can't be read.
		constexpr float default_move_speed{ 175.0f };

		// the events only the server sees: a coop guest of a stock host
		// can't fire them.
		constexpr bool server_only( event_t event ) noexcept {
			return event == event_t::player_spawn || event == event_t::cm_timer_start ||
			       event == event_t::cm_timer_stop || event == event_t::entity_input ||
			       event == event_t::portal_placed || event == event_t::cm_flags || event == event_t::crouch_fly;
		}

		float normalised_move( float move, const con_var_t* speed ) noexcept {
			const float maximum = speed && speed->value_float( ) > 0.0f ? speed->value_float( ) : default_move_speed;
			const float value   = move / maximum;
			return value > 1.0f ? 1.0f : value < -1.0f ? -1.0f : value;
		}
	}

	const char* bridge_state_text( bridge_state_t state ) noexcept {
		switch( state ) {
		case bridge_state_t::off:
			return "off";
		case bridge_state_t::waiting:
			return "waiting for the game to load";
		case bridge_state_t::hooked:
			return "waiting for the first frame";
		case bridge_state_t::running:
			return "running";
		case bridge_state_t::unsupported:
			return "off: not available on this OS yet";
		case bridge_state_t::failed:
			return "off: the client module couldn't be hooked";
		default:
			return "unknown";
		}
	}

	EngineBridge::~EngineBridge( ) {
		remove( );
	}

	bool EngineBridge::install( Events& events, game_state_t& state, status_fn_t status, void* status_context ) {
		if( m_installed )
			return true;
		if( m_instance )
			return false;

		m_events         = &events;
		m_game_state     = &state;
		m_status         = status;
		m_status_context = status_context;
		m_signatures     = &game::portal2_engine_signatures( );
		m_problem_count.store( 0, std::memory_order_relaxed );
		m_hooks_removed     = false;
		m_game_thread_ready = false;
		for( std::size_t index = 0; index < event_count; ++index ) {
			m_hooked[ index ]       = false;
			m_guest_source[ index ] = false;
			if( static_cast< event_t >( index ) != event_t::mode_changed )
				events.set_available( static_cast< event_t >( index ), false );
		}

		m_instance = this;
		m_stop.store( false, std::memory_order_relaxed );
		set_state( bridge_state_t::waiting );
		try {
			m_watcher = std::thread{ [ this ] { watch( ); } };
		} catch( ... ) {
			m_instance = nullptr;
			set_state( bridge_state_t::off );
			return false;
		}
		m_installed = true;

		return true;
	}

	void EngineBridge::remove( ) {
		if( !m_installed )
			return;

		m_stop.store( true, std::memory_order_relaxed );
		if( m_watcher.joinable( ) )
			m_watcher.join( );

		// after the game's shutdown the hooks are already out; never touch a
		// module that may be unloaded by now.
		const bool client_loaded = m_signatures && m_signatures->client_module &&
		                           os::find_module( m_signatures->client_module ) != 0;
		if( !m_hooks_removed && client_loaded ) {
			// the client unloads while the game runs on: a recording ends
			// here, so the demo stamps sign it before the hooks come out.
			stop_recording( );
			remove_hooks( );
		}

		m_steam_user.disconnect( );
		if( m_instance == this )
			m_instance = nullptr;
		set_state( bridge_state_t::off );
		m_installed = false;
	}

	void EngineBridge::add_problem( const char* text ) noexcept {
		const std::size_t count = m_problem_count.load( std::memory_order_relaxed );
		if( count >= max_problems )
			return;

		m_problems[ count ] = text;
		m_problem_count.store( count + 1, std::memory_order_release );
	}

	void EngineBridge::set_state( bridge_state_t state ) noexcept {
		m_state.store( state, std::memory_order_release );
	}

	void EngineBridge::print_status( print_fn_t print, void* context ) const {
		if( !print )
			return;

		char line[ 512 ];
		std::snprintf( line, sizeof( line ), "[p2sr]   engine bridge  %s", bridge_state_text( state( ) ) );
		print( context, line );
		print_coop_status( print, context );
		if( m_scene_depth.installed( ) ) {
			std::snprintf( line, sizeof( line ),
			               "[p2sr]   world overlay  against the scene's depth (%u frames drawn so, %u whole)",
			               m_scene_depth.drawn( ), m_scene_depth.whole( ) );
			print( context, line );
		}
		if( const std::uint64_t steam_id = local_steam_id( ) ) {
			std::snprintf( line, sizeof( line ), "[p2sr]   steam id       %llu",
			               static_cast< unsigned long long >( steam_id ) );
			print( context, line );
		}

		if( m_events && state( ) == bridge_state_t::running ) {
			// one line listing every event that can't fire right now.
			std::size_t used =
			    static_cast< std::size_t >( std::snprintf( line, sizeof( line ), "[p2sr]   events off    " ) );
			bool any{ };
			for( std::size_t index = 0; index < event_count && used < sizeof( line ); ++index ) {
				const auto event = static_cast< event_t >( index );
				if( event == event_t::mode_changed || m_events->available( event ) )
					continue;
				used += static_cast< std::size_t >(
				    std::snprintf( line + used, sizeof( line ) - used, "%s%s", any ? ", " : "", event_name( event ) ) );
				any = true;
			}
			if( any )
				print( context, line );
		}

		for( std::size_t index = 0; index < problem_count( ); ++index ) {
			std::snprintf( line, sizeof( line ), "[p2sr]     - %s", m_problems[ index ] );
			print( context, line );
		}
	}

	// the watcher: the core loads before any game module, so wait for the
	// client module and hook its frame entry point; that hook does the rest
	// on the game thread.
	void EngineBridge::watch( ) {
		if( !m_signatures->client_module || !m_signatures->engine_module ) {
			add_problem( "engine bridge: no module names for this OS; every game event is off" );
			set_state( bridge_state_t::unsupported );
			return;
		}

		const auto start = std::chrono::steady_clock::now( );
		while( !m_stop.load( std::memory_order_relaxed ) ) {
			if( std::chrono::steady_clock::now( ) - start > std::chrono::milliseconds{ give_up_after_ms } ) {
				add_problem( "engine bridge: the client module never loaded; every game event is off" );
				set_state( bridge_state_t::failed );
				return;
			}

			// a module that is still initialising has no interfaces yet.
			const Module client{ m_signatures->client_module };
			auto*        base_client = client ? sdk::InterfaceFactory{ client }.get< sdk::IBaseClientDLL >( ) : nullptr;
			if( !base_client ) {
				std::this_thread::sleep_for( std::chrono::milliseconds{ poll_interval_ms } );
				continue;
			}

			// the original is published before the slot changes, so the hook
			// can never find it unset.
			void** slot = base_client->FrameStageNotifySlot( );
			m_original_frame_stage_notify.store( reinterpret_cast< frame_stage_notify_fn_t >( *slot ),
			                                     std::memory_order_release );
			if( !m_frame_stage_notify.install( slot, reinterpret_cast< void* >( &FrameStageNotify ) ) ) {
				add_problem(
				    "engine bridge: the client's FrameStageNotify couldn't be hooked; every game event is off" );
				set_state( bridge_state_t::failed );
				return;
			}

			set_state( bridge_state_t::hooked );
			return;
		}
	}

	void EngineBridge::install_game_thread( ) {
		m_game_thread_ready = true;

		// the game thread is the one that prints straight to the console.
		m_modules.refresh( );
		console_connect( m_modules.m_tier0 );

		const game::profile_t* profile = game::active( ) ? game::active( ) : game::detect( m_modules );
		if( profile )
			m_signatures = profile->engine;

		m_interfaces.connect( m_modules );
		m_engine_client = m_interfaces.engine_client( );
		if( !m_engine_client )
			add_problem( "engine bridge: no engine client interface; level, frame and demo events and the key bindings "
			             "are off" );
		install_ui_sound( );

		// the signed-in Steam account, for the boards from the main menu on.
		if( !m_steam_user.connect( m_signatures ? m_signatures->steam_api_module : nullptr ) )
			add_problem(
			    "engine bridge: the Steam API's user exports weren't found; your Steam ID is known once a map loads" );

		// the video config the game options read; a plain static in the
		// material system, so finding it once is enough.
		m_material_system = m_interfaces.material_system( );
		if( !m_material_system || !m_material_system->GetCurrentConfigForVideoCard( ) )
			add_problem(
			    "engine bridge: the material system's video config wasn't found; the display mode stays unknown" );

		if( m_commands.connect( m_interfaces.cvar( ) ) ) {
			m_commands.add( "p2sr_status", "Print the client's state, its features and every problem.",
			                &StatusCommand );
			if( m_trace )
				m_commands.add(
				    "p2sr_trace",
				    "Record frame times; p2sr_trace 0 writes logs/frame_metrics.csv in the user data folder.",
				    &TraceCommand );
			add_debug_commands( );
			m_commands.add( "p2sr_challenge_mode",
			                "Start a challenge mode run of a chamber the way the game's challenge mode menu does: "
			                "p2sr_challenge_mode <map>.",
			                &ChallengeModeCommand );
			m_bonus_challenge  = m_commands.find_variable( "sv_bonus_challenge" );
			m_cheats           = m_commands.find_variable( "sv_cheats" );
			m_timescale        = m_commands.find_variable( "host_timescale" );
			m_player_avoidance = m_commands.find_variable( "portal_use_player_avoidance" );
			if( !m_player_avoidance )
				add_problem( "engine bridge: portal_use_player_avoidance wasn't found; the robots are taken to block "
				             "each other" );
			// the match session's cheat mark follows it (docs/re/coop.md);
			// development-only and hidden, so the console couldn't set it back.
			m_commands.remove_flags( "sv_cheats_flagged", cvar_flag_development_only | cvar_flag_hidden );
			m_cheats_flagged = m_commands.find_variable( "sv_cheats_flagged" );
			// the game's own challenge mode menu sets it; development-only and
			// hidden, so the console couldn't. visible, the client's menu and
			// test scripts start challenge mode the same way. remove( )
			// restores the flags.
			if( m_bonus_challenge )
				m_commands.remove_flags( "sv_bonus_challenge", cvar_flag_development_only | cvar_flag_hidden );
			// the coop lobby holds the game's own auto start while it hosts
			// (frontend/match_lobby.h); development-only, so the console couldn't.
			m_commands.remove_flags( "ui_lobby_noautostart", cvar_flag_development_only );
			// the Video page's Portal gun field of view; development-only,
			// so the console couldn't set it.
			m_commands.remove_flags( "cl_viewmodelfov", cvar_flag_development_only );
			// Solo Co-op's Switch robot key (docs/re/coop.md); development-only,
			// so the console couldn't. it stays a cheat: sv_cheats still decides.
			m_commands.remove_flags( "in_forceuser", cvar_flag_development_only );
			// Slow walk's speeds (game_options/cvar_rows.h): cheats, so
			// challenge mode refused them without sv_cheats. SAR, which the
			// rules allow, frees them the same way; the rules still cap
			// them at the game's 175 (run/rules.h).
			for( const char* name : { "cl_forwardspeed", "cl_backspeed", "cl_sidespeed" } )
				m_commands.remove_flags( name, cvar_flag_cheat | cvar_flag_development_only | cvar_flag_hidden );
			m_force_user    = m_commands.find_variable( "in_forceuser" );
			m_second_name   = m_commands.find_variable( "name2" );
			m_forward_speed = m_commands.find_variable( "cl_forwardspeed" );
			m_side_speed    = m_commands.find_variable( "cl_sidespeed" );
			// a test run's config stays out of the player's Steam Cloud
			// (docs/re/cloud_config.md): the config writer copies each file it
			// writes into remote storage only while cl_cloud_settings' value
			// has bit 0 set. the value is set directly, as SetValue's change
			// callback would write it into the player's registry. kept until
			// the game exits: its config is written at quit before the hooks
			// come out.
			if( m_keep_config_out_of_cloud ) {
				con_var_t* cloud = m_commands.find_variable( "cl_cloud_settings" );
				if( cloud && cloud->m_parent ) {
					cloud->m_parent->m_integer = 0;
					cloud->m_parent->m_float   = 0.0f;
				} else {
					add_problem( "engine bridge: cl_cloud_settings wasn't found; this test run's config may reach the "
					             "player's Steam Cloud" );
				}
			}
		} else {
			add_problem(
			    "engine bridge: the console couldn't be reached; p2sr_status and p2sr_debug_events are missing" );
		}
		// the console's output for the client's own console; without
		// it that console stays off and the stock one stays.
		if( !m_console_capture.install( m_interfaces.cvar( ) ) )
			add_problem( "engine bridge: the console's output can't be captured; the client's console is off and the "
			             "game's own stays" );

		if( m_engine_client && m_interfaces.base_client( ) ) {
			m_hooked[ static_cast< std::size_t >( event_t::frame ) ] = true;
			install_client( );
			install_demo_recorder( );
			// the demo start fix's view of the demo player.
			const char* problem{ };
			if( !m_key_releases.install( m_modules ) )
				add_problem( "engine bridge: the game's input can't be followed; a key with several actions may keep "
				             "some of them held" );
			// installed, it may still name a piece it does without.
			m_demo_player.install( m_modules, *m_signatures, m_engine_client, problem );
			if( problem )
				add_problem( problem );
			if( !m_aliases.install( m_modules, *m_signatures, problem ) && problem )
				add_problem( problem );
		}
		install_server( );
		// what a savestate load keeps held, read from the client's
		// button commands before install_coop wraps them.
		auto* const input_system =
		    m_modules.m_input_system
		        ? static_cast< sdk::IInputSystem* >(
		              sdk::InterfaceFactory{ m_modules.m_input_system }.get( sdk::IInputSystem::version ) )
		        : nullptr;
		const char* held_problem{ };
		m_held_input.find( m_modules, *m_signatures, cvar( ), input_system, held_problem );
		install_coop( );
		if( sdk::IBaseClientDLL* base_client = m_interfaces.base_client( ) ) {
			const char* problem{ };
			if( !m_player_model.install( m_modules, *m_signatures, base_client->GetAllClasses( ), m_model_info,
			                             m_interfaces.model_render( ), m_material_system, problem ) &&
			    problem )
				add_problem( problem );
		}
		// the world overlay against the scene's depth; without it the
		// UI draws the overlay whole over the picture.
		if( m_screen_lines && m_signatures ) {
			const char* problem{ };
			if( !m_scene_depth.install( m_modules, *m_signatures, m_material_system, m_screen_lines, &SceneFrame, this,
			                            problem ) &&
			    problem )
				add_problem( problem );
		}

		// instant savestates, when the client hooked the engine as it loaded.
		if( m_savestates.connect( m_commands,
		                          savestates::engine_t{ file_system( ), m_interfaces.base_client( ),
		                                                m_interfaces.engine_sound( ), input_system,
		                                                m_held_input.spans( ), m_held_input.span_count( ) } ) &&
		    !savestates::keeps_held_input( ) )
			add_problem( held_problem
			                 ? held_problem
			                 : "savestates: the held keys can't be kept through a load; a load lets go of every key" );
		if( m_savestates.available( ) &&
		    !( m_signatures && m_modules.m_engine && m_online_guest.install( m_modules.m_engine, *m_signatures ) ) )
			add_problem(
			    "savestates: a guest's connection wasn't recognized in this engine; they stay off in online coop" );

		update_availability( );
		set_state( bridge_state_t::running );
	}

	void EngineBridge::install_client( ) {
		// the level hooks: map_loaded and level_start follow the client's
		// level init, level_end its level shutdown, and the client's shutdown
		// fires client_shutdown, then takes every hook out while the game's
		// modules are still loaded.
		sdk::IBaseClientDLL* base_client = m_interfaces.base_client( );
		m_original_client_shutdown.store( reinterpret_cast< client_void_fn_t >( *base_client->ShutdownSlot( ) ),
		                                  std::memory_order_release );
		if( m_client_shutdown.install( base_client->ShutdownSlot( ), reinterpret_cast< void* >( &ClientShutdown ) ) )
			m_hooked[ static_cast< std::size_t >( event_t::client_shutdown ) ] = true;
		else
			add_problem( "engine bridge: the client's Shutdown couldn't be hooked; hooks stay in at quit and "
			             "client_shutdown is off" );

		m_original_level_init_post_entity.store(
		    reinterpret_cast< client_void_fn_t >( *base_client->LevelInitPostEntitySlot( ) ),
		    std::memory_order_release );
		m_original_level_shutdown.store( reinterpret_cast< client_void_fn_t >( *base_client->LevelShutdownSlot( ) ),
		                                 std::memory_order_release );
		const bool level_init = m_level_init_post_entity.install( base_client->LevelInitPostEntitySlot( ),
		                                                          reinterpret_cast< void* >( &LevelInitPostEntity ) );
		const bool level_end  = m_level_shutdown.install( base_client->LevelShutdownSlot( ),
		                                                  reinterpret_cast< void* >( &LevelShutdown ) );
		if( level_init && level_end ) {
			for( const event_t event :
			     { event_t::map_loaded, event_t::level_start, event_t::level_end, event_t::restart } )
				m_hooked[ static_cast< std::size_t >( event ) ] = true;
		} else {
			m_level_init_post_entity.remove( );
			m_level_shutdown.remove( );
			add_problem( "engine bridge: the client's level hooks failed; map_loaded, level_start, level_end and "
			             "restart are off" );
		}

		// the client's own globals give the tick on a coop guest. the
		// signature must be the HudUpdate the client's vtable points to.
		const Address hud_update = m_modules.m_client.find( m_signatures->client_hud_update );
		if( hud_update && hud_update == base_client->HudUpdateAddress( ) )
			m_client_globals =
			    hud_update.operand< sdk::client_globals_t** >( m_signatures->xref_client_hud_update_globals );
		else
			add_problem( "engine bridge: the client's globals weren't found; the tick on a coop guest stays 0" );

		// the stock crosshair's ShouldDraw: its answer, each time the
		// HUD asks, says whether the game draws its crosshair.
		const Address should_draw = m_signatures->crosshair_should_draw
		                                ? m_modules.m_client.find( m_signatures->crosshair_should_draw )
		                                : Address{ };
		void**        draw_slot   = should_draw ? m_modules.m_client.unique_slot( should_draw ) : nullptr;
		if( draw_slot )
			m_original_crosshair_should_draw.store( reinterpret_cast< should_draw_fn_t >( *draw_slot ),
			                                        std::memory_order_release );
		if( !draw_slot ||
		    !m_crosshair_should_draw.install( draw_slot, reinterpret_cast< void* >( &CrosshairShouldDraw ) ) )
			add_problem( "engine bridge: the stock crosshair's draw check wasn't found; the custom crosshair draws "
			             "whenever a map is shown" );

		// the front end's single-player start, which the challenge mode menu
		// uses. both calls must land in the client module.
		const Address start_site = m_modules.m_client.find( m_signatures->start_single_player );
		const Address ui_game_data =
		    start_site ? start_site.add( m_signatures->xref_start_single_player_ui ).call_target( ) : Address{ };
		const Address start_play =
		    start_site ? start_site.add( m_signatures->xref_start_single_player_play ).call_target( ) : Address{ };
		if( m_modules.m_client.contains( ui_game_data ) && m_modules.m_client.contains( start_play ) ) {
			m_ui_game_data        = ui_game_data.as< ui_game_data_fn_t >( );
			m_start_single_player = start_play.as< start_single_player_fn_t >( );
		} else {
			add_problem( "engine bridge: the game's single-player start wasn't found; Continue sets sv_bonus_challenge "
			             "after the level starts instead" );
		}
	}

	bool EngineBridge::start_challenge_mode( const char* map ) {
		if( !can_start_challenge_mode( ) || !map || !map[ 0 ] )
			return false;

		// a session made while a map runs ends with that map: the server's
		// `map` for it, or the disconnect a map from challenge mode adds,
		// leaves the map, which ends every match session. the map is left
		// first, and on_frame starts the chamber at the menu.
		if( m_engine_client && m_engine_client->IsConnected( ) ) {
			if( !m_challenge_start.queue( map ) )
				return false;
			if( !run_command( "disconnect" ) ) {
				m_challenge_start.clear( );
				return false;
			}
			return true;
		}

		m_challenge_start.clear( );
		return start_challenge_session( map );
	}

	bool EngineBridge::start_challenge_session( const char* map ) {
		void* ui_game_data = m_ui_game_data( );
		if( !ui_game_data )
			return false;

		// no save; the play type the challenge mode dialog passes.
		m_start_single_player( ui_game_data, map, nullptr, "challenge" );
		return true;
	}

	// the recorder is found the way p2boost finds it: the operand of
	// `mov ecx, [recorder]` in CClientState::Disconnect. SAR may have swapped
	// its vtable for a copy, so the slots are hooked in whatever vtable the
	// recorder has now, after checking the RTTI locator in front of slot 0
	// still belongs to the engine.
	void EngineBridge::install_demo_recorder( ) {
		const Address disconnect = m_modules.m_engine.find( m_signatures->client_state_disconnect );
		// `mov ecx, [imm32]` (8B 0D) on Windows, `mov eax, [imm32]` (A1) on
		// Linux; either way the operand is the recorder pointer's address.
		const Address operand  = disconnect ? disconnect.add( m_signatures->xref_client_state_disconnect_demo_recorder )
		                                    : Address{ };
		const bool    loads    = operand && ( operand.operand< std::uint16_t >( -2 ) == 0x0d8b ||
                                        operand.operand< std::uint8_t >( -1 ) == 0xa1 );
		auto*         recorder = loads ? operand.to< Address >( ).to< sdk::CDemoRecorder* >( ) : nullptr;
		void**        methods  = vmt_of( recorder );
		if( !methods || !m_modules.m_engine.contains( Address{ methods[ -1 ] } ) ) {
			add_problem( "engine bridge: the demo recorder wasn't found; demo_start and demo_stop are off" );
			return;
		}

		void** start_slot = recorder->StartRecordingSlot( );
		void** stop_slot  = recorder->StopRecordingSlot( );
		void** state_slot = recorder->SetSignonStateSlot( );
		m_original_start_recording.store( reinterpret_cast< start_recording_fn_t >( *start_slot ),
		                                  std::memory_order_release );
		m_original_stop_recording.store( reinterpret_cast< stop_recording_fn_t >( *stop_slot ),
		                                 std::memory_order_release );
		m_original_set_signon_state.store( reinterpret_cast< set_signon_state_fn_t >( *state_slot ),
		                                   std::memory_order_release );
		if( !m_start_recording.install( start_slot, reinterpret_cast< void* >( &StartRecording ) ) ||
		    !m_stop_recording.install( stop_slot, reinterpret_cast< void* >( &StopRecording ) ) ||
		    !m_set_signon_state.install( state_slot, reinterpret_cast< void* >( &SetSignonState ) ) ) {
			m_start_recording.remove( );
			m_stop_recording.remove( );
			m_set_signon_state.remove( );
			add_problem( "engine bridge: the demo recorder couldn't be hooked; demo_start and demo_stop are off" );
			return;
		}

		m_demo_recorder                                               = recorder;
		m_hooked[ static_cast< std::size_t >( event_t::demo_start ) ] = true;
		m_hooked[ static_cast< std::size_t >( event_t::demo_stop ) ]  = true;

		// custom data for the demo stamps; without it demos are
		// recorded unstamped.
		if( !m_demo_recorder_data.install( recorder, m_signatures->demo_recorder_record_custom_data_slot,
		                                   m_interfaces.cvar( ) ) )
			add_problem( "engine bridge: the demo recorder's custom data isn't known on this OS or couldn't be hooked; "
			             "demos aren't stamped" );
		// a relative demo name is recorded into the game folder.
		else if( m_engine_client )
			m_demo_recorder_data.set_game_directory( m_engine_client->GetGameDirectory( ) );
	}

	bool EngineBridge::start_recording( const char* path ) {
		sdk::IBaseClientDLL* base_client = m_interfaces.base_client( );
		if( !path || !path[ 0 ] || !m_demo_recorder || m_hooks_removed || !base_client )
			return false;

		// the checks and calls of the engine's DemoRecord, in its order
		// (docs/re/engine_events.md). the start goes through the hooked slot,
		// so demo_start fires as for any recording.
		if( m_demo_recorder->IsRecording( ) || ( m_engine_client && m_engine_client->IsPlayingDemo( ) ) )
			return false;

		// the folder the demo goes to has to be a search path first.
		const std::string folder = folder_of( path );
		if( folder.empty( ) || folder.size( ) >= sizeof( m_demo_folder ) || !allow_writes_to( folder.c_str( ) ) )
			return false;

		char refusal[ 260 ]{ };
		if( !base_client->CanRecordDemo( refusal, sizeof( refusal ) ) ) {
			console_print( "[p2sr] demos: %s\n", refusal );
			return false;
		}

		base_client->OnDemoRecordStart( path );
		m_demo_recorder->StartRecording( path, false );
		return m_demo_recorder->IsRecording( );
	}

	bool EngineBridge::allow_writes_to( const char* folder ) {
		if( std::strcmp( folder, m_demo_folder ) == 0 )
			return true;
		if( !file_system( ) )
			return false;

		// one folder at a time: the previous one goes.
		if( m_demo_folder[ 0 ] )
			m_file_system->RemoveSearchPath( m_demo_folder, demo_path_id );
		m_file_system->AddSearchPath( folder, demo_path_id, true );
		copy_text( m_demo_folder, folder );
		return true;
	}

	sdk::IFileSystem* EngineBridge::file_system( ) {
		if( !m_file_system && m_signatures && !m_hooks_removed ) {
			const Module module{ m_signatures->file_system_module };
			m_file_system = module ? sdk::InterfaceFactory{ module }.get< sdk::IFileSystem >( ) : nullptr;
		}

		return m_file_system;
	}

	AssetMounts* EngineBridge::asset_mounts( ) {
		if( !m_asset_mounts.installed( ) && m_signatures && m_game_thread_ready && !m_hooks_removed )
			m_asset_mounts.install( file_system( ), m_material_system, m_interfaces.cvar( ), m_modules.m_engine,
			                        *m_signatures );

		return m_asset_mounts.installed( ) ? &m_asset_mounts : nullptr;
	}

	bool EngineBridge::asset_mounts_supported( ) const noexcept {
		return m_signatures && m_signatures->file_system_module && AssetMounts::supported( *m_signatures );
	}

	bool EngineBridge::save_redirect_supported( ) const noexcept {
		return m_signatures && m_signatures->file_system_module && m_signatures->file_system_open_ex_slot;
	}

	bool EngineBridge::redirect_saves( const char* run_saves ) {
		if( m_save_redirect.installed( ) )
			return true;
		if( !run_saves || !run_saves[ 0 ] || std::strlen( run_saves ) >= sizeof( m_run_save_folder ) ||
		    !file_system( ) ) {
			add_problem( "engine bridge: the file system wasn't found; run saves are off" );
			return false;
		}

		// the file system writes only under a search path (docs/re/engine_events.md).
		m_file_system->AddSearchPath( run_saves, run_save_path_id, true );
		copy_text( m_run_save_folder, run_saves );
		if( !m_save_redirect.install( m_file_system, *m_signatures, run_saves ) ) {
			remove_save_search_paths( );
			add_problem( "engine bridge: the file system's open, size, exists, rename, remove or write couldn't be "
			             "hooked; run saves are off" );
			return false;
		}

		return true;
	}

	void EngineBridge::remove_save_search_paths( ) {
		if( m_file_system && m_run_save_folder[ 0 ] )
			m_file_system->RemoveSearchPath( m_run_save_folder, run_save_path_id );
		m_run_save_folder[ 0 ] = '\0';
	}

	void EngineBridge::stop_recording( ) {
		if( !m_demo_recorder || m_hooks_removed )
			return;

		if( m_demo_recorder->IsRecording( ) )
			m_demo_recorder->StopRecording( );
	}

	// ClientCmd_Unrestricted queues the line, so commands like map run where
	// the console would run them, not inside the frame hook that asked.
	std::uint64_t EngineBridge::local_steam_id( ) const noexcept {
		if( m_hooks_removed )
			return 0;
		// Steam's answer first; the local player's info, which only exists in
		// a map, when Steam has none.
		return m_steam_user.steam_id_or(
		    []( const void* context ) -> std::uint64_t {
			    sdk::IVEngineClient* engine_client = static_cast< const EngineBridge* >( context )->m_engine_client;
			    if( !engine_client )
				    return 0;
			    alignas( 8 ) std::uint8_t info[ player_info_size ]{ };
			    const int                 local = engine_client->GetLocalPlayer( );
			    if( local <= 0 || !engine_client->GetPlayerInfo( local, info ) )
				    return 0;
			    return steam_id_from_player_info( info );
		    },
		    this );
	}

	bool EngineBridge::play_demo( const char* path ) {
		char command[ 600 ];
		if( !m_demo_recorder || m_hooks_removed || !play_demo_command( path, command, sizeof( command ) ) )
			return false;
		if( m_demo_recorder->IsRecording( ) )
			return false;
		return run_command( command );
	}

	bool EngineBridge::teleport( std::int32_t player, const vector_t* position, const vector_t* angles,
	                             const vector_t* velocity ) {
		// the server has to run here; a coop guest's partner owns it.
		if( m_hooks_removed || !m_server_active || m_game_state->m_coop_role == coop_role_t::guest ||
		    !m_signatures->base_entity_teleport_slot )
			return false;
		sdk::CBasePlayer* entity = player_entity( player );
		if( !entity )
			return false;

		entity->Teleport( position, angles, velocity, true );
		return true;
	}

	bool EngineBridge::place_player( std::int32_t player, const vector_t& position, const vector_t& velocity ) {
		if( m_hooks_removed || !m_server_active || m_game_state->m_coop_role == coop_role_t::guest ||
		    !m_set_abs_origin || !m_set_abs_velocity )
			return false;
		void* entity = player_entity( player );
		if( !entity )
			return false;
		m_set_abs_origin( entity, position );
		m_set_abs_velocity( entity, velocity );
		return true;
	}

	bool EngineBridge::set_server_global( const char* name, std::int32_t counter ) {
		if( m_hooks_removed || !m_server_active || m_game_state->m_coop_role == coop_role_t::guest || !m_global_index ||
		    !m_global_counter )
			return false;
		const std::int32_t index = m_global_index( name );
		if( index < 0 )
			return false;
		m_global_counter( index, counter );
		return true;
	}

	bool EngineBridge::server_entity( std::int32_t index, server_entity_t& entity ) const noexcept {
		const sdk::server_globals_t* globals = m_server_globals;
		if( m_hooks_removed || !m_server_active || !globals || m_game_state->m_coop_role == coop_role_t::guest )
			return false;
		sdk::CBaseEntity* found = sdk::edict_entity( *globals, index );
		if( !found )
			return false;

		entity            = { };
		entity.m_class    = found->m_iClassname( );
		entity.m_name     = found->m_iName( );
		entity.m_position = found->m_vecAbsOrigin( );
		entity.m_angles   = found->m_angAbsRotation( );
		entity.m_velocity = found->m_vecAbsVelocity( );
		if( !entity.m_class )
			return false;
		portal_fields( found, entity );
		return true;
	}

	bool EngineBridge::server_entity_field( std::int32_t index, const char* field,
	                                        std::int64_t& value ) const noexcept {
		const sdk::server_globals_t* globals = m_server_globals;
		if( m_hooks_removed || !m_server_active || !globals || m_game_state->m_coop_role == coop_role_t::guest ||
		    !field || !m_signatures || m_signatures->base_entity_get_data_desc_map_slot == 0 )
			return false;
		sdk::CBaseEntity* entity = sdk::edict_entity( *globals, index );
		if( !entity )
			return false;

		sdk::field_type_t type{ };
		std::ptrdiff_t    offset{ };
		if( !m_entity_fields.find( entity->GetDataDescMap( ), field, type, offset ) ||
		    !entity_field_value( entity, type, offset, value ) )
			return false;
		// a handle outlives its entity, and the entity's index may be another's by now.
		if( type == sdk::field_type_t::ehandle_type && value >= 0 &&
		    m_signatures->handle_entity_get_ref_ehandle_slot != 0 ) {
			sdk::CBaseEntity* const named = sdk::edict_entity( *globals, static_cast< std::int32_t >( value ) );
			if( !named || reinterpret_cast< sdk::IHandleEntity* >( named )->GetRefEHandle( ) !=
			                  *reinterpret_cast< const std::uint32_t* >(
			                      reinterpret_cast< const std::uint8_t* >( entity ) + offset ) )
				value = -1;
		}
		return true;
	}

	bool EngineBridge::paint_at( const vector_t& place, std::int32_t& power ) const noexcept {
		if( m_hooks_removed || !m_server_active || m_game_state->m_coop_role == coop_role_t::guest ||
		    !m_engine_server || !m_model_info || !m_signatures ||
		    m_signatures->engine_server_sphere_trace_paint_surface_slot == 0 )
			return false;
		// the world's model is the first the map precaches.
		const void* world = m_model_info->GetModel( 1 );
		if( !world )
			return false;
		// balls down from the feet, each a hull wide where it meets a floor:
		// the first floor met is the one under place.
		constexpr float    radius{ 24.0f };
		constexpr float    step{ 16.0f };
		constexpr vector_t up{ 0.0f, 0.0f, 1.0f };
		for( float below = 0.0f; below <= 72.0f; below += step ) {
			m_paint_colors.m_Size = 0;  // the engine empties it only where it has a paint map
			m_engine_server->SphereTracePaintSurface( world, { place.m_x, place.m_y, place.m_z - below }, up, radius,
			                                          m_paint_colors );
			if( m_paint_colors.m_Size <= 0 )
				continue;
			// the most texels of a gel, as the player's movement picks it.
			std::int32_t counts[ 4 ]{ };
			for( int at = 0; at < m_paint_colors.m_Size; ++at ) {
				if( m_paint_colors.m_pMemory[ at ] < 4 )
					++counts[ m_paint_colors.m_pMemory[ at ] ];
			}
			power = 4;
			for( std::int32_t gel = 0, most = 0; gel < 4; ++gel ) {
				if( counts[ gel ] > most ) {
					most  = counts[ gel ];
					power = gel;
				}
			}
			return true;
		}
		power = 4;
		return true;
	}

	bool EngineBridge::sweep( const vector_t& from, const vector_t& to, const vector_t& mins, const vector_t& maxs,
	                          const std::int32_t* only, std::size_t count, std::int32_t skip,
	                          sweep_t& out ) const noexcept {
		sdk::IEngineTrace* trace = m_interfaces.engine_trace( );
		if( m_hooks_removed || !m_server_active || m_game_state->m_coop_role == coop_role_t::guest || !trace ||
		    !m_signatures || m_signatures->engine_trace_trace_ray_slot == 0 ||
		    m_signatures->handle_entity_get_ref_ehandle_slot == 0 )
			return false;

		SweepFilter  filter{ only, count, skip };
		sdk::trace_t met{ };
		trace->TraceRay( sweep_ray( from, to, mins, maxs ), sdk::mask_player_solid, &filter, met );
		out = { met.DidHit( ), met.startsolid, met.fraction,
		        met.m_pEnt ? handle_index( met.m_pEnt->GetRefEHandle( ) ) : -1 };
		return true;
	}

	bool EngineBridge::players_collide( ) const noexcept {
		return !m_player_avoidance || m_player_avoidance->value_integer( ) == 0;
	}

	// a portal's pair and number, a portal gun's pair and a player's weapon
	// (docs/re/portal_placement.md): the fields are found by name in
	// the class's data map, once, on both OSes.
	void EngineBridge::portal_fields( sdk::CBaseEntity* entity, server_entity_t& found ) const noexcept {
		const game::engine_signatures_t* names = m_signatures;
		if( !names || names->base_entity_get_data_desc_map_slot == 0 )
			return;
		const sdk::server_globals_t* globals = m_server_globals;
		for( std::int32_t number = 0; number < 2; ++number ) {
			if( player_entity( number ) == entity ) {
				const std::uint32_t weapon = static_cast< sdk::CBasePlayer* >( entity )->m_hActiveWeapon( );
				if( globals && sdk::edict_entity( *globals, handle_index( weapon ) ) )
					found.m_weapon = handle_index( weapon );
				return;
			}
		}
		if( std::strcmp( found.m_class, "prop_portal" ) == 0 ) {
			portal_fields_t& fields = m_portal_fields;
			if( !fields.m_looked ) {
				fields.m_looked           = true;
				const sdk::datamap_t* map = entity->GetDataDescMap( );
				fields.m_linkage          = field_offset( map, "m_iLinkageGroupID", sdk::field_type_t::character_type );
				fields.m_second           = field_offset( map, "m_bIsPortal2", sdk::field_type_t::boolean_type );
				fields.m_placed           = field_offset( map, "m_bActivated", sdk::field_type_t::boolean_type );
			}
			if( fields.m_linkage.known( ) && fields.m_second.known( ) && fields.m_placed.known( ) ) {
				found.m_linkage = fields.m_linkage.of( entity );
				found.m_second  = fields.m_second.of( entity ) != 0;
				found.m_placed  = fields.m_placed.of( entity ) != 0;
			}
		} else if( std::strcmp( found.m_class, "weapon_portalgun" ) == 0 ) {
			gun_fields_t& fields = m_gun_fields;
			if( !fields.m_looked ) {
				fields.m_looked  = true;
				fields.m_linkage = field_offset( entity->GetDataDescMap( ), "m_iPortalLinkageGroupID",
				                                 sdk::field_type_t::character_type );
			}
			if( fields.m_linkage.known( ) )
				found.m_linkage = fields.m_linkage.of( entity );
		}
	}

	bool EngineBridge::move_entity( std::int32_t index, const vector_t* position, const vector_t* angles,
	                                const vector_t* velocity ) {
		const sdk::server_globals_t* globals = m_server_globals;
		if( m_hooks_removed || !m_server_active || !globals || m_game_state->m_coop_role == coop_role_t::guest ||
		    !m_signatures->base_entity_teleport_slot )
			return false;
		sdk::CBaseEntity* entity = sdk::edict_entity( *globals, index );
		if( !entity )
			return false;

		entity->Teleport( position, angles, velocity, true );
		return true;
	}

	screen_frame_t* EngineBridge::SceneFrame( void* context, const screen_view_t& area ) {
		// one projection a frame, for its first 3D view; in split screen one
		// per player's view, each into its own part of the screen.
		auto*      bridge       = static_cast< EngineBridge* >( context );
		const bool split_screen = bridge->m_game_state->m_splitscreen;
		// in split screen each slot's view centre, for what is drawn per
		// view outside the overlay (the crosshair's pictures, #1412).
		if( split_screen && bridge->m_engine_client && !bridge->m_hooks_removed ) {
			int screen_width = 0, screen_height = 0;
			bridge->m_engine_client->GetScreenSize( screen_width, screen_height );
			view_centre_t& centre =
			    bridge->m_view_centres[ view_slot( true, bridge->m_engine_client->GetActiveSplitScreenPlayerSlot( ) ) ];
			if( view_centre( area, static_cast< float >( screen_width ), static_cast< float >( screen_height ),
			                 centre.m_x, centre.m_y ) )
				centre.m_frame = bridge->m_frame;
		}
		if( !bridge->m_world_draw.busy( ) || !bridge->m_screen_lines )
			return nullptr;
		if( bridge->m_scene_frame != bridge->m_frame ) {
			bridge->m_scene_frame = bridge->m_frame;
			bridge->m_scene_view  = 0;
		} else if( !split_screen || bridge->m_scene_view >= 2 ) {
			return nullptr;
		}

		view_matrix_t matrix{ };
		float         width = 0, height = 0;
		if( !bridge->view( matrix, width, height ) )
			return nullptr;
		// in split screen a view not on the screen (the other robot's while
		// one is held full screen, docs/re/splitscreen.md) draws nothing; one
		// covering it is drawn as the only view.
		std::int32_t centre_x{ }, centre_y{ };
		if( split_screen && !view_centre( area, width, height, centre_x, centre_y ) )
			return nullptr;
		const bool      split = split_screen && ( area.m_width < width || area.m_height < height );
		screen_frame_t* frame = bridge->m_screen_lines->begin( );
		if( !frame )
			return nullptr;

		// the slot whose view this is, so the screen rects kept to a slot
		// (each robot's portal indicator) show in their own view.
		const std::uint8_t slot = view_slot( split_screen, bridge->m_engine_client->GetActiveSplitScreenPlayerSlot( ) );
		bridge->m_world_draw.set_slot( slot );
		if( split_screen && bridge->m_scene_view < 2 && bridge->m_logged_slots[ bridge->m_scene_view ] != slot ) {
			// one line when a view's slot changes; the game tests read it.
			bridge->m_logged_slots[ bridge->m_scene_view ] = slot;
			console_detail( "[p2sr] world overlay: view %d draws split-screen slot %d at %.0f,%.0f %.0fx%.0f\n",
			                static_cast< int >( bridge->m_scene_view ), static_cast< int >( slot ),
			                static_cast< double >( area.m_x ), static_cast< double >( area.m_y ),
			                static_cast< double >( area.m_width ), static_cast< double >( area.m_height ) );
		}
		if( split )
			bridge->m_world_draw.frame_view( *frame, matrix, area, bridge->m_scene_view, width, height );
		else
			bridge->m_world_draw.frame( *frame, matrix, width, height );
		++bridge->m_scene_view;
		return frame;
	}

	bool EngineBridge::view( view_matrix_t& matrix, float& width, float& height ) const noexcept {
		if( !m_engine_client || m_hooks_removed )
			return false;
		const float* rows = m_engine_client->WorldToScreenMatrix( );
		if( !rows )
			return false;
		std::memcpy( matrix.m, rows, sizeof( matrix.m ) );
		int screen_width = 0, screen_height = 0;
		m_engine_client->GetScreenSize( screen_width, screen_height );
		width  = static_cast< float >( screen_width );
		height = static_cast< float >( screen_height );
		return width > 0.0f && height > 0.0f;
	}

	bool EngineBridge::run_command( const char* command ) {
		if( !m_engine_client || m_hooks_removed || !command || !command[ 0 ] )
			return false;

		m_engine_client->ClientCmd_Unrestricted( command );
		return true;
	}

	bool EngineBridge::play_ui_sound( const char* file, float volume ) {
		sdk::IEngineSound* sound = m_interfaces.engine_sound( );
		if( !sound || m_hooks_removed || !file || !file[ 0 ] )
			return false;

		// marked a UI sound, as the stock menus' sounds are, so the mixer
		// plays it while the game is paused instead of holding it until
		// the game resumes. the mark stays on the engine's entry
		// for the file.
		if( m_find_sound ) {
			if( auto* sfx = static_cast< std::uint8_t* >( m_find_sound( file ) ) )
				sfx[ m_signatures->sfx_flags ] |= m_signatures->sfx_ui_sound;
		}
		sound->EmitAmbientSound( file, volume );
		return true;
	}

	void EngineBridge::install_ui_sound( ) {
		sdk::IEngineSound* sound = m_interfaces.engine_sound( );
		if( !sound || !m_signatures )
			return;

		// the signature must match the EmitAmbientSound the interface's
		// vtable points to, and its call must land in the engine.
		const Address ambient = sound->EmitAmbientSoundAddress( );
		const Address find    = m_modules.m_engine.matches( ambient, m_signatures->emit_ambient_sound )
		                            ? ambient.add( m_signatures->xref_emit_ambient_sound_find ).call_target( )
		                            : Address{ };
		if( m_modules.m_engine.contains( find ) )
			m_find_sound = find.as< find_sound_fn_t >( );
		else
			add_problem( "engine bridge: the engine's UI sound mark wasn't found; a menu sound in the pause menu plays "
			             "when the game resumes" );
	}

	// a demo runs its recording's "+moveleft" and "-moveleft" again as it
	// plays, so one left between the two holds the button: "-name"
	// for every key button lets go of them all (held_buttons.h).
	void EngineBridge::release_held_buttons( ) {
		console_detail( "[p2sr] demo playback stopped: let go of %u buttons\n",
		                static_cast< unsigned >( release_buttons( ) ) );
	}

	std::size_t EngineBridge::release_buttons( ) {
		return release_buttons( false );
	}

	std::size_t EngineBridge::release_buttons( bool unkept_only ) {
		std::size_t released{ };
		char        line[ 32 ];
		for( std::size_t index = 0; index < held_button_count; ++index ) {
			if( unkept_only && m_held_input.kept( index ) )
				continue;
			std::snprintf( line, sizeof( line ), "-%s", held_buttons[ index ] );
			released += run_command( line ) ? 1 : 0;
		}
		return released;
	}

	bool EngineBridge::add_command( const char* name, const char* help,
	                                ConsoleCommandRegistry::callback_fn_t callback ) {
		return !m_hooks_removed && m_commands.add( name, help, callback );
	}

	const con_var_t* EngineBridge::find_variable( const char* name ) const {
		return m_hooks_removed ? nullptr : m_commands.find_variable( name );
	}

	void EngineBridge::set_variable_listener( variable_fn_t listener, void* context ) {
		sdk::ICvar* cvar    = m_hooks_removed ? nullptr : m_interfaces.cvar( );
		m_variable_listener = listener;
		m_variable_context  = context;
		if( listener && cvar && !m_variable_callback ) {
			m_variable_thread = os::current_thread_id( );
			cvar->InstallGlobalChangeCallback( &VariableChanged );
			m_variable_callback = true;
		} else if( !listener && m_variable_callback ) {
			if( cvar )
				cvar->RemoveGlobalChangeCallback( &VariableChanged );
			m_variable_callback = false;
		}
	}

	// every ConVar set anywhere reaches this, changed or not; the listener
	// compares a pointer or two.
	void P2SR_CDECL EngineBridge::VariableChanged( void* variable, const char*, float ) {
		EngineBridge* bridge = m_instance;
		if( !bridge || bridge->m_hooks_removed || !bridge->m_variable_listener || !variable ||
		    os::current_thread_id( ) != bridge->m_variable_thread )
			return;

		bridge->m_variable_listener( bridge->m_variable_context, con_var_t::of( variable ) );
	}

	bool EngineBridge::clear_cheats_flagged( ) {
		if( !m_engine_client || m_hooks_removed || !m_cheats_flagged )
			return false;

		// at once, not queued: the match title's frame would mark the session
		// again before a queued command ran.
		if( m_cheats_flagged->value_integer( ) != 0 )
			m_engine_client->ExecuteClientCmd( "sv_cheats_flagged 0" );
		return m_cheats_flagged->value_integer( ) == 0;
	}

	const char* EngineBridge::console_variable( const char* name ) const {
		sdk::ICvar* cvar = m_hooks_removed ? nullptr : m_interfaces.cvar( );
		if( !cvar || !name || !name[ 0 ] )
			return nullptr;

		// FindVar answers null for a command, whose fields aren't a value.
		const auto* variable = static_cast< const con_var_t* >( cvar->FindVar( name ) );
		return variable ? variable->value_text( ) : nullptr;
	}

	bool EngineBridge::server_plugin( std::uintptr_t base ) noexcept {
		if( !base || base == os::module_containing( reinterpret_cast< const void* >( &bridge_state_text ) ) )
			return false;

		// a server plugin answers CreateInterface with one of these (Source
		// SDK 2013, engine/iserverplugin.h); no game module does.
		const sdk::InterfaceFactory factory{
		    reinterpret_cast< sdk::create_interface_fn_t >( os::module_export( base, "CreateInterface" ) ) };
		for( const char* name :
		     { "ISERVERPLUGINCALLBACKS003", "ISERVERPLUGINCALLBACKS002", "ISERVERPLUGINCALLBACKS001" } ) {
			if( factory.get( name ) )
				return true;
		}

		return false;
	}

	bool EngineBridge::server_plugins_loaded( ) const {
		bool found{ };
		os::for_each_module(
		    []( const os::module_info_t& module, void* context ) {
			    auto& found = *static_cast< bool* >( context );
			    found       = server_plugin( module.m_base );
			    return !found;
		    },
		    &found );

		return found;
	}

	void EngineBridge::install_server( ) {
		const Module&               server = m_modules.m_server;
		const sdk::InterfaceFactory factory{ server };
		auto*                       game_dll    = factory ? factory.get< sdk::IServerGameDLL >( ) : nullptr;
		auto*                       player_info = factory ? factory.get< sdk::IPlayerInfoManager >( ) : nullptr;
		m_server_globals                        = player_info ? player_info->GetGlobalVars( ) : nullptr;
		if( !game_dll || !m_server_globals ) {
			add_problem(
			    "engine bridge: the server module or its interfaces weren't found; every server event is off" );
			return;
		}

		// once per server tick: players, spawns and the challenge mode timer.
		m_original_game_frame.store( reinterpret_cast< game_frame_fn_t >( *game_dll->GameFrameSlot( ) ),
		                             std::memory_order_release );
		if( !m_game_frame.install( game_dll->GameFrameSlot( ), reinterpret_cast< void* >( &GameFrame ) ) ) {
			add_problem( "engine bridge: the server's GameFrame couldn't be hooked; every server event is off" );
			return;
		}
		m_hooked[ static_cast< std::size_t >( event_t::player_spawn ) ] = true;

		// the level's start, before its entities spawn: challenge mode for
		// a coop map's end flags.
		m_original_level_init.store( reinterpret_cast< level_init_fn_t >( *game_dll->LevelInitSlot( ) ),
		                             std::memory_order_release );
		if( !m_level_init.install( game_dll->LevelInitSlot( ), reinterpret_cast< void* >( &LevelInit ) ) )
			add_problem( "engine bridge: the server's LevelInit couldn't be hooked; a coop map started in challenge "
			             "mode has no end flags" );

		// entity inputs: AcceptInput is shared by every entity class. the
		// detours install on the game thread, the only one that runs these
		// functions, so their originals are set before any call reaches them.
		const Address accept_input = server.find( m_signatures->accept_input );
		const bool    by_pointer   = m_signatures->accept_input_variant_by_pointer;
		void*         hook         = by_pointer ? reinterpret_cast< void* >( &AcceptInputPointer )
		                                        : reinterpret_cast< void* >( &AcceptInput );
		if( accept_input &&
		    m_accept_input.install( accept_input.as< void* >( ), m_signatures->accept_input_prologue, hook ) ) {
			if( by_pointer )
				m_original_accept_input_pointer.store(
				    reinterpret_cast< accept_input_pointer_fn_t >( m_accept_input.trampoline( ) ),
				    std::memory_order_release );
			else
				m_original_accept_input.store( reinterpret_cast< accept_input_fn_t >( m_accept_input.trampoline( ) ),
				                               std::memory_order_release );
			m_hooked[ static_cast< std::size_t >( event_t::entity_input ) ] = true;
		} else {
			add_problem(
			    "engine bridge: the server's AcceptInput wasn't found or couldn't be hooked; entity_input is off" );
		}

		const Address placement = server.find( m_signatures->portal_placement );
		if( placement && m_portal_placement.install( placement.as< void* >( ), m_signatures->portal_placement_prologue,
		                                             reinterpret_cast< void* >( &PortalPlacement ) ) ) {
			m_original_portal_placement.store(
			    reinterpret_cast< portal_placement_fn_t >( m_portal_placement.trampoline( ) ),
			    std::memory_order_release );
			m_hooked[ static_cast< std::size_t >( event_t::portal_placed ) ] = true;
		} else {
			add_problem(
			    "engine bridge: the portal placement wasn't found or couldn't be hooked; portal_placed is off" );
		}

		const Address coop_start = m_signatures->coop_start ? server.find( m_signatures->coop_start ) : Address{ };
		if( coop_start && m_coop_start.install( coop_start.as< void* >( ), m_signatures->coop_start_prologue,
		                                        reinterpret_cast< void* >( &CoopStart ) ) )
			m_original_coop_start.store( reinterpret_cast< coop_start_fn_t >( m_coop_start.trampoline( ) ),
			                             std::memory_order_release );
		else
			add_problem( "engine bridge: the game's start of a coop run wasn't found; a map's own timers are behind "
			             "the recorded partner's run" );

		// every user command a player sends: without it the input HUD sees
		// only the last command of each tick.
		const Address usercmds =
		    m_signatures->player_process_usercmds ? server.find( m_signatures->player_process_usercmds ) : Address{ };
		if( usercmds &&
		    m_process_usercmds.install( usercmds.as< void* >( ), m_signatures->player_process_usercmds_prologue,
		                                reinterpret_cast< void* >( &ProcessUsercmds ) ) )
			m_original_process_usercmds.store(
			    reinterpret_cast< process_usercmds_fn_t >( m_process_usercmds.trampoline( ) ),
			    std::memory_order_release );
		else
			add_problem( "engine bridge: the server's user command processing wasn't found; the input HUD sees one "
			             "command per tick" );

		// the end flags: one class overrides the touch handler, so it has
		// exactly one vtable slot.
		const Address end_touch = server.find( m_signatures->cm_end_touch );
		void**        end_slot  = end_touch ? server.unique_slot( end_touch ) : nullptr;
		if( end_slot ) {
			m_original_end_touch.store( reinterpret_cast< end_touch_fn_t >( *end_slot ), std::memory_order_release );
			m_sad_horn = end_touch.operand< std::int32_t >( m_signatures->xref_cm_end_touch_sad_horn );
		}
		if( end_slot && m_end_touch.install( end_slot, reinterpret_cast< void* >( &EndNodeTouch ) ) ) {
			m_hooked[ static_cast< std::size_t >( event_t::cm_flags ) ] = true;
		} else {
			add_problem( "engine bridge: the challenge mode end flags weren't found; cm_flags and cm_timer_stop's "
			             "finish are off" );
		}

		// the challenge mode timer reads the statistic UpdateSecondsTaken writes.
		const Address seconds = server.find( m_signatures->update_seconds_taken );
		m_seconds_taken = seconds ? seconds.operand< std::int32_t >( m_signatures->xref_update_seconds_taken_seconds )
		                          : 0;
		if( m_seconds_taken.known( ) && m_bonus_challenge && m_end_touch.installed( ) ) {
			m_hooked[ static_cast< std::size_t >( event_t::cm_timer_start ) ] = true;
			m_hooked[ static_cast< std::size_t >( event_t::cm_timer_stop ) ]  = true;
		} else {
			add_problem( "engine bridge: the challenge mode timer's statistic or sv_bonus_challenge wasn't found; "
			             "cm_timer_start and cm_timer_stop are off" );
		}

		// placing a player every tick.
		const Address set_origin   = m_signatures->base_entity_set_abs_origin
		                                 ? server.find( m_signatures->base_entity_set_abs_origin )
		                                 : Address{ };
		const Address set_velocity = m_signatures->base_entity_set_abs_velocity
		                                 ? server.find( m_signatures->base_entity_set_abs_velocity )
		                                 : Address{ };
		if( set_origin && set_velocity ) {
			m_set_abs_origin   = set_origin.as< set_vector_fn_t >( );
			m_set_abs_velocity = set_velocity.as< set_vector_fn_t >( );
		} else {
			add_problem( "engine bridge: the server's SetAbsOrigin or SetAbsVelocity wasn't found; the recorded "
			             "partner is placed by teleports" );
		}

		// the coop progress reset's dialogue flags.
		const Address global_index =
		    m_signatures->global_entity_get_index ? server.find( m_signatures->global_entity_get_index ) : Address{ };
		const Address global_counter = m_signatures->global_entity_set_counter
		                                   ? server.find( m_signatures->global_entity_set_counter )
		                                   : Address{ };
		if( global_index && global_counter ) {
			m_global_index   = global_index.as< global_index_fn_t >( );
			m_global_counter = global_counter.as< global_counter_fn_t >( );
		} else {
			add_problem( "engine bridge: the server's global states weren't found; the coop progress reset keeps the "
			             "dialogue flags" );
		}

		// the trigger view's map triggers and the crouch fly read entity
		// fields; none are scanned.
		if( m_signatures->base_entity_get_data_desc_map_slot == 0 )
			add_problem( "engine bridge: the server's entity fields aren't known on this build; the trigger view draws "
			             "split zones but not the map's triggers, and crouch_fly is off" );
		else
			m_hooked[ static_cast< std::size_t >( event_t::crouch_fly ) ] = true;
		if( m_signatures->engine_server_sphere_trace_paint_surface_slot == 0 )
			add_problem( "engine bridge: the gel on a surface can't be read on this OS; the recorded partner doesn't "
			             "wait for gel the runner brings" );
		if( !m_interfaces.engine_trace( ) || m_signatures->engine_trace_trace_ray_slot == 0 )
			add_problem( "engine bridge: the engine's trace isn't known on this OS; what is in the recorded partner's "
			             "way can't be checked" );
	}

	void EngineBridge::remove_hooks( ) {
		m_hooks_removed = true;

		// the server first: its hooks reach into the client's state.
		m_end_touch.remove( );
		m_dispatch_user_message.remove( );
		m_crosshair_should_draw.remove( );
		for( auto& drawn : m_crosshair_drawn )
			drawn.store( -1, std::memory_order_relaxed );
		m_process_usercmds.remove( );
		m_command_sources[ 0 ] = m_command_sources[ 1 ] = { };
		m_debug_drive                                   = { };
		m_coop_start.remove( );
		hurry( false );
		m_portal_placement.remove( );
		m_accept_input.remove( );
		m_game_frame.remove( );
		m_level_init.remove( );
		m_demo_recorder_data.remove( );
		m_set_signon_state.remove( );
		m_online_guest.remove( );
		m_stop_recording.remove( );
		m_start_recording.remove( );
		m_demo_player.remove( );
		m_key_releases.remove( );
		m_player_model.remove( );
		if( m_file_system && m_demo_folder[ 0 ] )
			m_file_system->RemoveSearchPath( m_demo_folder, demo_path_id );
		m_demo_folder[ 0 ] = '\0';
		m_save_redirect.remove( );
		m_scene_depth.remove( );
		remove_save_search_paths( );
		m_asset_mounts.remove( );
		m_file_system = nullptr;
		m_level_shutdown.remove( );
		m_level_init_post_entity.remove( );
		m_client_shutdown.remove( );
		m_frame_stage_notify.remove( );

		set_debug_events( 0 );
		remove_coop_level_timing( );
		if( m_variable_callback && m_interfaces.cvar( ) )
			m_interfaces.cvar( )->RemoveGlobalChangeCallback( &VariableChanged );
		m_variable_callback = false;
		m_variable_listener = nullptr;
		remove_client_buttons( );
		name_second_player( nullptr );
		m_second_name = nullptr;
		m_console_capture.remove( );
		m_commands.disconnect( );
		m_interfaces.disconnect( );
		m_engine_client   = nullptr;
		m_material_system = nullptr;
		m_server_globals  = nullptr;
		m_client_globals  = nullptr;
		m_demo_recorder   = nullptr;
		m_engine_server   = nullptr;
		m_entity_list     = nullptr;
		m_model_info      = nullptr;
		m_end_node        = nullptr;
		for( std::size_t index = 0; index < event_count; ++index ) {
			m_hooked[ index ]       = false;
			m_guest_source[ index ] = false;
			if( m_events && static_cast< event_t >( index ) != event_t::mode_changed )
				m_events->set_available( static_cast< event_t >( index ), false );
		}
	}

	// an event can fire when its hook is in, and, for the server-only ones,
	// when the server runs in this process (single player or coop host). a
	// coop guest fires some of those from what the client sees instead
	// (coop_bridge.cpp); the rest stay off there.
	void EngineBridge::update_availability( ) {
		if( !m_events )
			return;

		for( std::size_t index = 0; index < event_count; ++index ) {
			const auto event = static_cast< event_t >( index );
			if( event == event_t::mode_changed )
				continue;
			const bool guest = m_role == coop_role_t::guest && server_only( event );
			m_events->set_available( event, guest ? m_guest_source[ index ] : m_hooked[ index ] );
		}
	}

	std::int32_t EngineBridge::current_tick( ) const noexcept {
		if( m_server_active && m_server_globals )
			return m_server_globals->tickcount;
		if( m_client_globals && *m_client_globals )
			return ( *m_client_globals )->tickcount;
		return 0;
	}

	bool EngineBridge::challenge_mode( ) const noexcept {
		return m_bonus_challenge && m_bonus_challenge->value_integer( ) != 0;
	}

	// players are numbered 0 and 1 (events.h); on the server they are the
	// entities in edicts 1 and 2.
	sdk::CBasePlayer* EngineBridge::player_entity( std::int32_t number ) const noexcept {
		const sdk::server_globals_t* globals = m_server_globals;
		if( !globals || number < 0 || number > 1 || number + 1 > globals->maxClients )
			return nullptr;

		return static_cast< sdk::CBasePlayer* >( sdk::edict_entity( *globals, number + 1 ) );
	}

	bool EngineBridge::map_entities( map_entities_t& entities, const char*& reason ) const {
		entities.m_entities.clear( );
		entities.m_outputs.clear( );
		reason                                 = "";
		const game::engine_signatures_t* names = m_signatures;
		if( !names || names->base_entity_get_data_desc_map_slot == 0 ) {
			reason = "the server's entity fields aren't known on this build";
			return false;
		}

		const sdk::server_globals_t* globals = m_server_globals;
		if( !m_server_active || !globals || !globals->pEdicts || globals->maxEntities <= 0 ) {
			reason = m_role == coop_role_t::guest ? "a coop guest doesn't see the server's entities"
			                                      : "no map runs on the server";
			return false;
		}

		const void* outputs{ };
		// edict 0 is the world and the players follow it: neither is a trigger.
		for( std::int32_t index = 1 + globals->maxClients; index < globals->maxEntities; ++index ) {
			sdk::CBaseEntity* entity = sdk::edict_entity( *globals, index );
			if( !entity )
				continue;

			const sdk::datamap_t* map = entity->GetDataDescMap( );
			if( !outputs )
				outputs = output_operations( map );
			read_map_entity( entity, map, outputs, entities );
		}

		return true;
	}

	bool EngineBridge::set_player_damage( std::int32_t player, std::uint8_t mode ) {
		if( m_hooks_removed || !m_server_active || m_game_state->m_coop_role == coop_role_t::guest || !m_signatures ||
		    m_signatures->base_entity_get_data_desc_map_slot == 0 )
			return false;
		sdk::CBasePlayer* entity = player_entity( player );
		if( !entity )
			return false;
		const sdk::entity_field_t< std::uint8_t > damage{
		    field_offset( entity->GetDataDescMap( ), "m_takedamage", sdk::field_type_t::character_type ) };
		if( !damage.known( ) )
			return false;
		damage.of( entity ) = mode;
		return true;
	}

	bool EngineBridge::give_chapter_setup( bool betsrighter, bool fly, const char*& why ) {
		const game::engine_signatures_t* names = m_signatures;
		if( !names || names->base_entity_get_data_desc_map_slot == 0 ) {
			why = "the server's entity fields aren't known on this build";
			return false;
		}
		sdk::CBasePlayer* player = m_server_active ? player_entity( 0 ) : nullptr;
		if( !player ) {
			why = "no player on this game's server";
			return false;
		}

		const sdk::entity_field_t< float > gravity{
		    field_offset( player->GetDataDescMap( ), "m_flGravity", sdk::field_type_t::float_type ) };
		if( ( fly && !gravity.known( ) ) || ( betsrighter && !set_player_damage( 0, 0 ) ) ) {
			why = "the player's m_takedamage or m_flGravity wasn't found";
			return false;
		}

		if( fly )
			gravity.of( player ) = std::numeric_limits< float >::min( );
		return true;
	}

	std::int32_t EngineBridge::player_number( const void* entity ) const noexcept {
		if( !entity )
			return -1;

		for( std::int32_t number = 0; number < 2; ++number ) {
			if( player_entity( number ) == entity )
				return number;
		}

		return -1;
	}

	float EngineBridge::seconds_taken( ) const noexcept {
		const void* player = m_seconds_taken.known( ) ? player_entity( 0 ) : nullptr;
		return player ? m_seconds_taken.of( player ) : 0.0f;
	}

	void EngineBridge::on_frame( ) {
		const auto  now        = std::chrono::steady_clock::now( );
		const float frame_time = m_frame ? std::chrono::duration< float >( now - m_last_frame ).count( ) : 0.0f;
		m_last_frame           = now;

		if( m_engine_client ) {
			const bool connected = m_engine_client->IsConnected( );
			const bool in_game   = connected && m_engine_client->IsInGame( );
			const bool loading   = m_engine_client->IsDrawingLoadingImage( );
			savestate_frame( in_game && !loading );
			refresh_state( connected, in_game, loading );
			coop_frame( in_game && !loading );

			// a chamber asked for while a map ran, once the game is at its menu.
			if( m_challenge_start.pending( ) ) {
				const challenge_step_t step = m_challenge_start.frame( !connected && !loading );
				if( step == challenge_step_t::start &&
				    !( can_start_challenge_mode( ) && start_challenge_session( m_challenge_start.map( ) ) ) )
					console_print( "[p2sr] challenge mode: %s couldn't start at the menu\n", m_challenge_start.map( ) );
				else if( step == challenge_step_t::expired )
					console_print( "[p2sr] challenge mode: the game didn't reach its menu; %s doesn't start\n",
					               m_challenge_start.map( ) );
			}

			// the frame trace: one relaxed load while it isn't recording.
			if( m_metrics && m_metrics->collecting( ) ) {
				m_metrics->set_simulating( m_game_state->m_map[ 0 ] && !m_game_state->m_loading &&
				                           !m_game_state->m_paused );
				m_metrics->set_coop( m_game_state->m_coop_role != coop_role_t::none );
			}
			if( m_metrics )
				m_metrics->record_frame( );

			bool restart{ };
			if( m_hooked[ static_cast< std::size_t >( event_t::level_start ) ] &&
			    m_level.frame( connected, in_game, loading, restart ) ) {
				const std::int32_t tick = current_tick( );
				if( restart )
					m_events->dispatch( restart_event_t{ m_level.map( ), tick } );
				m_events->dispatch( level_start_event_t{ m_level.map( ), tick } );
			}
		}

		m_events->dispatch( frame_event_t{ m_frame++, frame_time, m_game_state } );
		m_savestates.frame_end( );

		// world drawing: one branch with nothing drawn. while the 3D views
		// reach the scene depth's call, the shapes are projected there, with
		// each view's own matrix (SceneFrame); while they don't (a load, the
		// menu, no call found), here, and drawn whole over the picture.
		if( m_debug_draw && m_game_state->m_map[ 0 ] )
			debug_draw_frame( );
		if( m_world_draw.busy( ) && m_screen_lines ) {
			const std::uint32_t views = m_scene_depth.views( );
			m_scene_quiet             = views != m_scene_views ? 0 : ( m_scene_quiet < 2 ? m_scene_quiet + 1 : 2 );
			m_scene_views             = views;
			view_matrix_t   matrix{ };
			float           width = 0, height = 0;
			screen_frame_t* frame = !m_scene_depth.installed( ) || m_scene_quiet >= 2 ? m_screen_lines->begin( )
			                                                                          : nullptr;
			if( frame && view( matrix, width, height ) ) {
				// outside the views, split screen's is the controlled robot's.
				m_world_draw.set_slot( view_slot( m_game_state->m_splitscreen, controlled_slot( ) ) );
				m_world_draw.frame( *frame, matrix, width, height );
				m_screen_lines->publish( frame );
			} else if( frame ) {
				m_screen_lines->release( frame );
			}
		}
	}

	// whether the waiting savestate may run in this frame with what is on its
	// way to an online guest (docs/re/savestates_online.md).
	void EngineBridge::wait_for_guest( bool online, sdk::INetChannelInfo* guest, SavestateService::frame_t& frame ) {
		constexpr std::chrono::seconds wait_limit{ 2 };

		if( online && m_role != coop_role_t::host )
			frame.m_refusal = "only the host's game can do that";
		else if( guest && m_coop.partner( ) != coop_partner_t::p2sr )
			frame.m_refusal = "your partner doesn't play with P2SR";
		else
			frame.m_refusal = m_online_guest.refuses( online, guest, m_savestates.op( ) == savestate_op_t::load,
			                                          m_savestates.slot( ) );
		if( frame.m_refusal || !guest || m_online_guest.ready( guest ) )
			return;

		const auto now = std::chrono::steady_clock::now( );
		if( m_guest_wait == std::chrono::steady_clock::time_point{ } )
			m_guest_wait = now;
		if( now - m_guest_wait < wait_limit )
			frame.m_hold = true;
		else
			frame.m_refusal = "your partner's connection is too busy; try again";
	}

	// a waiting savestate runs before anything of the frame reads the game,
	// so the whole frame sees the loaded state.
	void EngineBridge::savestate_frame( bool in_map ) {
		if( !m_savestates.pending( ) )
			return;

		// the ghost's model is made again by the ghost: one the game's memory
		// brings back would stand there with nobody to move it.
		m_player_model.hide( );
		hurry( false );  // a savestate never has the wait's speed

		SavestateService::frame_t frame{ in_map, m_level.map( ), false, nullptr, nullptr };
		savestates::kept_span_t   kept{ };
		sdk::INetChannelInfo*     guest{ };
		const bool                online = in_map && m_role != coop_role_t::none && !m_game_state->m_splitscreen;
		if( in_map ) {
			if( online )
				guest = m_role == coop_role_t::host && m_engine_server
				            ? m_engine_server->GetPlayerNetInfo( guest_client )
				            : nullptr;
			wait_for_guest( online, guest, frame );
			if( guest && !frame.m_refusal ) {
				kept         = m_online_guest.kept( guest );
				frame.m_kept = &kept;
			}
		}

		ServerStringTables tables;
		if( guest && m_savestates.op( ) == savestate_op_t::load && m_savestates.runs( frame ) )
			tables = m_online_guest.string_tables( );

		savestate_done_t done{ };
		if( !m_savestates.frame_start( frame, done ) )
			return;
		m_guest_wait = { };

		if( done.m_ok && done.m_op == savestate_op_t::save )
			m_online_guest.saved( online, guest, done.m_slot );
		else if( done.m_ok && guest )
			m_online_guest.loaded( guest, tables );

		if( done.m_ok && done.m_op == savestate_op_t::save ) {
			m_savestate_trackers[ done.m_slot ] = savestate_trackers_t{ m_level, m_cm_timer, m_run_start };
		} else if( done.m_ok ) {
			m_level    = m_savestate_trackers[ done.m_slot ].m_level;
			m_cm_timer = m_savestate_trackers[ done.m_slot ].m_cm_timer;
			m_run_start.restore( m_savestate_trackers[ done.m_slot ].m_run_start );
			// the load kept the held keys as they are; a button it
			// couldn't keep is as it was at the save, so it goes up.
			release_buttons( savestates::keeps_held_input( ) );
			// the players as the last tick left them aren't there any more: a
			// zone they stood in would fire again.
			if( m_server_globals )
				sample_players( m_server_globals->tickcount );
		}
		m_savestates.finish( done );
	}

	void EngineBridge::refresh_state( bool connected, bool in_game, bool loading ) {
		game_state_t& state = *m_game_state;
		if( !connected ) {
			m_server_active = false;
			m_server_seen   = false;
		}

		// a host's server stops between levels, its connection doesn't: the
		// role holds until the client disconnects.
		const std::int32_t max_clients = connected ? m_engine_client->GetMaxClients( ) : 1;
		const coop_role_t  role        = max_clients > 1 ? ( m_server_seen ? coop_role_t::host : coop_role_t::guest )
		                                                 : coop_role_t::none;
		if( role != m_role ) {
			m_role = role;
			update_availability( );
		}

		std::memcpy( state.m_map, m_level.map( ), sizeof( state.m_map ) );
		state.m_loading        = loading || ( connected && !in_game );
		state.m_paused         = connected && m_engine_client->IsPaused( );
		state.m_challenge_mode = connected && challenge_mode( );
		state.m_demo_recording = m_engine_client->IsRecordingDemo( );
		state.m_demo_playback  = m_engine_client->IsPlayingDemo( );
		state.m_server_visible = m_server_active;
		state.m_coop_role      = role;
		state.m_splitscreen    = connected && m_engine_client->IsSplitScreenActive( );

		// however the demo stopped (stopdemo, its end, disconnect), no '+'
		// command it ran stays down.
		if( m_playing_demo && !state.m_demo_playback )
			release_held_buttons( );
		m_playing_demo = state.m_demo_playback;

		if( m_server_active && m_server_globals ) {
			state.m_tick              = m_server_globals->tickcount;
			state.m_interval_per_tick = m_server_globals->interval_per_tick;
		} else if( m_client_globals && *m_client_globals ) {
			state.m_tick              = ( *m_client_globals )->tickcount;
			state.m_interval_per_tick = ( *m_client_globals )->interval_per_tick;
		}

		// the players come from the server's last tick. a coop guest doesn't
		// see the server: its players come from the client's entities and
		// its button commands instead, as do its events (coop_bridge.cpp). p2sr_debug_client_player reads a splitscreen
		// slot that way.
		if( in_game && ( m_client_view_slot >= 0 || ( role == coop_role_t::guest && !m_server_active ) ) ) {
			client_players( m_client_view_slot, state.m_player, state.m_partner );
			m_buttons_seen[ 0 ] = m_buttons_seen[ 1 ] = 0;
		} else if( m_server_active ) {
			const std::int32_t local = state.m_splitscreen ? controlled_slot( ) : 0;
			state.m_player           = m_server_players[ local ];
			state.m_partner          = max_clients > 1 ? m_server_players[ 1 - local ] : player_state_t{ };

			// what every command since the last snapshot held, so a press in
			// one command (a scroll-wheel jump) is never lost between frames.
			state.m_player.m_buttons_seen = state.m_player.m_buttons | m_buttons_seen[ local ];
			if( max_clients > 1 )
				state.m_partner.m_buttons_seen = state.m_partner.m_buttons | m_buttons_seen[ 1 - local ];
			m_buttons_seen[ 0 ] = m_buttons_seen[ 1 ] = 0;
		} else {
			state.m_player  = player_state_t{ };
			state.m_partner = player_state_t{ };
		}
	}

	void EngineBridge::on_game_frame( ) {
		m_server_active = true;
		m_server_seen   = true;
		if( !m_level.loaded( ) )
			return;

		coop_game_frame( );

		const std::int32_t tick = m_server_globals->tickcount;
		if( void* rules = m_run_start.due( tick ) )
			m_original_coop_start.load( std::memory_order_acquire )( rules );
		hurry( m_run_start.hurries( tick ) );
		sample_players( tick );
		if( m_hooked[ static_cast< std::size_t >( event_t::cm_timer_start ) ] && !m_run_start.waits( ) )
			apply_cm_timer(
			    m_cm_timer.sample( challenge_mode( ), seconds_taken( ), tick, m_server_globals->interval_per_tick ) );
	}

	void EngineBridge::sample_players( std::int32_t tick ) {
		for( std::int32_t number = 0; number < 2; ++number ) {
			player_state_t&   player = m_server_players[ number ];
			sdk::CBasePlayer* entity = player_entity( number );
			if( !entity ) {
				player                   = player_state_t{ };
				m_alive[ number ]        = false;
				m_buttons_seen[ number ] = 0;
				m_crouch_fly[ number ]   = CrouchFlyTracker{ };
				continue;
			}

			const std::uint32_t flags   = entity->m_fFlags( );
			const auto&         command = entity->m_LastCmd( );
			player.m_position           = entity->m_vecAbsOrigin( );
			player.m_velocity           = entity->m_vecAbsVelocity( );
			player.m_angles             = { command.viewangles.x, command.viewangles.y, command.viewangles.z };
			player.m_buttons            = command.buttons;
			player.m_forward_move       = normalised_move( command.forwardmove, m_forward_speed );
			player.m_side_move          = normalised_move( command.sidemove, m_side_speed );
			player.m_grounded           = ( flags & sdk::entity_flag_on_ground ) != 0;
			player.m_ducked             = ( flags & sdk::entity_flag_ducking ) != 0;
			player.m_known              = true;

			// several ticks can run in one frame; each one's last command counts.
			m_buttons_seen[ number ] |= player.m_buttons;

			// a spawn is the step from not alive (or not there) to alive.
			const bool alive = entity->m_lifeState( ) == 0;
			if( alive && !m_alive[ number ] )
				m_events->dispatch( player_spawn_event_t{ number, tick } );
			m_alive[ number ] = alive;

			sample_crouch_fly( number, entity, tick );
		}
	}

	void EngineBridge::sample_crouch_fly( std::int32_t number, sdk::CBasePlayer* player, std::int32_t tick ) {
		bool& known = m_hooked[ static_cast< std::size_t >( event_t::crouch_fly ) ];
		if( !known )
			return;

		// every player is the same class: found once, with the first one.
		if( !m_tractor_beam.known( ) ) {
			m_tractor_beam = field_offset( player->GetDataDescMap( ), "m_PortalLocal.m_hTractorBeam",
			                               sdk::field_type_t::ehandle_type );
			if( !m_tractor_beam.known( ) ) {
				known = false;
				m_events->set_available( event_t::crouch_fly, false );
				add_problem( "engine bridge: the player's funnel fields weren't found; crouch_fly is off" );
				return;
			}
		}

		const tractor_beam_t& beam = m_tractor_beam.of( player );
		if( m_crouch_fly[ number ].sample( beam.m_count, beam.m_handle ) )
			m_events->dispatch( crouch_fly_event_t{ number, tick } );
	}

	void EngineBridge::apply_cm_timer( const cm_timer_change_t& change ) {
		if( change.m_stopped )
			m_events->dispatch( cm_timer_stop_event_t{ change.m_stop_tick, change.m_ticks, change.m_finished } );
		if( change.m_started )
			m_events->dispatch( cm_timer_start_event_t{ change.m_start_tick } );
	}

	void P2SR_THISCALL_HOOK EngineBridge::FrameStageNotify( void* self P2SR_EDX, int stage ) {
		EngineBridge* bridge = m_instance;
		if( bridge && !bridge->m_hooks_removed ) {
			if( !bridge->m_game_thread_ready )
				bridge->install_game_thread( );
			if( stage == frame_start && bridge->m_hooked[ static_cast< std::size_t >( event_t::frame ) ] )
				bridge->on_frame( );
			// the frame trace's render stages: one relaxed load while it isn't recording.
			else if( stage == frame_render_start && bridge->m_metrics )
				bridge->m_metrics->record_render_start( );
			else if( stage == frame_render_end && bridge->m_metrics )
				bridge->m_metrics->record_render_end( );
		}

		m_original_frame_stage_notify.load( std::memory_order_acquire )( self, stage );
	}

	// the game quits: client_shutdown lets the rest of the client (the
	// fixes) take its hooks out first, then every hook and command of the
	// bridge goes, while the modules they live in are still loaded.
	void P2SR_THISCALL_HOOK EngineBridge::ClientShutdown( void* self P2SR_EDX ) {
		const client_void_fn_t original = m_original_client_shutdown.load( std::memory_order_acquire );
		EngineBridge*          bridge   = m_instance;
		if( bridge && !bridge->m_hooks_removed ) {
			// a recording still running ends here, through the engine's own
			// stop, so the demo stamps sign it while the hooks are in.
			bridge->stop_recording( );
			bridge->m_events->dispatch( client_shutdown_event_t{ } );
			bridge->m_savestates.shutdown( );
			bridge->remove_hooks( );
		}

		original( self );
	}

	void P2SR_THISCALL_HOOK EngineBridge::LevelInitPostEntity( void* self P2SR_EDX ) {
		m_original_level_init_post_entity.load( std::memory_order_acquire )( self );

		EngineBridge* bridge = m_instance;
		if( !bridge || bridge->m_hooks_removed || !bridge->m_engine_client )
			return;

		if( bridge->m_level.map_loaded( bridge->m_engine_client->GetLevelNameShort( ) ) ) {
			bridge->m_alive[ 0 ] = bridge->m_alive[ 1 ] = false;
			bridge->m_flags_touched[ 0 ] = bridge->m_flags_touched[ 1 ] = false;
			bridge->m_buttons_seen[ 0 ] = bridge->m_buttons_seen[ 1 ] = 0;
			bridge->reset_guest( );
			std::memcpy( bridge->m_game_state->m_map, bridge->m_level.map( ), sizeof( bridge->m_game_state->m_map ) );
			// the frames refresh it only once the load is done: map_loaded's
			// listeners (a challenge mode snap arming) see this load's.
			bridge->m_game_state->m_challenge_mode = bridge->challenge_mode( );
			bridge->m_events->dispatch( map_loaded_event_t{ bridge->m_level.map( ) } );
		}
		// a reload of the same map (a death, a restart) keeps its savestates.
		bridge->m_savestates.map_loaded( bridge->m_engine_client->GetLevelNameShort( ) );
	}

	void P2SR_THISCALL_HOOK EngineBridge::LevelShutdown( void* self P2SR_EDX ) {
		EngineBridge* bridge = m_instance;
		if( bridge && !bridge->m_hooks_removed && bridge->m_level.loaded( ) ) {
			const std::int32_t tick = bridge->current_tick( );
			bridge->apply_cm_timer( bridge->m_cm_timer.level_end( tick ) );

			// the tracker forgets the map; the event still needs it.
			char map[ max_map_name ];
			std::memcpy( map, bridge->m_level.map( ), sizeof( map ) );
			bridge->m_level.level_shutdown( );
			bridge->m_events->dispatch( level_end_event_t{ map, tick } );
		}
		if( bridge && !bridge->m_hooks_removed )
			bridge->m_savestates.level_shutdown( );
		if( bridge ) {
			bridge->m_online_guest.level_shutdown( );
			bridge->m_guest_wait          = { };
			bridge->m_server_active       = false;
			bridge->m_server_players[ 0 ] = bridge->m_server_players[ 1 ] = player_state_t{ };
			bridge->m_coop_level.level_end( );
			bridge->m_run_start.level_end( );
			bridge->hurry( false );
		}

		m_original_level_shutdown.load( std::memory_order_acquire )( self );
	}

	void P2SR_THISCALL_HOOK EngineBridge::GameFrame( void* self P2SR_EDX, bool simulating ) {
		m_original_game_frame.load( std::memory_order_acquire )( self, simulating );

		// a paused server calls GameFrame without simulating; nothing moved.
		EngineBridge* bridge = m_instance;
		if( bridge && !bridge->m_hooks_removed && simulating )
			bridge->on_game_frame( );
	}

	void EngineBridge::challenge_at_level_init( const char* map, bool challenge ) noexcept {
		std::snprintf( m_challenge_map, sizeof( m_challenge_map ), "%s", map ? map : "" );
		m_challenge_at_init = challenge;
	}

	// the end flags' spawner reads sv_bonus_challenge's integer straight
	// from the variable during level init (docs/re/engine_events.md), so
	// writing the value fields is enough for it. the text stays as it was:
	// the console set at level start (Client::level_started) then sees a
	// change if there is one, puts the text in step and sends the value to
	// a guest.
	bool P2SR_THISCALL_HOOK EngineBridge::LevelInit( void* self P2SR_EDX, const char* map, const char* entities,
	                                                 const char* old_level, const char* landmark, bool load_game,
	                                                 bool background ) {
		EngineBridge* bridge = m_instance;
		if( bridge && !bridge->m_hooks_removed && map && bridge->m_challenge_map[ 0 ] &&
		    std::strcmp( map, bridge->m_challenge_map ) == 0 ) {
			con_var_t* variable = bridge->m_commands.find_variable( "sv_bonus_challenge" );
			if( variable ) {
				con_var_t* value = variable->m_parent ? variable->m_parent : variable;
				value->m_integer = bridge->m_challenge_at_init ? 1 : 0;
				value->m_float   = bridge->m_challenge_at_init ? 1.0f : 0.0f;
			}
		}

		return m_original_level_init.load( std::memory_order_acquire )( self, map, entities, old_level, landmark,
		                                                                load_game, background );
	}

	int P2SR_THISCALL_HOOK EngineBridge::StartRecording( sdk::CDemoRecorder* self P2SR_EDX, const char* name,
	                                                     bool continuously ) {
		const int     result = m_original_start_recording.load( std::memory_order_acquire )( self, name, continuously );
		EngineBridge* bridge = m_instance;
		if( !bridge || bridge->m_hooks_removed || self != bridge->m_demo_recorder )
			return result;

		// the recorder refuses some starts (during playback, for one). one
		// that starts in a level records nothing until the full update it
		// asks for arrives, a few ticks later: demo_start fires then
		// (SetSignonState), with the tick the demo counts from.
		if( self->IsRecording( ) ) {
			copy_text( bridge->m_demo_name, name );
			bridge->m_demo_waiting = true;
			bridge->m_demo_recorder_data.started( name );
		}

		return result;
	}

	void P2SR_THISCALL_HOOK EngineBridge::SetSignonState( sdk::CDemoRecorder* self P2SR_EDX, int state ) {
		m_original_set_signon_state.load( std::memory_order_acquire )( self, state );

		EngineBridge* bridge = m_instance;
		if( bridge && !bridge->m_hooks_removed && self == bridge->m_demo_recorder )
			bridge->m_demo_recorder_data.signon_state( state, self->IsRecording( ) );
		if( bridge && !bridge->m_hooks_removed && self == bridge->m_demo_recorder && state == sdk::signon_state_full &&
		    bridge->m_demo_waiting && self->IsRecording( ) ) {
			bridge->m_demo_waiting = false;
			bridge->m_events->dispatch( demo_start_event_t{ bridge->m_demo_name, bridge->recording_first_tick( ) } );
		}
	}

	void P2SR_THISCALL_HOOK EngineBridge::StopRecording( sdk::CDemoRecorder* self P2SR_EDX ) {
		EngineBridge* bridge = m_instance;
		bool          was_recording{ };
		int           ticks{ };
		if( bridge && !bridge->m_hooks_removed && self == bridge->m_demo_recorder ) {
			// the engine calls this on every disconnect, recording or not.
			was_recording = self->IsRecording( );
			if( was_recording )
				ticks = self->GetRecordingTick( );

			// a recording stopped before its first tick still had a start.
			if( was_recording && bridge->m_demo_waiting )
				bridge->m_events->dispatch( demo_start_event_t{ bridge->m_demo_name, bridge->current_tick( ) } );
			bridge->m_demo_waiting = false;
		}

		// the file is closed now: nothing more goes into it.
		m_original_stop_recording.load( std::memory_order_acquire )( self );
		if( bridge && self == bridge->m_demo_recorder )
			bridge->m_demo_recorder_data.stopped( );

		if( was_recording && m_instance == bridge )
			bridge->m_events->dispatch( demo_stop_event_t{ bridge->m_demo_name, ticks } );
	}

	// the game tick the running recording's first tick is: the recorder
	// counts the client's ticks from the full update it began with, so the
	// client's tick less the recording's is that tick (docs/re/engine_events.md).
	std::int32_t EngineBridge::recording_first_tick( ) const noexcept {
		const std::int32_t client = m_client_globals && *m_client_globals ? ( *m_client_globals )->tickcount
		                                                                  : current_tick( );
		return client - m_demo_recorder->GetRecordingTick( );
	}

	bool P2SR_THISCALL_HOOK EngineBridge::AcceptInput( sdk::CBaseEntity* self P2SR_EDX, const char* input,
	                                                   void* activator, void* caller, sdk::variant_t value,
	                                                   int output ) {
		report_input( self, input, value );
		return m_original_accept_input.load( std::memory_order_acquire )( self, input, activator, caller, value,
		                                                                  output );
	}

	bool P2SR_THISCALL_HOOK EngineBridge::AcceptInputPointer( sdk::CBaseEntity* self P2SR_EDX, const char* input,
	                                                          void* activator, void* caller,
	                                                          const sdk::variant_t* value, int output ) {
		if( value )
			report_input( self, input, *value );
		return m_original_accept_input_pointer.load( std::memory_order_acquire )( self, input, activator, caller, value,
		                                                                          output );
	}

	void EngineBridge::report_input( sdk::CBaseEntity* self, const char* input, const sdk::variant_t& value ) {
		// the input is reported before it runs, as the entity may remove itself.
		// nothing is formatted while no one listens.
		EngineBridge* bridge = m_instance;
		if( bridge && !bridge->m_hooks_removed && bridge->m_events->listener_count( event_t::entity_input ) ) {
			const char* target_name = self->m_iName( );
			const char* class_name  = self->m_iClassname( );
			char        parameter[ 256 ];
			format_variant( value, parameter, sizeof( parameter ) );
			bridge->m_events->dispatch( entity_input_event_t{ target_name ? target_name : "",
			                                                  class_name ? class_name : "", input ? input : "",
			                                                  parameter, bridge->current_tick( ) } );
		}
	}

	void EngineBridge::set_run_start( std::int32_t tick ) noexcept {
		if( m_coop_start.installed( ) )
			m_run_start.want( tick );
	}

	// the value alone, as sv_bonus_challenge's in LevelInit: nothing is said about
	// it, and it is back before the run. no effect without sv_cheats, which Solo Co-op has on.
	void EngineBridge::hurry( bool on ) noexcept {
		if( on == m_hurries || !m_timescale )
			return;
		constexpr float hurried_speed{ 10.0f };
		con_var_t*      value = m_timescale->m_parent ? m_timescale->m_parent : m_timescale;
		if( on )
			m_unhurried_speed = value->m_float;
		// one set meanwhile stays.
		if( on || value->m_float == hurried_speed ) {
			value->m_float   = on ? hurried_speed : m_unhurried_speed;
			value->m_integer = static_cast< int >( value->m_float );
		}
		m_hurries = on;
	}

	void P2SR_THISCALL_HOOK EngineBridge::CoopStart( void* self P2SR_EDX ) {
		EngineBridge* bridge = m_instance;
		if( bridge && !bridge->m_hooks_removed && bridge->m_run_start.keep( self, bridge->current_tick( ) ) )
			return;
		m_original_coop_start.load( std::memory_order_acquire )( self );
	}

	// the placement step credits the owner's portals placed statistic only
	// when the portal really moved, so a change in a player's count is a
	// placement by that player.
	void P2SR_THISCALL_HOOK EngineBridge::PortalPlacement( sdk::CProp_Portal* self P2SR_EDX ) {
		EngineBridge* bridge = m_instance;
		const bool    watch  = bridge && !bridge->m_hooks_removed &&
		                   bridge->m_events->listener_count( event_t::portal_placed );
		std::int32_t before[ 2 ]{ };
		if( watch ) {
			for( std::int32_t number = 0; number < 2; ++number ) {
				sdk::CBasePlayer* player = bridge->player_entity( number );
				before[ number ]         = player ? player->iNumPortalsPlaced( ) : 0;
			}
		}

		m_original_portal_placement.load( std::memory_order_acquire )( self );

		if( !watch || m_instance != bridge )
			return;

		for( std::int32_t number = 0; number < 2; ++number ) {
			sdk::CBasePlayer* player = bridge->player_entity( number );
			if( !player || player->iNumPortalsPlaced( ) <= before[ number ] )
				continue;

			const std::int32_t portal = self->m_bIsPortal2( ) ? 1 : 0;
			bridge->m_events->dispatch(
			    portal_placed_event_t{ number, portal, self->placed_position( ), bridge->current_tick( ) } );
		}
	}

	bool EngineBridge::set_command_source( std::int32_t player, command_source_fn_t source, void* context ) noexcept {
		if( player < 0 || player > 1 || !m_process_usercmds.installed( ) )
			return false;

		m_command_sources[ player ] = { source, source ? context : nullptr };
		return true;
	}

	// the engine's view calls act for the active split-screen player: for
	// another, it acts for that one and then for the one before again. the
	// slot is clamped to the players there are, so outside split screen
	// only player 0 is acted for.
	bool EngineBridge::act_for( std::int32_t player, bool ( *act )( sdk::IVEngineClient& engine, void* context ),
	                            void*        context ) noexcept {
		if( m_hooks_removed || !m_engine_client || !m_engine_client->IsInGame( ) || player < 0 || player > 1 )
			return false;
		sdk::IVEngineClient& engine = *m_engine_client;
		const int            active = engine.GetActiveSplitScreenPlayerSlot( );
		if( active == player )
			return act( engine, context );
		engine.SetActiveSplitScreenPlayerSlot( player );
		const bool acted = engine.GetActiveSplitScreenPlayerSlot( ) == player && act( engine, context );
		engine.SetActiveSplitScreenPlayerSlot( active );
		return acted;
	}

	bool EngineBridge::set_view_angles( std::int32_t player, const vector_t& angles ) noexcept {
		return act_for(
		    player,
		    []( sdk::IVEngineClient& engine, void* context ) {
			    engine.SetViewAngles( &static_cast< const vector_t* >( context )->m_x );
			    return true;
		    },
		    const_cast< vector_t* >( &angles ) );
	}

	bool EngineBridge::client_view( std::int32_t player, vector_t& angles ) noexcept {
		return act_for(
		    player,
		    []( sdk::IVEngineClient& engine, void* context ) {
			    engine.GetViewAngles( &static_cast< vector_t* >( context )->m_x );
			    return true;
		    },
		    &angles );
	}

	bool EngineBridge::sent_eye_angles( std::int32_t player, vector_t& angles ) noexcept {
		struct ask_t {
			EngineBridge* m_bridge;
			vector_t*     m_angles;
		} ask{ this, &angles };
		if( !m_client_fields.m_eye_pitch.known( ) || !m_client_fields.m_eye_yaw.known( ) )
			return false;
		return act_for(
		    player,
		    []( sdk::IVEngineClient& engine, void* context ) {
			    const ask_t& own    = *static_cast< ask_t* >( context );
			    const void*  entity = own.m_bridge->client_entity( engine.GetLocalPlayer( ) );
			    if( !entity )
				    return false;
			    // sent as 0 to 360; a view's pitch is -90 to 90.
			    *own.m_angles = { std::remainder( own.m_bridge->m_client_fields.m_eye_pitch.of( entity ), 360.0f ),
			                      std::remainder( own.m_bridge->m_client_fields.m_eye_yaw.of( entity ), 360.0f ),
			                      0.0f };
			    return true;
		    },
		    &ask );
	}

	bool EngineBridge::drawn_view( std::int32_t player, vector_t& eye, vector_t& angles ) const noexcept {
		view_matrix_t matrix{ };
		float         width{ }, height{ };
		if( m_hooks_removed || !m_engine_client || !m_engine_client->IsInGame( ) ||
		    m_engine_client->GetActiveSplitScreenPlayerSlot( ) != player || !view( matrix, width, height ) )
			return false;
		return view_from_matrix( matrix, eye, angles );
	}

	bool EngineBridge::player_view_offset( vector_t& offset ) noexcept {
		if( m_hooks_removed || !m_game_state || !m_engine_client )
			return false;

		// the same player as the game state's (update_game_state): the
		// client's entity where the server's isn't read, and a demo's
		// recording player, the client's local one while it plays.
		const game_state_t& state = *m_game_state;
		if( state.m_demo_playback || m_client_view_slot >= 0 ||
		    ( state.m_coop_role == coop_role_t::guest && !m_server_active ) ) {
			const std::int32_t local  = m_client_view_slot >= 0 ? m_client_view_slot + 1
			                                                    : m_engine_client->GetLocalPlayer( );
			void*              entity = m_client_fields.m_view_offset.known( ) ? client_entity( local ) : nullptr;
			if( !entity )
				return false;
			offset = m_client_fields.m_view_offset.of( entity );
			return true;
		}

		sdk::CBasePlayer* entity = m_server_active ? player_entity( state.m_splitscreen ? controlled_slot( ) : 0 )
		                                           : nullptr;
		if( !entity )
			return false;

		// every player is the same class: its data description names the field.
		if( !m_view_offset_looked ) {
			m_view_offset_looked = true;
			if( game::portal2_engine_signatures( ).base_entity_get_data_desc_map_slot )
				m_view_offset = field_offset( entity->GetDataDescMap( ), "m_vecViewOffset",
				                              sdk::field_type_t::vector_type );
			if( !m_view_offset.known( ) )
				add_problem(
				    "engine bridge: the player's view offset field wasn't found; the HUD's position shows no eye" );
		}
		if( !m_view_offset.known( ) )
			return false;
		offset = m_view_offset.of( entity );
		return true;
	}

	// a batch of user commands reaches a player before the server runs them
	// (docs/re/input_hud.md); their buttons wait for the next snapshot.
	void P2SR_THISCALL_HOOK EngineBridge::ProcessUsercmds( void* self P2SR_EDX, sdk::CUserCmd* commands, int count,
	                                                       int total, int dropped, bool paused ) {
		EngineBridge* bridge = m_instance;
		if( bridge && !bridge->m_hooks_removed && bridge->m_level.loaded( ) ) {
			const std::int32_t number = bridge->player_number( self );
			if( number >= 0 ) {
				const command_source_t& source = bridge->m_command_sources[ number ];
				if( source.m_source )
					replace_commands( commands, total, source.m_source, source.m_context );
				bridge->m_buttons_seen[ number ] |= batch_buttons( commands, count, total, dropped, paused );
			}
		}

		m_original_process_usercmds.load( std::memory_order_acquire )( self, commands, count, total, dropped, paused );
	}

	// the end flags' touch handler runs while a player touches them; the
	// first touch per player per level is the event. in single player the
	// game submits its time from inside this call, so that is where the
	// timer stops finished. in coop the run ends when both players' flags
	// are in, inside the second one's call: the game's own result
	// message comes only in a match session without cheats, so the timer
	// doesn't wait for it.
	bool EngineBridge::crosshair_drawn( std::int32_t slot, bool& shown ) const noexcept {
		const std::int8_t drawn =
		    m_crosshair_drawn[ view_slot( m_game_state && m_game_state->m_splitscreen, slot ) ].load(
		        std::memory_order_relaxed );
		if( drawn < 0 || !m_crosshair_should_draw.installed( ) )
			return false;
		shown = drawn != 0;
		return true;
	}

	bool EngineBridge::split_view_centre( std::int32_t slot, std::int32_t& x, std::int32_t& y ) const noexcept {
		if( slot < 0 || slot > 1 || !m_game_state || !m_game_state->m_splitscreen )
			return false;
		// seen in this frame or the one before: the views are drawn after
		// the frame event, so a view gone from the screen drops a frame late.
		const view_centre_t& centre = m_view_centres[ slot ];
		if( centre.m_frame == ~std::uint64_t{ } || centre.m_frame > m_frame || m_frame - centre.m_frame > 1 )
			return false;
		x = centre.m_x;
		y = centre.m_y;
		return true;
	}

	// the HUD asks each element every frame whether to draw it; the stock
	// crosshair's answer is kept as it is. In split screen each slot's HUD
	// asks its own panel with that slot active.
	bool P2SR_THISCALL_HOOK EngineBridge::CrosshairShouldDraw( void* self P2SR_EDX ) {
		const bool    shown  = m_original_crosshair_should_draw.load( std::memory_order_acquire )( self );
		EngineBridge* bridge = m_instance;
		if( bridge && !bridge->m_hooks_removed ) {
			const bool split = bridge->m_game_state->m_splitscreen && bridge->m_engine_client;
			const auto slot  = split ? view_slot( true, bridge->m_engine_client->GetActiveSplitScreenPlayerSlot( ) )
			                         : std::uint8_t{ 0 };
			bridge->m_crosshair_drawn[ slot ].store( shown ? 1 : 0, std::memory_order_relaxed );
		}
		return shown;
	}

	void P2SR_THISCALL_HOOK EngineBridge::EndNodeTouch( void* self P2SR_EDX, void* other ) {
		EngineBridge* bridge = m_instance;
		std::int32_t  player = -1;
		bool          sad_horn{ };
		if( bridge && !bridge->m_hooks_removed ) {
			player   = bridge->player_number( other );
			sad_horn = bridge->m_sad_horn.known( ) && bridge->m_sad_horn.of( self ) != 0;
			if( player >= 0 && !bridge->m_flags_touched[ player ] ) {
				bridge->m_flags_touched[ player ] = true;
				bridge->m_events->dispatch( cm_flags_event_t{ player, bridge->current_tick( ) } );
			}
		}

		m_original_end_touch.load( std::memory_order_acquire )( self, other );

		const bool coop_end = player >= 0 && bridge && bridge->m_role != coop_role_t::none &&
		                      bridge->m_flags_touched[ 0 ] && bridge->m_flags_touched[ 1 ];
		const bool solo_end = player == 0 && bridge && bridge->m_role == coop_role_t::none;
		if( bridge && m_instance == bridge && ( solo_end || coop_end ) && !sad_horn && bridge->challenge_mode( ) &&
		    bridge->m_hooked[ static_cast< std::size_t >( event_t::cm_timer_stop ) ] ) {
			const std::int32_t tick = bridge->current_tick( );
			bridge->apply_cm_timer( bridge->m_cm_timer.finish( bridge->seconds_taken( ), tick,
			                                                   bridge->m_server_globals->interval_per_tick ) );
		}
	}

	void P2SR_CDECL EngineBridge::StatusCommand( const sdk::CCommand& ) {
		EngineBridge* bridge = m_instance;
		if( bridge && bridge->m_status )
			bridge->m_status( bridge->m_status_context, &console_print_line, nullptr );
	}

	// p2sr_trace 0|1, a strict 0 or 1 as p2boost's p2boost_trace takes.
	void P2SR_CDECL EngineBridge::TraceCommand( const sdk::CCommand& command ) {
		EngineBridge* bridge = m_instance;
		if( !bridge || !bridge->m_trace )
			return;

		const char* text = command.ArgC( ) == 2 ? command.Arg( 1 ) : nullptr;
		if( !text || ( text[ 0 ] != '0' && text[ 0 ] != '1' ) || text[ 1 ] ) {
			console_print( "[p2sr] usage: p2sr_trace 0|1\n" );
			return;
		}

		bridge->m_trace( bridge->m_trace_context, text[ 0 ] == '1' );
	}

	const char* EngineBridge::key_binding( std::int32_t code ) const noexcept {
		if( !m_engine_client || m_hooks_removed || code < 0 || code >= sdk::IVEngineClient::button_code_count )
			return nullptr;
		return m_engine_client->Key_BindingForKey( code );
	}

	const char* EngineBridge::alias_value( std::string_view name ) const noexcept {
		return m_hooks_removed ? nullptr : m_aliases.value( name );
	}

	bool EngineBridge::video_mode( std::int32_t& width, std::int32_t& height, bool& windowed,
	                               bool& borderless ) const noexcept {
		if( !m_material_system || m_hooks_removed )
			return false;
		const sdk::MaterialSystemConfig* config = m_material_system->GetCurrentConfigForVideoCard( );
		return config && video_mode_from_config( *config, width, height, windowed, borderless );
	}

	bool EngineBridge::console_visible( ) const noexcept {
		return m_engine_client && m_engine_client->Con_IsVisible( );
	}

	void P2SR_CDECL EngineBridge::ChallengeModeCommand( const sdk::CCommand& command ) {
		EngineBridge* bridge = m_instance;
		if( !bridge )
			return;

		if( command.ArgC( ) < 2 )
			console_print( "[p2sr] usage: p2sr_challenge_mode <map>\n" );
		else if( !bridge->start_challenge_mode( command.Arg( 1 ) ) )
			console_print( "[p2sr] challenge mode can't start: the game's own path wasn't found (p2sr_status)\n" );
	}
}
