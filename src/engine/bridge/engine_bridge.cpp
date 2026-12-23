#include "engine_bridge.h"

#include "console.h"
#include "engine_signatures.h"
#include "game_profile.h"
#include "interface_factory.h"
#include "os.h"
#include "text.h"

#include <cstdio>
#include <cstring>
#include <initializer_list>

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
		// Portal 2's default cl_forwardspeed and cl_sidespeed, used when the
		// cvars can't be read.
		constexpr float default_move_speed{ 175.0f };

		float normalised_move( float move, const ConVar* speed ) noexcept {
			const float maximum = speed && speed->GetFloat( ) > 0.0f ? speed->GetFloat( ) : default_move_speed;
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

	const ConVar* EngineBridge::find_variable( const char* name ) const {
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
		}
		else if( !listener && m_variable_callback ) {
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

		bridge->m_variable_listener( bridge->m_variable_context, ConVar::of( variable ) );
	}

	bool EngineBridge::clear_cheats_flagged( ) {
		if( !m_engine_client || m_hooks_removed || !m_cheats_flagged )
			return false;

		// at once, not queued: the match title's frame would mark the session
		// again before a queued command ran.
		if( m_cheats_flagged->GetInt( ) != 0 )
			m_engine_client->ExecuteClientCmd( "sv_cheats_flagged 0" );

		return m_cheats_flagged->GetInt( ) == 0;
	}

	const char* EngineBridge::console_variable( const char* name ) const {
		sdk::ICvar* cvar = m_hooks_removed ? nullptr : m_interfaces.cvar( );
		if( !cvar || !name || !name[ 0 ] )
			return nullptr;

		// FindVar answers null for a command, whose fields aren't a value.
		const auto* variable = static_cast< const ConVar* >( cvar->FindVar( name ) );
		return variable ? variable->GetString( ) : nullptr;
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

	std::int32_t EngineBridge::current_tick( ) const noexcept {
		if( m_server_active && m_server_globals )
			return m_server_globals->tickcount;

		if( m_client_globals && *m_client_globals )
			return ( *m_client_globals )->tickcount;

		return 0;
	}

	bool EngineBridge::challenge_mode( ) const noexcept {
		return m_bonus_challenge && m_bonus_challenge->GetInt( ) != 0;
	}

	// players are numbered 0 and 1 (events.h); on the server they are the
	// entities in edicts 1 and 2.
	sdk::CBasePlayer* EngineBridge::player_entity( std::int32_t number ) const noexcept {
		const sdk::CGlobalVars* globals = m_server_globals;
		if( !globals || number < 0 || number > 1 || number + 1 > globals->maxClients )
			return nullptr;

		return static_cast< sdk::CBasePlayer* >( sdk::edict_entity( *globals, number + 1 ) );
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

		// what other threads printed since the last frame.
		console_flush( );

		if( m_engine_client ) {
			const bool connected = m_engine_client->IsConnected( );
			const bool in_game   = connected && m_engine_client->IsInGame( );
			const bool loading   = m_engine_client->IsDrawingLoadingImage( );
			savestate_frame( in_game && !loading );
			refresh_state( connected, in_game, loading );
			coop_frame( in_game && !loading );

			if( m_challenge_start.pending( ) )
				start_pending_challenge( !connected && !loading );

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

		// world drawing: one branch with nothing drawn.
		if( m_debug_draw && m_game_state->m_map[ 0 ] )
			debug_draw_frame( );

		if( m_world_draw.busy( ) && m_screen_lines )
			draw_overlay_without_views( );
	}

	// a chamber asked for while a map ran, once the game is at its menu.
	void EngineBridge::start_pending_challenge( bool at_menu ) {
		const challenge_step_t step = m_challenge_start.frame( at_menu );
		if( step == challenge_step_t::start &&
		    !( can_start_challenge_mode( ) && start_challenge_session( m_challenge_start.map( ) ) ) )
			console_print( "[p2sr] challenge mode: %s couldn't start at the menu\n", m_challenge_start.map( ) );
		else if( step == challenge_step_t::expired )
			console_print( "[p2sr] challenge mode: the game didn't reach its menu; %s doesn't start\n",
			               m_challenge_start.map( ) );
	}

	// while the 3D views reach the scene depth's call, the shapes are
	// projected there, with each view's own matrix (SceneFrame); while they
	// don't (a load, the menu, no call found), here, and drawn whole over the
	// picture.
	void EngineBridge::draw_overlay_without_views( ) {
		const std::uint32_t views = m_scene_depth.views( );
		m_scene_quiet             = views != m_scene_views ? 0 : ( m_scene_quiet < 2 ? m_scene_quiet + 1 : 2 );
		m_scene_views             = views;

		view_matrix_t matrix{ };
		float         width = 0, height = 0;

		screen_frame_t* frame = !m_scene_depth.installed( ) || m_scene_quiet >= 2 ? m_screen_lines->begin( ) : nullptr;
		if( frame && view( matrix, width, height ) ) {
			// outside the views, split screen's is the controlled robot's.
			m_world_draw.set_slot( view_slot( m_game_state->m_splitscreen, controlled_slot( ) ) );
			m_world_draw.frame( *frame, matrix, width, height );
			m_screen_lines->publish( frame );
		}
		else if( frame ) {
			m_screen_lines->release( frame );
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

		// the options and keys are the player's, not the savestate's.
		if( m_savestates.op( ) == savestate_op_t::load && m_savestates.runs( frame ) )
			m_game_config.keep( m_kept_variables );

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
		}
		else if( done.m_ok ) {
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

		const coop_role_t role = max_clients > 1 ? ( m_server_seen ? coop_role_t::host : coop_role_t::guest )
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
		}
		else if( m_client_globals && *m_client_globals ) {
			state.m_tick              = ( *m_client_globals )->tickcount;
			state.m_interval_per_tick = ( *m_client_globals )->interval_per_tick;
		}

		// the players come from the server's last tick. a coop guest doesn't
		// see the server: its players come from the client's entities and
		// its button commands instead, as do its events (coop_bridge.cpp).
		// p2sr_debug_client_player reads a splitscreen slot that way.
		if( in_game && ( m_client_view_slot >= 0 || ( role == coop_role_t::guest && !m_server_active ) ) ) {
			client_players( m_client_view_slot, state.m_player, state.m_partner );
			m_buttons_seen[ 0 ] = m_buttons_seen[ 1 ] = 0;
		}
		else if( m_server_active ) {
			const std::int32_t local = state.m_splitscreen ? controlled_slot( ) : 0;
			state.m_player           = m_server_players[ local ];
			state.m_partner          = max_clients > 1 ? m_server_players[ 1 - local ] : player_state_t{ };

			// what every command since the last snapshot held, so a press in
			// one command (a scroll-wheel jump) is never lost between frames.
			state.m_player.m_buttons_seen = state.m_player.m_buttons | m_buttons_seen[ local ];

			if( max_clients > 1 )
				state.m_partner.m_buttons_seen = state.m_partner.m_buttons | m_buttons_seen[ 1 - local ];

			m_buttons_seen[ 0 ] = m_buttons_seen[ 1 ] = 0;
		}
		else {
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
			                               sdk::fieldtype_t::ehandle_type );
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
			ConVar* variable = bridge->m_commands.find_variable( "sv_bonus_challenge" );
			if( variable ) {
				ConVar* value   = variable->m_pParent ? variable->m_pParent : variable;
				value->m_nValue = bridge->m_challenge_at_init ? 1 : 0;
				value->m_fValue = bridge->m_challenge_at_init ? 1.0f : 0.0f;
			}
		}

		return m_original_level_init.load( std::memory_order_acquire )( self, map, entities, old_level, landmark,
		                                                                load_game, background );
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
		ConVar*         value = m_timescale->m_pParent ? m_timescale->m_pParent : m_timescale;

		if( on )
			m_unhurried_speed = value->m_fValue;

		// one set meanwhile stays.
		if( on || value->m_fValue == hurried_speed ) {
			value->m_fValue = on ? hurried_speed : m_unhurried_speed;
			value->m_nValue = static_cast< int >( value->m_fValue );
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

		const sdk::MaterialSystem_Config_t* config = m_material_system->GetCurrentConfigForVideoCard( );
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
