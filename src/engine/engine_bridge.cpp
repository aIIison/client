#include "engine_bridge.h"

#include "console.h"
#include "engine_signatures.h"
#include "game_profile.h"
#include "interface_factory.h"
#include "os.h"
#include "text.h"
#include "vmt.h"

#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <initializer_list>

namespace p2sr {
	EngineBridge* EngineBridge::m_instance{ };

	std::atomic< EngineBridge::frame_stage_notify_fn_t >    EngineBridge::m_original_frame_stage_notify{ };
	std::atomic< EngineBridge::client_void_fn_t >           EngineBridge::m_original_client_shutdown{ };
	std::atomic< EngineBridge::client_void_fn_t >           EngineBridge::m_original_level_init_post_entity{ };
	std::atomic< EngineBridge::client_void_fn_t >           EngineBridge::m_original_level_shutdown{ };
	std::atomic< EngineBridge::game_frame_fn_t >            EngineBridge::m_original_game_frame{ };
	std::atomic< EngineBridge::start_recording_fn_t >       EngineBridge::m_original_start_recording{ };
	std::atomic< EngineBridge::stop_recording_fn_t >        EngineBridge::m_original_stop_recording{ };
	std::atomic< EngineBridge::accept_input_fn_t >          EngineBridge::m_original_accept_input{ };
	std::atomic< EngineBridge::accept_input_pointer_fn_t >  EngineBridge::m_original_accept_input_pointer{ };
	std::atomic< EngineBridge::portal_placement_fn_t >      EngineBridge::m_original_portal_placement{ };
	std::atomic< EngineBridge::end_touch_fn_t >             EngineBridge::m_original_end_touch{ };
	std::atomic< EngineBridge::process_usercmds_fn_t >      EngineBridge::m_original_process_usercmds{ };
	std::atomic< EngineBridge::dispatch_user_message_fn_t > EngineBridge::m_original_dispatch_user_message{ };

	namespace {
		using get_base_entity_fn_t = void*(P2SR_THISCALL*)( void* self );
		using recorder_int_fn_t    = int( P2SR_THISCALL* )( void* self );
		using recorder_bool_fn_t   = bool( P2SR_THISCALL* )( void* self );

		// the search path id of the folder demos are recorded into.
		constexpr const char* demo_path_id{ "P2SR_DEMOS" };

		// Portal 2's default cl_forwardspeed and cl_sidespeed, used when the
		// cvars can't be read.
		constexpr float default_move_speed{ 175.0f };

		// the events only the server sees: a coop guest of a stock host
		// can't fire them (#103).
		constexpr bool server_only( event_t event ) noexcept {
			return event == event_t::player_spawn || event == event_t::cm_timer_start || event == event_t::cm_timer_stop ||
			       event == event_t::entity_input || event == event_t::portal_placed || event == event_t::cm_flags;
		}

		template < typename value_t >
		value_t read( const void* base, std::ptrdiff_t offset ) noexcept {
			return Address{ base }.at< value_t >( offset );
		}

		float normalised_move( float move, const con_var_t* speed ) noexcept {
			const float maximum = speed && speed->value_float( ) > 0.0f ? speed->value_float( ) : default_move_speed;
			const float value   = move / maximum;
			return value > 1.0f ? 1.0f : value < -1.0f ? -1.0f
			                                           : value;
		}

		// p2sr_debug_events: one console line per event.
		void describe( const map_loaded_event_t& event, char* out, std::size_t size ) {
			std::snprintf( out, size, "map=%s", event.m_map );
		}

		void describe( const level_start_event_t& event, char* out, std::size_t size ) {
			std::snprintf( out, size, "map=%s tick=%d", event.m_map, event.m_tick );
		}

		void describe( const level_end_event_t& event, char* out, std::size_t size ) {
			std::snprintf( out, size, "map=%s tick=%d", event.m_map, event.m_tick );
		}

		void describe( const cm_timer_start_event_t& event, char* out, std::size_t size ) {
			std::snprintf( out, size, "tick=%d", event.m_tick );
		}

		void describe( const cm_timer_stop_event_t& event, char* out, std::size_t size ) {
			std::snprintf( out, size, "tick=%d ticks=%d finished=%d", event.m_tick, event.m_ticks, event.m_finished ? 1 : 0 );
		}

		void describe( const player_spawn_event_t& event, char* out, std::size_t size ) {
			std::snprintf( out, size, "player=%d tick=%d", event.m_player, event.m_tick );
		}

		void describe( const restart_event_t& event, char* out, std::size_t size ) {
			std::snprintf( out, size, "map=%s tick=%d", event.m_map, event.m_tick );
		}

		void describe( const demo_start_event_t& event, char* out, std::size_t size ) {
			std::snprintf( out, size, "name=%s tick=%d", event.m_name, event.m_tick );
		}

		void describe( const demo_stop_event_t& event, char* out, std::size_t size ) {
			std::snprintf( out, size, "name=%s ticks=%d", event.m_name, event.m_ticks );
		}

		void describe( const mode_changed_event_t& event, char* out, std::size_t size ) {
			std::snprintf( out, size, "mode=%s previous=%s", run_mode_name( event.m_mode ), run_mode_name( event.m_previous ) );
		}

		void describe( const frame_event_t& event, char* out, std::size_t size ) {
			const game_state_t& state = *event.m_state;
			std::snprintf( out, size, "frame=%llu dt=%.4f map=%s tick=%d pos=%.1f %.1f %.1f vel=%.1f %.1f %.1f buttons=0x%x seen=0x%x ground=%d",
			               static_cast< unsigned long long >( event.m_frame ), static_cast< double >( event.m_frame_time ), state.m_map, state.m_tick,
			               static_cast< double >( state.m_player.m_position.m_x ), static_cast< double >( state.m_player.m_position.m_y ),
			               static_cast< double >( state.m_player.m_position.m_z ), static_cast< double >( state.m_player.m_velocity.m_x ),
			               static_cast< double >( state.m_player.m_velocity.m_y ), static_cast< double >( state.m_player.m_velocity.m_z ),
			               state.m_player.m_buttons, state.m_player.m_buttons_seen, state.m_player.m_grounded ? 1 : 0 );
		}

		void describe( const entity_input_event_t& event, char* out, std::size_t size ) {
			std::snprintf( out, size, "target=%s class=%s input=%s parameter=%s tick=%d", event.m_target_name, event.m_class_name, event.m_input_name,
			               event.m_parameter, event.m_tick );
		}

		void describe( const portal_placed_event_t& event, char* out, std::size_t size ) {
			std::snprintf( out, size, "player=%d portal=%d pos=%.1f %.1f %.1f tick=%d", event.m_player, event.m_portal,
			               static_cast< double >( event.m_position.m_x ), static_cast< double >( event.m_position.m_y ),
			               static_cast< double >( event.m_position.m_z ), event.m_tick );
		}

		void describe( const cm_flags_event_t& event, char* out, std::size_t size ) {
			std::snprintf( out, size, "player=%d tick=%d", event.m_player, event.m_tick );
		}

		template < typename event_payload_t >
		void debug_listener( void*, const event_payload_t& event ) {
			char line[ 512 ];
			describe( event, line, sizeof( line ) );
			console_print( "[p2sr] event %s %s\n", event_name( event_payload_t::type ), line );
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
			m_watcher = std::thread{ [ this ] {
				watch( );
			} };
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
		const bool client_loaded = m_signatures && m_signatures->client_module && os::find_module( m_signatures->client_module ) != 0;
		if( !m_hooks_removed && client_loaded )
			remove_hooks( );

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
		if( const std::uint64_t steam_id = local_steam_id( ) ) {
			std::snprintf( line, sizeof( line ), "[p2sr]   steam id       %llu", static_cast< unsigned long long >( steam_id ) );
			print( context, line );
		}

		if( m_events && state( ) == bridge_state_t::running ) {
			// one line listing every event that can't fire right now.
			std::size_t used = static_cast< std::size_t >( std::snprintf( line, sizeof( line ), "[p2sr]   events off    " ) );
			bool        any{ };
			for( std::size_t index = 0; index < event_count && used < sizeof( line ); ++index ) {
				const auto event = static_cast< event_t >( index );
				if( event == event_t::mode_changed || m_events->available( event ) )
					continue;
				used += static_cast< std::size_t >( std::snprintf( line + used, sizeof( line ) - used, "%s%s", any ? ", " : "", event_name( event ) ) );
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
			m_original_frame_stage_notify.store( reinterpret_cast< frame_stage_notify_fn_t >( *slot ), std::memory_order_release );
			if( !m_frame_stage_notify.install( slot, reinterpret_cast< void* >( &FrameStageNotify ) ) ) {
				add_problem( "engine bridge: the client's FrameStageNotify couldn't be hooked; every game event is off" );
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
			add_problem( "engine bridge: no engine client interface; level, frame and demo events and the key bindings are off" );

		// the video config the game options read; a plain static in the
		// material system, so finding it once is enough.
		m_material_system = m_interfaces.material_system( );
		if( !m_material_system || !m_material_system->GetCurrentConfigForVideoCard( ) )
			add_problem( "engine bridge: the material system's video config wasn't found; the display mode stays unknown" );

		if( m_commands.connect( m_interfaces.cvar( ) ) ) {
			m_commands.add( "p2sr_status", "Print the client's state, its features and every problem.", &StatusCommand );
			if( m_trace )
				m_commands.add( "p2sr_trace", "Record frame times; p2sr_trace 0 writes logs/frame_metrics.csv in the user data folder.", &TraceCommand );
			m_commands.add( "p2sr_debug_events", "Print game events to the console. 0 off, 1 every event but frame, 2 also frame.", &DebugEventsCommand );
			m_commands.add( "p2sr_challenge_mode", "Start a challenge mode run of a chamber the way the game's challenge mode menu does: p2sr_challenge_mode <map>.",
			                &ChallengeModeCommand );
			m_bonus_challenge = m_commands.find_variable( "sv_bonus_challenge" );
			m_cheats          = m_commands.find_variable( "sv_cheats" );
			m_commands.add( "p2sr_debug_draw", "Draw a box around the player, a line along the view and a label, following the player (again: off). Checks world drawing.", &DebugDrawCommand );
			m_commands.add( "p2sr_debug_project", "Project a point in front of the player to the screen and cast the screen centre back (world drawing check).", &DebugProjectCommand );
			m_commands.add( "p2sr_debug_binds", "Print every key binding the engine holds, by key code (checks the game options' binds).", &DebugBindsCommand );
			m_commands.add( "p2sr_debug_video_mode", "Print the video mode the material system holds (checks the game options' display mode).", &DebugVideoModeCommand );
			m_commands.add( "p2sr_debug_teleport", "Move the local player: p2sr_debug_teleport <x> <y> <z>. Needs sv_cheats 1, as setpos does.", &DebugTeleportCommand );
			// the game's own challenge mode menu sets it; development-only and
			// hidden, so the console couldn't. visible, the client's menu and
			// test scripts start challenge mode the same way. remove( )
			// restores the flags.
			if( m_bonus_challenge )
				m_commands.remove_flags( "sv_bonus_challenge", cvar_flag_development_only | cvar_flag_hidden );
			// the coop lobby holds the game's own auto start while it hosts
			// (frontend/match_lobby.h); development-only, so the console couldn't.
			m_commands.remove_flags( "ui_lobby_noautostart", cvar_flag_development_only );
			m_forward_speed = m_commands.find_variable( "cl_forwardspeed" );
			m_side_speed    = m_commands.find_variable( "cl_sidespeed" );
		} else {
			add_problem( "engine bridge: the console couldn't be reached; p2sr_status and p2sr_debug_events are missing" );
		}

		if( m_engine_client && m_interfaces.base_client( ) ) {
			m_hooked[ static_cast< std::size_t >( event_t::frame ) ] = true;
			install_client( );
			install_demo_recorder( );
		}
		install_server( );
		install_coop( );

		update_availability( );
		set_state( bridge_state_t::running );
	}

	void EngineBridge::install_client( ) {
		// the level hooks: map_loaded and level_start follow the client's
		// level init, level_end its level shutdown, and the client's shutdown
		// takes every hook out while the game's modules are still loaded.
		sdk::IBaseClientDLL* base_client = m_interfaces.base_client( );
		m_original_client_shutdown.store( reinterpret_cast< client_void_fn_t >( *base_client->ShutdownSlot( ) ), std::memory_order_release );
		if( !m_client_shutdown.install( base_client->ShutdownSlot( ), reinterpret_cast< void* >( &ClientShutdown ) ) )
			add_problem( "engine bridge: the client's Shutdown couldn't be hooked; hooks stay in at quit" );

		m_original_level_init_post_entity.store( reinterpret_cast< client_void_fn_t >( *base_client->LevelInitPostEntitySlot( ) ), std::memory_order_release );
		m_original_level_shutdown.store( reinterpret_cast< client_void_fn_t >( *base_client->LevelShutdownSlot( ) ), std::memory_order_release );
		const bool level_init = m_level_init_post_entity.install( base_client->LevelInitPostEntitySlot( ), reinterpret_cast< void* >( &LevelInitPostEntity ) );
		const bool level_end  = m_level_shutdown.install( base_client->LevelShutdownSlot( ), reinterpret_cast< void* >( &LevelShutdown ) );
		if( level_init && level_end ) {
			for( const event_t event : { event_t::map_loaded, event_t::level_start, event_t::level_end, event_t::restart } )
				m_hooked[ static_cast< std::size_t >( event ) ] = true;
		} else {
			m_level_init_post_entity.remove( );
			m_level_shutdown.remove( );
			add_problem( "engine bridge: the client's level hooks failed; map_loaded, level_start, level_end and restart are off" );
		}

		// the client's own globals give the tick on a coop guest. the
		// signature must be the HudUpdate the client's vtable points to.
		const Address hud_update = m_modules.m_client.find( m_signatures->client_hud_update );
		if( hud_update && hud_update == base_client->HudUpdateAddress( ) )
			m_client_globals = hud_update.at< sdk::client_globals_t** >( m_signatures->xref_client_hud_update_globals );
		else
			add_problem( "engine bridge: the client's globals weren't found; the tick on a coop guest stays 0" );

		// the front end's single-player start, which the challenge mode menu
		// uses. both calls must land in the client module.
		const Address start_site   = m_modules.m_client.find( m_signatures->start_single_player );
		const Address ui_game_data = start_site ? start_site.add( m_signatures->xref_start_single_player_ui ).call_target( ) : Address{ };
		const Address start_play   = start_site ? start_site.add( m_signatures->xref_start_single_player_play ).call_target( ) : Address{ };
		if( m_modules.m_client.contains( ui_game_data ) && m_modules.m_client.contains( start_play ) ) {
			m_ui_game_data        = ui_game_data.as< ui_game_data_fn_t >( );
			m_start_single_player = start_play.as< start_single_player_fn_t >( );
		} else {
			add_problem( "engine bridge: the game's single-player start wasn't found; Continue sets sv_bonus_challenge after the level starts instead" );
		}
	}

	bool EngineBridge::start_challenge_mode( const char* map ) {
		if( !can_start_challenge_mode( ) || !map || !map[ 0 ] )
			return false;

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
		const Address load       = disconnect ? disconnect.add( m_signatures->xref_client_state_disconnect_demo_recorder - 2 ) : Address{ };
		// `mov ecx, [imm32]` (8B 0D) on Windows, `mov eax, [imm32]` (A1) on
		// Linux; either way the operand is the recorder pointer's address.
		const Address operand  = disconnect ? disconnect.add( m_signatures->xref_client_state_disconnect_demo_recorder ) : Address{ };
		const bool    loads    = ( load && load.at< std::uint16_t >( ) == 0x0d8b ) || ( operand && operand.add( -1 ).at< std::uint8_t >( ) == 0xa1 );
		void*         recorder = loads ? operand.to< Address >( ).to< void* >( ) : nullptr;
		void**        methods  = vmt_of( recorder );
		if( !methods || !m_modules.m_engine.contains( Address{ methods[ -1 ] } ) ) {
			add_problem( "engine bridge: the demo recorder wasn't found; demo_start and demo_stop are off" );
			return;
		}

		void** start_slot = vmt_slot( recorder, m_signatures->demo_recorder_start_recording_slot );
		void** stop_slot  = vmt_slot( recorder, m_signatures->demo_recorder_stop_recording_slot );
		m_original_start_recording.store( reinterpret_cast< start_recording_fn_t >( *start_slot ), std::memory_order_release );
		m_original_stop_recording.store( reinterpret_cast< stop_recording_fn_t >( *stop_slot ), std::memory_order_release );
		if( !m_start_recording.install( start_slot, reinterpret_cast< void* >( &StartRecording ) ) ||
		    !m_stop_recording.install( stop_slot, reinterpret_cast< void* >( &StopRecording ) ) ) {
			m_start_recording.remove( );
			m_stop_recording.remove( );
			add_problem( "engine bridge: the demo recorder couldn't be hooked; demo_start and demo_stop are off" );
			return;
		}

		m_demo_recorder                                               = recorder;
		m_hooked[ static_cast< std::size_t >( event_t::demo_start ) ] = true;
		m_hooked[ static_cast< std::size_t >( event_t::demo_stop ) ]  = true;
	}

	bool EngineBridge::start_recording( const char* path ) {
		sdk::IBaseClientDLL* base_client = m_interfaces.base_client( );
		if( !path || !path[ 0 ] || !m_demo_recorder || m_hooks_removed || !base_client )
			return false;

		// the checks and calls of the engine's DemoRecord, in its order
		// (docs/re/engine_events.md). the start goes through the hooked slot,
		// so demo_start fires as for any recording.
		const auto is_recording = vfunc< recorder_bool_fn_t >( m_demo_recorder, static_cast< std::ptrdiff_t >( m_signatures->demo_recorder_is_recording_slot ) );
		if( is_recording( m_demo_recorder ) || ( m_engine_client && m_engine_client->IsPlayingDemo( ) ) )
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
		vfunc< start_recording_fn_t >( m_demo_recorder, static_cast< std::ptrdiff_t >( m_signatures->demo_recorder_start_recording_slot ) )( m_demo_recorder, path, false );
		return is_recording( m_demo_recorder );
	}

	bool EngineBridge::allow_writes_to( const char* folder ) {
		if( std::strcmp( folder, m_demo_folder ) == 0 )
			return true;

		if( !m_file_system ) {
			const Module file_system{ m_signatures->file_system_module };
			m_file_system = file_system ? sdk::InterfaceFactory{ file_system }.get< sdk::IFileSystem >( ) : nullptr;
			if( !m_file_system )
				return false;
		}

		// one folder at a time: the previous one goes.
		if( m_demo_folder[ 0 ] )
			m_file_system->RemoveSearchPath( m_demo_folder, demo_path_id );
		m_file_system->AddSearchPath( folder, demo_path_id, true );
		copy_text( m_demo_folder, folder );
		return true;
	}

	void EngineBridge::stop_recording( ) {
		if( !m_demo_recorder || m_hooks_removed )
			return;

		const auto is_recording = vfunc< recorder_bool_fn_t >( m_demo_recorder, static_cast< std::ptrdiff_t >( m_signatures->demo_recorder_is_recording_slot ) );
		if( is_recording( m_demo_recorder ) )
			vfunc< stop_recording_fn_t >( m_demo_recorder, static_cast< std::ptrdiff_t >( m_signatures->demo_recorder_stop_recording_slot ) )( m_demo_recorder );
	}

	// ClientCmd_Unrestricted queues the line, so commands like map run where
	// the console would run them, not inside the frame hook that asked.
	std::uint64_t EngineBridge::local_steam_id( ) const noexcept {
		if( !m_engine_client || m_hooks_removed )
			return 0;
		alignas( 8 ) std::uint8_t info[ player_info_size ]{ };
		const int                 local = m_engine_client->GetLocalPlayer( );
		if( local <= 0 || !m_engine_client->GetPlayerInfo( local, info ) )
			return 0;
		return steam_id_from_player_info( info );
	}

	bool EngineBridge::play_demo( const char* path ) {
		char command[ 600 ];
		if( !m_demo_recorder || m_hooks_removed || !play_demo_command( path, command, sizeof( command ) ) )
			return false;
		const auto is_recording = vfunc< recorder_bool_fn_t >( m_demo_recorder, static_cast< std::ptrdiff_t >( m_signatures->demo_recorder_is_recording_slot ) );
		if( is_recording( m_demo_recorder ) )
			return false;
		return run_command( command );
	}

	bool EngineBridge::teleport( std::int32_t player, const vector_t* position, const vector_t* angles, const vector_t* velocity ) {
		// the server has to run here; a coop guest's partner owns it.
		if( m_hooks_removed || !m_server_active || m_game_state->m_coop_role == coop_role_t::guest || !m_signatures->base_entity_teleport_slot )
			return false;
		void* entity = player_entity( player );
		if( !entity )
			return false;

		using teleport_fn_t = void( P2SR_THISCALL* )( void* self, const vector_t* position, const vector_t* angles, const vector_t* velocity, bool slow_high_accuracy );
		vfunc< teleport_fn_t >( entity, static_cast< std::ptrdiff_t >( m_signatures->base_entity_teleport_slot ) )( entity, position, angles, velocity, true );
		return true;
	}

	void P2SR_CDECL EngineBridge::DebugTeleportCommand( const sdk::CCommand& command ) {
		EngineBridge* bridge = m_instance;
		if( !bridge )
			return;
		if( !bridge->m_cheats || bridge->m_cheats->value_float( ) == 0.0f ) {
			console_print( "[p2sr] p2sr_debug_teleport needs sv_cheats 1\n" );
			return;
		}
		if( command.ArgC( ) != 4 ) {
			console_print( "[p2sr] usage: p2sr_debug_teleport <x> <y> <z>\n" );
			return;
		}

		const vector_t position{ static_cast< float >( std::atof( command.Arg( 1 ) ) ), static_cast< float >( std::atof( command.Arg( 2 ) ) ),
		                         static_cast< float >( std::atof( command.Arg( 3 ) ) ) };
		const vector_t still{ 0.0f, 0.0f, 0.0f };
		const bool     moved = bridge->teleport( 0, &position, nullptr, &still );
		console_print( "[p2sr] p2sr_debug_teleport: %s %.1f %.1f %.1f\n", moved ? "moved to" : "couldn't move to", position.m_x, position.m_y, position.m_z );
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

	// a point 200 units along the view from the eye should land in the screen's
	// centre, and the centre's ray should start near the eye.
	void P2SR_CDECL EngineBridge::DebugProjectCommand( const sdk::CCommand& ) {
		EngineBridge* bridge = m_instance;
		view_matrix_t matrix{ };
		float         width = 0, height = 0;
		if( !bridge || !bridge->m_game_state || !bridge->view( matrix, width, height ) ) {
			console_print( "[p2sr] p2sr_debug_project: no view\n" );
			return;
		}
		const player_state_t& player  = bridge->m_game_state->m_player;
		constexpr float       radians = 3.14159265f / 180.0f;
		const float           pitch = player.m_angles.m_x * radians, yaw = player.m_angles.m_y * radians;
		const vector_t        eye{ player.m_position.m_x, player.m_position.m_y, player.m_position.m_z + ( player.m_ducked ? 28.0f : 64.0f ) };
		const vector_t        ahead{ eye.m_x + 200.0f * std::cos( pitch ) * std::cos( yaw ), eye.m_y + 200.0f * std::cos( pitch ) * std::sin( yaw ), eye.m_z - 200.0f * std::sin( pitch ) };
		float                 x = 0, y = 0;
		const bool            seen = world_to_screen( matrix, ahead, width, height, x, y );
		vector_t              origin{ }, direction{ };
		const bool            ray = screen_ray( matrix, width / 2, height / 2, width, height, origin, direction );
		console_print( "[p2sr] p2sr_debug_project: screen %.0fx%.0f, point ahead %s %.1f %.1f, centre ray %s from %.1f %.1f %.1f dir %.3f %.3f %.3f, eye %.1f %.1f %.1f\n", width, height,
		               seen ? "at" : "behind", x, y, ray ? "ok" : "failed", origin.m_x, origin.m_y, origin.m_z, direction.m_x, direction.m_y, direction.m_z, eye.m_x, eye.m_y, eye.m_z );
	}

	// p2sr_debug_draw: a cyan box around the player, a yellow line along
	// their view and a label at its end, following the player every frame;
	// again turns it off.
	void P2SR_CDECL EngineBridge::DebugDrawCommand( const sdk::CCommand& ) {
		EngineBridge* bridge = m_instance;
		if( !bridge )
			return;
		bridge->m_debug_draw = !bridge->m_debug_draw;
		if( !bridge->m_debug_draw )
			bridge->m_world_draw.clear( draw_layer_t::debug );
		console_print( "[p2sr] p2sr_debug_draw: %s%s\n", bridge->m_debug_draw ? "on" : "off", bridge->m_screen_lines ? "" : " (nothing draws: no UI)" );
	}

	void EngineBridge::debug_draw_frame( ) noexcept {
		const player_state_t& player = m_game_state->m_player;
		const vector_t        centre{ player.m_position.m_x, player.m_position.m_y, player.m_position.m_z + 36.0f };
		constexpr float       radians = 3.14159265f / 180.0f;
		const vector_t        ahead{ centre.m_x + 150.0f * std::cos( player.m_angles.m_y * radians ), centre.m_y + 150.0f * std::sin( player.m_angles.m_y * radians ), centre.m_z };
		m_world_draw.clear( draw_layer_t::debug );
		m_world_draw.add_box( draw_layer_t::debug, centre, { 48.0f, 48.0f, 72.0f }, player.m_angles.m_y, 0xFF00FFFFu );
		m_world_draw.add_line( draw_layer_t::debug, centre, ahead, 0xFFFFFF00u );
		m_world_draw.add_text( draw_layer_t::debug, ahead, "P2SR 0123", 0xFFFFFFFFu );
	}

	bool EngineBridge::run_command( const char* command ) {
		if( !m_engine_client || m_hooks_removed || !command || !command[ 0 ] )
			return false;

		m_engine_client->ClientCmd_Unrestricted( command );
		return true;
	}

	bool EngineBridge::add_command( const char* name, const char* help, ConsoleCommandRegistry::callback_fn_t callback ) {
		return !m_hooks_removed && m_commands.add( name, help, callback );
	}

	const con_var_t* EngineBridge::find_variable( const char* name ) const {
		return m_hooks_removed ? nullptr : m_commands.find_variable( name );
	}

	bool EngineBridge::server_plugins_loaded( ) const {
		struct search_t {
			std::uintptr_t m_core;
			bool           m_found;
		};
		search_t search{ os::module_containing( reinterpret_cast< const void* >( &bridge_state_text ) ), false };
		os::for_each_module(
		    []( const os::module_info_t& module, void* context ) {
			    auto& search = *static_cast< search_t* >( context );
			    if( module.m_base == search.m_core )
				    return true;

			    // a server plugin answers CreateInterface with one of these
			    // (Source SDK 2013, engine/iserverplugin.h); no game module does.
			    const auto factory = reinterpret_cast< sdk::create_interface_fn_t >( os::module_export( module.m_base, "CreateInterface" ) );
			    for( const char* name : { "ISERVERPLUGINCALLBACKS003", "ISERVERPLUGINCALLBACKS002", "ISERVERPLUGINCALLBACKS001" } )
				    search.m_found = search.m_found || ( factory && factory( name, nullptr ) );
			    return !search.m_found;
		    },
		    &search );

		return search.m_found;
	}

	void EngineBridge::install_server( ) {
		const Module&               server = m_modules.m_server;
		const sdk::InterfaceFactory factory{ server };
		auto*                       game_dll    = factory ? factory.get< sdk::IServerGameDLL >( ) : nullptr;
		auto*                       player_info = factory ? factory.get< sdk::IPlayerInfoManager >( ) : nullptr;
		m_server_globals                        = player_info ? player_info->GetGlobalVars( ) : nullptr;
		if( !game_dll || !m_server_globals ) {
			add_problem( "engine bridge: the server module or its interfaces weren't found; every server event is off" );
			return;
		}

		// once per server tick: players, spawns and the challenge mode timer.
		m_original_game_frame.store( reinterpret_cast< game_frame_fn_t >( *game_dll->GameFrameSlot( ) ), std::memory_order_release );
		if( !m_game_frame.install( game_dll->GameFrameSlot( ), reinterpret_cast< void* >( &GameFrame ) ) ) {
			add_problem( "engine bridge: the server's GameFrame couldn't be hooked; every server event is off" );
			return;
		}
		m_hooked[ static_cast< std::size_t >( event_t::player_spawn ) ] = true;

		// entity inputs: AcceptInput is shared by every entity class. the
		// detours install on the game thread, the only one that runs these
		// functions, so their originals are set before any call reaches them.
		const Address accept_input = server.find( m_signatures->accept_input );
		const bool    by_pointer   = m_signatures->accept_input_variant_by_pointer;
		void*         hook         = by_pointer ? reinterpret_cast< void* >( &AcceptInputPointer ) : reinterpret_cast< void* >( &AcceptInput );
		if( accept_input && m_accept_input.install( accept_input.as< void* >( ), m_signatures->accept_input_prologue, hook ) ) {
			if( by_pointer )
				m_original_accept_input_pointer.store( reinterpret_cast< accept_input_pointer_fn_t >( m_accept_input.trampoline( ) ), std::memory_order_release );
			else
				m_original_accept_input.store( reinterpret_cast< accept_input_fn_t >( m_accept_input.trampoline( ) ), std::memory_order_release );
			m_hooked[ static_cast< std::size_t >( event_t::entity_input ) ] = true;
		} else {
			add_problem( "engine bridge: the server's AcceptInput wasn't found or couldn't be hooked; entity_input is off" );
		}

		const Address placement = server.find( m_signatures->portal_placement );
		if( placement && m_portal_placement.install( placement.as< void* >( ), m_signatures->portal_placement_prologue, reinterpret_cast< void* >( &PortalPlacement ) ) ) {
			m_original_portal_placement.store( reinterpret_cast< portal_placement_fn_t >( m_portal_placement.trampoline( ) ), std::memory_order_release );
			m_hooked[ static_cast< std::size_t >( event_t::portal_placed ) ] = true;
		} else {
			add_problem( "engine bridge: the portal placement wasn't found or couldn't be hooked; portal_placed is off" );
		}

		// every user command a player sends: without it the input HUD sees
		// only the last command of each tick.
		const Address usercmds = m_signatures->player_process_usercmds ? server.find( m_signatures->player_process_usercmds ) : Address{ };
		if( usercmds && m_process_usercmds.install( usercmds.as< void* >( ), m_signatures->player_process_usercmds_prologue, reinterpret_cast< void* >( &ProcessUsercmds ) ) )
			m_original_process_usercmds.store( reinterpret_cast< process_usercmds_fn_t >( m_process_usercmds.trampoline( ) ), std::memory_order_release );
		else
			add_problem( "engine bridge: the server's user command processing wasn't found; the input HUD sees one command per tick" );

		// the end flags: one class overrides the touch handler, so it has
		// exactly one vtable slot.
		const Address end_touch = server.find( m_signatures->cm_end_touch );
		void**        end_slot  = end_touch ? server.unique_slot( end_touch ) : nullptr;
		if( end_slot ) {
			m_original_end_touch.store( reinterpret_cast< end_touch_fn_t >( *end_slot ), std::memory_order_release );
			m_sad_horn_offset = end_touch.at< std::int32_t >( m_signatures->xref_cm_end_touch_sad_horn );
		}
		if( end_slot && m_end_touch.install( end_slot, reinterpret_cast< void* >( &EndNodeTouch ) ) ) {
			m_hooked[ static_cast< std::size_t >( event_t::cm_flags ) ] = true;
		} else {
			add_problem( "engine bridge: the challenge mode end flags weren't found; cm_flags and cm_timer_stop's finish are off" );
		}

		// the challenge mode timer reads the statistic UpdateSecondsTaken writes.
		const Address seconds = server.find( m_signatures->update_seconds_taken );
		m_seconds_offset      = seconds ? seconds.at< std::int32_t >( m_signatures->xref_update_seconds_taken_seconds ) : 0;
		if( m_seconds_offset > 0 && m_bonus_challenge && m_end_touch.installed( ) ) {
			m_hooked[ static_cast< std::size_t >( event_t::cm_timer_start ) ] = true;
			m_hooked[ static_cast< std::size_t >( event_t::cm_timer_stop ) ]  = true;
		} else {
			add_problem( "engine bridge: the challenge mode timer's statistic or sv_bonus_challenge wasn't found; cm_timer_start and cm_timer_stop are off" );
		}
	}

	void EngineBridge::remove_hooks( ) {
		m_hooks_removed = true;

		// the server first: its hooks reach into the client's state.
		m_end_touch.remove( );
		m_dispatch_user_message.remove( );
		m_process_usercmds.remove( );
		m_portal_placement.remove( );
		m_accept_input.remove( );
		m_game_frame.remove( );
		m_stop_recording.remove( );
		m_start_recording.remove( );
		if( m_file_system && m_demo_folder[ 0 ] )
			m_file_system->RemoveSearchPath( m_demo_folder, demo_path_id );
		m_demo_folder[ 0 ] = '\0';
		m_file_system      = nullptr;
		m_level_shutdown.remove( );
		m_level_init_post_entity.remove( );
		m_client_shutdown.remove( );
		m_frame_stage_notify.remove( );

		set_debug_events( 0 );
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
			return m_server_globals->m_tick_count;
		if( m_client_globals && *m_client_globals )
			return ( *m_client_globals )->m_tick_count;
		return 0;
	}

	bool EngineBridge::challenge_mode( ) const noexcept {
		return m_bonus_challenge && m_bonus_challenge->value_integer( ) != 0;
	}

	// players are numbered 0 and 1 (events.h); on the server they are the
	// entities in edicts 1 and 2.
	void* EngineBridge::player_entity( std::int32_t number ) const noexcept {
		const sdk::server_globals_t* globals = m_server_globals;
		if( !globals || !globals->m_edicts || number < 0 || number > 1 || number + 1 > globals->m_max_clients )
			return nullptr;

		const std::uint8_t* edict = globals->m_edicts + static_cast< std::size_t >( number + 1 ) * sdk::edict_size;
		if( read< std::uint32_t >( edict, 0 ) & sdk::edict_free_flag )
			return nullptr;

		void* unknown = read< void* >( edict, sdk::edict_unknown_offset );
		return unknown ? vfunc< get_base_entity_fn_t >( unknown, static_cast< std::ptrdiff_t >( m_signatures->server_unknown_get_base_entity_slot ) )( unknown ) : nullptr;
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
		const void* player = m_seconds_offset > 0 ? player_entity( 0 ) : nullptr;
		return player ? read< float >( player, m_seconds_offset ) : 0.0f;
	}

	void EngineBridge::on_frame( ) {
		const auto  now        = std::chrono::steady_clock::now( );
		const float frame_time = m_frame ? std::chrono::duration< float >( now - m_last_frame ).count( ) : 0.0f;
		m_last_frame           = now;

		if( m_engine_client ) {
			const bool connected = m_engine_client->IsConnected( );
			const bool in_game   = connected && m_engine_client->IsInGame( );
			const bool loading   = m_engine_client->IsDrawingLoadingImage( );
			refresh_state( connected, in_game, loading );
			coop_frame( in_game && !loading );

			// the frame trace: one relaxed load while it isn't recording.
			if( m_metrics && m_metrics->collecting( ) ) {
				m_metrics->set_simulating( m_game_state->m_map[ 0 ] && !m_game_state->m_loading && !m_game_state->m_paused );
				m_metrics->set_coop( m_game_state->m_coop_role != coop_role_t::none );
			}
			if( m_metrics )
				m_metrics->record_frame( );

			bool restart{ };
			if( m_hooked[ static_cast< std::size_t >( event_t::level_start ) ] && m_level.frame( connected, in_game, loading, restart ) ) {
				const std::int32_t tick = current_tick( );
				if( restart )
					m_events->dispatch( restart_event_t{ m_level.map( ), tick } );
				m_events->dispatch( level_start_event_t{ m_level.map( ), tick } );
			}
		}

		m_events->dispatch( frame_event_t{ m_frame++, frame_time, m_game_state } );

		// world drawing: one branch with nothing drawn.
		if( m_debug_draw && m_game_state->m_map[ 0 ] )
			debug_draw_frame( );
		if( m_world_draw.busy( ) && m_screen_lines ) {
			view_matrix_t matrix{ };
			float         width = 0, height = 0;
			if( view( matrix, width, height ) )
				m_world_draw.frame( m_screen_lines, matrix, width, height );
		}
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
		const coop_role_t  role        = max_clients > 1 ? ( m_server_seen ? coop_role_t::host : coop_role_t::guest ) : coop_role_t::none;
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

		if( m_server_active && m_server_globals ) {
			state.m_tick              = m_server_globals->m_tick_count;
			state.m_interval_per_tick = m_server_globals->m_interval_per_tick;
		} else if( m_client_globals && *m_client_globals ) {
			state.m_tick              = ( *m_client_globals )->m_tick_count;
			state.m_interval_per_tick = ( *m_client_globals )->m_interval_per_tick;
		}

		// the players come from the server's last tick. a coop guest doesn't
		// see the server, so its players stay unknown; its events come from
		// the client's entities instead (coop_bridge.cpp).
		if( m_server_active ) {
			std::int32_t local = 0;
			if( state.m_splitscreen ) {
				const int slot = m_engine_client->GetActiveSplitScreenPlayerSlot( );
				local          = slot == 1 ? 1 : 0;
			}
			state.m_player  = m_server_players[ local ];
			state.m_partner = max_clients > 1 ? m_server_players[ 1 - local ] : player_state_t{ };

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

		const std::int32_t tick = m_server_globals->m_tick_count;
		sample_players( tick );
		if( m_hooked[ static_cast< std::size_t >( event_t::cm_timer_start ) ] )
			apply_cm_timer( m_cm_timer.sample( challenge_mode( ), seconds_taken( ), tick, m_server_globals->m_interval_per_tick ) );
	}

	void EngineBridge::sample_players( std::int32_t tick ) {
		const game::engine_signatures_t& names = *m_signatures;
		for( std::int32_t number = 0; number < 2; ++number ) {
			player_state_t& player = m_server_players[ number ];
			const void*     entity = player_entity( number );
			if( !entity ) {
				player                   = player_state_t{ };
				m_alive[ number ]        = false;
				m_buttons_seen[ number ] = 0;
				continue;
			}

			const std::uint32_t flags   = read< std::uint32_t >( entity, names.entity_flags );
			const Address       command = Address{ entity }.add( names.player_last_command );
			player.m_position           = read< vector_t >( entity, names.entity_abs_origin );
			player.m_velocity           = read< vector_t >( entity, names.entity_abs_velocity );
			player.m_angles             = command.at< vector_t >( sdk::user_command_view_angles );
			player.m_buttons            = command.at< std::uint32_t >( sdk::user_command_buttons );
			player.m_forward_move       = normalised_move( command.at< float >( sdk::user_command_forward_move ), m_forward_speed );
			player.m_side_move          = normalised_move( command.at< float >( sdk::user_command_side_move ), m_side_speed );
			player.m_grounded           = ( flags & sdk::entity_flag_on_ground ) != 0;
			player.m_ducked             = ( flags & sdk::entity_flag_ducking ) != 0;
			player.m_known              = true;

			// several ticks can run in one frame; each one's last command counts.
			m_buttons_seen[ number ] |= player.m_buttons;

			// a spawn is the step from not alive (or not there) to alive.
			const bool alive = read< std::uint8_t >( entity, names.player_life_state ) == 0;
			if( alive && !m_alive[ number ] )
				m_events->dispatch( player_spawn_event_t{ number, tick } );
			m_alive[ number ] = alive;
		}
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
		}

		m_original_frame_stage_notify.load( std::memory_order_acquire )( self, stage );
	}

	// the game quits: take every hook and command out while the modules
	// they live in are still loaded.
	void P2SR_THISCALL_HOOK EngineBridge::ClientShutdown( void* self P2SR_EDX ) {
		const client_void_fn_t original = m_original_client_shutdown.load( std::memory_order_acquire );
		EngineBridge*          bridge   = m_instance;
		if( bridge && !bridge->m_hooks_removed )
			bridge->remove_hooks( );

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
			bridge->m_events->dispatch( map_loaded_event_t{ bridge->m_level.map( ) } );
		}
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
		if( bridge ) {
			bridge->m_server_active       = false;
			bridge->m_server_players[ 0 ] = bridge->m_server_players[ 1 ] = player_state_t{ };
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

	int P2SR_THISCALL_HOOK EngineBridge::StartRecording( void* self P2SR_EDX, const char* name, bool continuously ) {
		const int     result = m_original_start_recording.load( std::memory_order_acquire )( self, name, continuously );
		EngineBridge* bridge = m_instance;
		if( !bridge || bridge->m_hooks_removed || self != bridge->m_demo_recorder )
			return result;

		// the recorder refuses some starts (during playback, for one).
		const auto is_recording = vfunc< recorder_bool_fn_t >( self, static_cast< std::ptrdiff_t >( bridge->m_signatures->demo_recorder_is_recording_slot ) );
		if( is_recording( self ) ) {
			copy_text( bridge->m_demo_name, name );
			bridge->m_events->dispatch( demo_start_event_t{ bridge->m_demo_name, bridge->current_tick( ) } );
		}

		return result;
	}

	void P2SR_THISCALL_HOOK EngineBridge::StopRecording( void* self P2SR_EDX ) {
		EngineBridge* bridge = m_instance;
		bool          was_recording{ };
		int           ticks{ };
		if( bridge && !bridge->m_hooks_removed && self == bridge->m_demo_recorder ) {
			// the engine calls this on every disconnect, recording or not.
			was_recording = vfunc< recorder_bool_fn_t >( self, static_cast< std::ptrdiff_t >( bridge->m_signatures->demo_recorder_is_recording_slot ) )( self );
			if( was_recording )
				ticks = vfunc< recorder_int_fn_t >( self, static_cast< std::ptrdiff_t >( bridge->m_signatures->demo_recorder_get_recording_tick_slot ) )( self );
		}

		m_original_stop_recording.load( std::memory_order_acquire )( self );

		if( was_recording && m_instance == bridge )
			bridge->m_events->dispatch( demo_stop_event_t{ bridge->m_demo_name, ticks } );
	}

	bool P2SR_THISCALL_HOOK EngineBridge::AcceptInput( void* self P2SR_EDX, const char* input, void* activator, void* caller, sdk::variant_t value,
	                                                   int output ) {
		report_input( self, input, value );
		return m_original_accept_input.load( std::memory_order_acquire )( self, input, activator, caller, value, output );
	}

	bool P2SR_THISCALL_HOOK EngineBridge::AcceptInputPointer( void* self P2SR_EDX, const char* input, void* activator, void* caller,
	                                                          const sdk::variant_t* value, int output ) {
		if( value )
			report_input( self, input, *value );
		return m_original_accept_input_pointer.load( std::memory_order_acquire )( self, input, activator, caller, value, output );
	}

	void EngineBridge::report_input( void* self, const char* input, const sdk::variant_t& value ) {
		// the input is reported before it runs, as the entity may remove itself.
		// nothing is formatted while no one listens.
		EngineBridge* bridge = m_instance;
		if( bridge && !bridge->m_hooks_removed && bridge->m_events->listener_count( event_t::entity_input ) ) {
			const game::engine_signatures_t& names       = *bridge->m_signatures;
			const char*                      target_name = read< const char* >( self, names.entity_target_name );
			const char*                      class_name  = read< const char* >( self, names.entity_class_name );
			char                             parameter[ 256 ];
			format_variant( value, parameter, sizeof( parameter ) );
			bridge->m_events->dispatch( entity_input_event_t{ target_name ? target_name : "", class_name ? class_name : "", input ? input : "",
			                                                  parameter, bridge->current_tick( ) } );
		}
	}

	// the placement step credits the owner's portals placed statistic only
	// when the portal really moved, so a change in a player's count is a
	// placement by that player.
	void P2SR_THISCALL_HOOK EngineBridge::PortalPlacement( void* self P2SR_EDX ) {
		EngineBridge* bridge = m_instance;
		const bool    watch  = bridge && !bridge->m_hooks_removed && bridge->m_events->listener_count( event_t::portal_placed );
		std::int32_t  before[ 2 ]{ };
		if( watch ) {
			for( std::int32_t number = 0; number < 2; ++number ) {
				const void* player = bridge->player_entity( number );
				before[ number ]   = player ? read< std::int32_t >( player, bridge->m_signatures->player_portals_placed ) : 0;
			}
		}

		m_original_portal_placement.load( std::memory_order_acquire )( self );

		if( !watch || m_instance != bridge )
			return;

		const game::engine_signatures_t& names = *bridge->m_signatures;
		for( std::int32_t number = 0; number < 2; ++number ) {
			const void* player = bridge->player_entity( number );
			if( !player || read< std::int32_t >( player, names.player_portals_placed ) <= before[ number ] )
				continue;

			const std::int32_t portal = read< std::uint8_t >( self, names.portal_is_secondary ) ? 1 : 0;
			bridge->m_events->dispatch( portal_placed_event_t{ number, portal, read< vector_t >( self, names.portal_placed_position ), bridge->current_tick( ) } );
		}
	}

	// a batch of user commands reaches a player before the server runs them
	// (docs/re/input_hud.md); their buttons wait for the next snapshot.
	void P2SR_THISCALL_HOOK EngineBridge::ProcessUsercmds( void* self P2SR_EDX, std::uint8_t* commands, int count, int total, int dropped, bool paused ) {
		EngineBridge* bridge = m_instance;
		if( bridge && !bridge->m_hooks_removed && bridge->m_level.loaded( ) ) {
			const std::int32_t number = bridge->player_number( self );
			if( number >= 0 )
				bridge->m_buttons_seen[ number ] |= batch_buttons( commands, count, total, dropped, paused );
		}

		m_original_process_usercmds.load( std::memory_order_acquire )( self, commands, count, total, dropped, paused );
	}

	// the end flags' touch handler runs while a player touches them; the
	// first touch per player per level is the event. in single player the
	// game submits its time from inside this call, so that is where the
	// timer stops finished.
	void P2SR_THISCALL_HOOK EngineBridge::EndNodeTouch( void* self P2SR_EDX, void* other ) {
		EngineBridge* bridge = m_instance;
		std::int32_t  player = -1;
		bool          sad_horn{ };
		if( bridge && !bridge->m_hooks_removed ) {
			player   = bridge->player_number( other );
			sad_horn = bridge->m_sad_horn_offset > 0 && read< std::uint8_t >( self, bridge->m_sad_horn_offset ) != 0;
			if( player >= 0 && !bridge->m_flags_touched[ player ] ) {
				bridge->m_flags_touched[ player ] = true;
				bridge->m_events->dispatch( cm_flags_event_t{ player, bridge->current_tick( ) } );
			}
		}

		m_original_end_touch.load( std::memory_order_acquire )( self, other );

		if( bridge && m_instance == bridge && player == 0 && !sad_horn && bridge->m_role == coop_role_t::none && bridge->challenge_mode( ) &&
		    bridge->m_hooked[ static_cast< std::size_t >( event_t::cm_timer_stop ) ] ) {
			const std::int32_t tick = bridge->current_tick( );
			bridge->apply_cm_timer( bridge->m_cm_timer.finish( bridge->seconds_taken( ), tick, bridge->m_server_globals->m_interval_per_tick ) );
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

	bool EngineBridge::video_mode( std::int32_t& width, std::int32_t& height, bool& windowed, bool& borderless ) const noexcept {
		if( !m_material_system || m_hooks_removed )
			return false;
		const sdk::MaterialSystemConfig* config = m_material_system->GetCurrentConfigForVideoCard( );
		return config && video_mode_from_config( *config, width, height, windowed, borderless );
	}

	// one line per bound code, for comparing with the engine's own
	// key_listboundkeys (tests/game/engine_options.cfg).
	void P2SR_CDECL EngineBridge::DebugBindsCommand( const sdk::CCommand& ) {
		EngineBridge* bridge = m_instance;
		if( !bridge || !bridge->m_engine_client ) {
			console_print( "[p2sr] p2sr_debug_binds: the engine client isn't there\n" );
			return;
		}

		int bound = 0;
		for( std::int32_t code = 0; code < sdk::IVEngineClient::button_code_count; ++code ) {
			const char* binding = bridge->key_binding( code );
			if( !binding || !binding[ 0 ] )
				continue;
			console_print( "[p2sr] bind %d \"%s\"\n", code, binding );
			++bound;
		}
		console_print( "[p2sr] p2sr_debug_binds: %d keys bound\n", bound );
	}

	void P2SR_CDECL EngineBridge::DebugVideoModeCommand( const sdk::CCommand& ) {
		EngineBridge* bridge = m_instance;
		std::int32_t  width{ };
		std::int32_t  height{ };
		bool          windowed{ };
		bool          borderless{ };
		if( !bridge || !bridge->video_mode( width, height, windowed, borderless ) ) {
			console_print( "[p2sr] p2sr_debug_video_mode: unknown (p2sr_status)\n" );
			return;
		}

		const char* display = "fullscreen";
		if( windowed )
			display = borderless ? "windowed without border" : "windowed";
		console_print( "[p2sr] video mode %d x %d, %s\n", width, height, display );
	}

	bool EngineBridge::console_visible( ) const noexcept {
		return m_engine_client && m_engine_client->Con_IsVisible( );
	}

	void P2SR_CDECL EngineBridge::DebugEventsCommand( const sdk::CCommand& command ) {
		EngineBridge* bridge = m_instance;
		if( !bridge )
			return;

		if( command.ArgC( ) < 2 ) {
			console_print( "[p2sr] p2sr_debug_events is %d (0 off, 1 every event but frame, 2 also frame)\n", bridge->m_debug_events );
			return;
		}

		bridge->set_debug_events( std::atoi( command.Arg( 1 ) ) );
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

	void EngineBridge::set_debug_events( int level ) {
		level = level < 0 ? 0 : level > 2 ? 2
		                                  : level;
		if( !m_events || level == m_debug_events )
			return;

		// the listeners are added once and taken out together, by context.
		m_events->remove_listeners( &m_debug_events );
		m_debug_events = level;
		if( !level )
			return;

		void* context = &m_debug_events;
		m_events->add_listener< map_loaded_event_t >( &debug_listener< map_loaded_event_t >, context );
		m_events->add_listener< level_start_event_t >( &debug_listener< level_start_event_t >, context );
		m_events->add_listener< level_end_event_t >( &debug_listener< level_end_event_t >, context );
		m_events->add_listener< cm_timer_start_event_t >( &debug_listener< cm_timer_start_event_t >, context );
		m_events->add_listener< cm_timer_stop_event_t >( &debug_listener< cm_timer_stop_event_t >, context );
		m_events->add_listener< player_spawn_event_t >( &debug_listener< player_spawn_event_t >, context );
		m_events->add_listener< restart_event_t >( &debug_listener< restart_event_t >, context );
		m_events->add_listener< demo_start_event_t >( &debug_listener< demo_start_event_t >, context );
		m_events->add_listener< demo_stop_event_t >( &debug_listener< demo_stop_event_t >, context );
		m_events->add_listener< mode_changed_event_t >( &debug_listener< mode_changed_event_t >, context );
		m_events->add_listener< entity_input_event_t >( &debug_listener< entity_input_event_t >, context );
		m_events->add_listener< portal_placed_event_t >( &debug_listener< portal_placed_event_t >, context );
		m_events->add_listener< cm_flags_event_t >( &debug_listener< cm_flags_event_t >, context );
		if( level == 2 )
			m_events->add_listener< frame_event_t >( &debug_listener< frame_event_t >, context );
	}

}
