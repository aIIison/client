#include "client.h"

#include "clock.h"
#include "cm_maps.h"
#include "game_maps.h"
#include "console.h"
#include "store_schema.h"
#include "text.h"
#include "user_data.h"
#include "ui_backend.h"
#include "version.h"
#include "os.h"
#include "screen_input.h"
#include "shell.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace p2sr {

	Client g_client;

	namespace {
		// the folder the core library is in: ui/ (the documents and the
		// theme) and triggers/base/ (the shipped trigger sets) sit there.
		std::string core_folder( ) {
			const std::uintptr_t base   = os::module_containing( reinterpret_cast< const void* >( &core_folder ) );
			const std::string    folder = folder_of( base ? os::module_path( base ) : std::string{ } );

			return folder.empty( ) ? std::string{ "." } : folder;
		}

		// the engine bridge serves p2sr_status from the console.
		void print_client_status( void* client, EngineBridge::print_fn_t print, void* context ) {
			static_cast< const Client* >( client )->print_status( print, context );
		}

		// a whole non-negative decimal number; anything else is rejected
		// rather than coerced (docs/style.md).
		bool parse_value( const char* text, int& value ) noexcept {
			std::int32_t parsed{ };
			if( !parse_whole( text, parsed ) || parsed < 0 )
				return false;

			value = parsed;
			return true;
		}

		// the feature with this name, or feature_count.
		std::size_t find_feature( const char* name ) noexcept {
			if( !name )
				return feature_count;

			std::size_t index = 0;
			while( index < feature_count && std::strcmp( feature_table[ index ].m_name, name ) != 0 )
				++index;
			return index;
		}

		// one feature row, as p2sr_status and p2sr_feature list it.
		void format_feature_row( const Client& client, std::size_t index, const char* detail, char* line, std::size_t size ) {
			const auto  which = static_cast< feature_t >( index );
			const char* state = !client.feature_available( which ) ? "unavailable"
			                    : client.feature_active( which )   ? "active"
			                    : client.feature( which )          ? "off in run mode"
			                                                       : "off";
			std::snprintf( line, size, "[p2sr]   %-18s %4d  %-16s %s%s%s", feature_table[ index ].m_name, client.feature( which ), state,
			               run_status_name( feature_table[ index ].m_run_status ), detail && detail[ 0 ] ? ", " : "", detail ? detail : "" );
		}

		// p2sr_feature lives in the engine bridge's registry, for the core's
		// one client.
		void P2SR_CDECL FeatureCommand( const sdk::CCommand& command ) {
			g_client.feature_command( command.ArgC( ), command.Arg( 1 ), command.Arg( 2 ), &console_print_line, nullptr );
		}

		// the HUD's timer element; without it the HUD has nothing to show.
		constexpr const char* hud_document{ "screens/hud/timer.rml" };

	}

	Client::~Client( ) {
		shutdown( );
	}

	bool Client::startup( const startup_t& startup ) {
		if( m_started )
			return true;

		// every file the client writes lives in the user data folder; without
		// one there is nowhere safe to keep anything.
		if( !startup.m_user_data || !startup.m_user_data[ 0 ] )
			return false;

		m_user_data = startup.m_user_data;
		m_safe_mode = startup.m_safe_mode;
		m_test_mode = startup.m_test_mode;
		m_errors.clear( );
		m_available.fill( false );
		m_start_map[ 0 ] = '\0';
		// every start is in run mode: practice is chosen again each session.
		m_mode = run_mode_t::run;

		// the folder may not exist on first start. if it can't be made, the
		// config and store below fail and say so in p2sr_status.
		std::error_code error;
		std::filesystem::create_directories( std::filesystem::u8path( m_user_data ), error );

		// the logs folder, made here first for every log the client writes.
		// DXVK writes its log next to the game executable unless told
		// otherwise; it reads this when the renderer loads, after start-up.
		const std::string logs = m_user_data + "/logs";
		std::filesystem::create_directories( std::filesystem::u8path( logs ), error );
		os::set_environment_default( "DXVK_LOG_PATH", logs );

		install_features( );
		apply_enabled_state( );
		m_started = true;
		return true;
	}

	// every feature validates its own signatures and stays off on failure; a
	// failure is listed under p2sr_status issues. a feature member installs
	// here with require( feature_t::x, m_x.install( ... ), "reason" ).
	void Client::install_features( ) {
		// settings and history come first: features read their settings and
		// write attempts while they install.
		require( m_config.load( m_user_data.c_str( ) ), "config file unreadable; using defaults" );
		// cl_fov and cl_viewmodelfov aren't archived by the game; the client
		// keeps them (#249).
		require( m_remembered_fov.install( m_config, game_options::remembered_fov ), "the field of view won't be kept across restarts: its setting couldn't be added" );
		require( m_remembered_viewmodel_fov.install( m_config, game_options::remembered_viewmodel_fov ),
		         "the portal gun field of view won't be kept across restarts: its setting couldn't be added" );
		// the feature rows' saved values, before anything reads them; the
		// settings screen shows each row with why it can't be used.
		settings::FeatureSettings::sources_t feature_sources{ };
		feature_sources.m_context = this;
		feature_sources.m_apply   = []( void* context, feature_t which, int value ) {
            auto& client                                             = *static_cast< Client* >( context );
            client.m_features[ static_cast< std::size_t >( which ) ] = value;
            // a performance row set by hand ends what switching them all off remembered.
            if( performance_row( static_cast< std::size_t >( which ) ) )
                client.m_fixes.forget_saved_performance( );
            // during start-up, startup( ) applies them all at the end.
            if( client.m_started )
                client.apply_enabled_state( );
		};
		feature_sources.m_available = []( void* context, feature_t which ) {
			return static_cast< const Client* >( context )->feature_available( which );
		};
		feature_sources.m_reason = []( void* context, feature_t which ) {
			return settings::feature_reason( which, static_cast< const Client* >( context )->m_errors );
		};
		feature_sources.m_mode = []( void* context ) {
			return static_cast< const Client* >( context )->m_mode;
		};
		feature_sources.m_set_performance = []( void* context, bool on ) {
			auto& client = *static_cast< Client* >( context );
			if( client.m_fixes.installed( ) )
				client.m_fixes.set_performance( on );
		};
		require( m_feature_settings.install( m_config, feature_sources ), "feature settings: the config refused a feature row's setting" );
		m_settings.set_row_state( &settings::FeatureSettings::row_state, &m_feature_settings );
		require( m_store.open( m_user_data.c_str( ) ), "run history unavailable" );
		// one session per client start: the menu's "This session" and the
		// chambers' session attempts and best count from here.
		if( m_store.opened( ) )
			m_store.begin_session( unix_time( ) );

		// a damaged history file was moved aside and a fresh one started.
		std::string moved_to;
		if( last_store_recovery( moved_to ) )
			m_errors.emplace_back( "run history was damaged and moved to " + moved_to + "; a new one was started" );

		// the UI draws through the game's D3D9 device once it exists; the
		// documents live next to the core in ui/. whether the renderer chain
		// is right is only known later, so the hook reports that itself.
		const std::string ui_log = ( std::filesystem::u8path( m_user_data ) / "logs" / "ui.log" ).u8string( );
		m_ui_folder              = core_folder( ) + "/ui";
		require( m_render.install( m_ui_folder.c_str( ), ui_log.c_str( ) ), "UI unavailable: the render hook couldn't start" );

		// the engine bridge fires the game events and fills m_game_state. it
		// waits for the engine in the background, so which of its pieces
		// failed is only known later; it reports those itself.
		// the frame trace records on every frame the bridge sees, with or
		// without the performance fixes; p2sr_trace is the bridge's command.
		m_frame_metrics.reset( new( std::nothrow ) FrameMetrics{ } );
		require( m_frame_metrics != nullptr, "p2sr_trace unavailable: no memory for the frame trace" );
		m_engine.set_frame_trace(
		    m_frame_metrics.get( ),
		    []( void* client, bool enabled ) {
			    static_cast< Client* >( client )->trace( enabled );
		    },
		    this );
		// world drawing: the bridge projects its shapes into these lines every
		// frame and the UI draws them.
		m_screen_lines.reset( new( std::nothrow ) ScreenLines{ } );
		require( m_screen_lines != nullptr, "world drawing unavailable: no memory for its lines" );
		m_engine.set_screen_lines( m_screen_lines.get( ) );
		UiBackend::instance( ).set_screen_lines( m_screen_lines.get( ) );
		require( m_engine.install( m_events, m_game_state, &print_client_status, this ), "game events unavailable: the engine bridge couldn't start" );
		// p2sr_feature goes next to p2sr_status once the bridge reached the
		// console, on every OS and game, with or without the performance fixes.
		require( m_events.add_listener< frame_event_t >( &connect_console, this ), "p2sr_feature is missing: no room for its frame listener" );

		// the performance fixes install on the game thread at the first frame
		// (Fixes::start), so every performance row stays unavailable until
		// fixes_installed( ) fills them in from what actually installed.
		const Fixes::host_t fixes_host{
		    this,
		    []( Client& client ) {
			    client.fixes_installed( );
		    },
		    []( Client& client, const feature_values_t& values ) {
			    client.set_performance( values );
		    },
		    m_frame_metrics.get( ),
		    &m_load_hooks,
		};
		// on an OS without the fixes' signatures (Linux until #100) every
		// performance row just stays unavailable in p2sr_status.
		if( fixes_supported( ) )
			require( m_fixes.start( m_events, fixes_host ), "performance fixes couldn't start" );
		// automatic demos record through the bridge; the files stay in the
		// user data folder.
		const std::string demo_folder = ( std::filesystem::u8path( m_user_data ) / "demos" ).u8string( );
		m_demo_recorder.connect( &m_engine, demo_folder + "/recording" );
		demos::demos_sources_t demo_sources{ };
		demo_sources.m_events   = &m_events;
		demo_sources.m_store    = &m_store;
		demo_sources.m_recorder = &m_demo_recorder;
		demo_sources.m_folder   = demo_folder;
		demo_sources.m_keep     = demos::keep_setting( m_config );
		demo_sources.m_context  = this;
		demo_sources.m_counts   = []( void* context ) {
            return static_cast< const Client* >( context )->m_timer.counts( );
		};
		require( feature_t::auto_demos, m_demos.install( demo_sources ), "automatic demos unavailable: no demos folder" );
		// front-end trims; on an OS without their values the rows just stay
		// unavailable in p2sr_status.
		if( HideStockMenu::supported( ) )
			require( feature_t::hide_stock_menu, m_hide_stock_menu.install( m_events ), "hide_stock_menu couldn't start" );
		// the client's loading screen (#172) covers every load. the engine
		// says when a load starts, moves on and finishes through the load
		// hooks; frames don't run meanwhile. at the start the stock front
		// end stays hidden under the client's screen, or is shown so the
		// stock loading screen draws when the client's is off. the screen's
		// frame listener comes before the menu cursor's, so the frame that
		// closes it never shows the cursor.
		require_ui( feature_t::loading_screen, loading::LoadingScreen::document, []( Client& client ) {
			return client.m_loading.install( { &client.m_ui, &client.m_events,
			                                   []( void* context ) {
				                                   auto& client = *static_cast< Client* >( context );
				                                   client.m_hide_stock_menu.release_load( );
				                                   client.log_load( );
			                                   },
			                                   &client,
			                                   []( void* context ) {
				                                   return static_cast< Client* >( context )->m_render.present_ui( loading::present_interval_us );
			                                   } } );
		} );
		if( LoadHooks::supported( ) ) {
			const load_listener_t load_listener{
			    []( void* context, const char* level, bool local_server ) {
				    auto&      client = *static_cast< Client* >( context );
				    const bool hidden = client.m_hide_stock_menu.hiding( );
				    const bool shown  = client.m_loading.begin( level, local_server );
				    UiBackend::instance( ).trace_presents( shown ? loading::LoadingScreen::screen_id : nullptr );
				    client.m_render.set_load_presents( shown );
				    client.m_hide_stock_menu.load_started( shown );
				    console_print( "[p2sr] loading: %s started (%s server); the stock front end was %s; %s loading screen\n", level ? level : "(no name)", local_server ? "local" : "remote",
				                   hidden ? "hidden" : "shown", shown ? "the client's" : "the stock" );
			    },
			    []( void* context, std::int32_t stage ) {
				    static_cast< Client* >( context )->m_loading.progress( stage );
			    },
			    []( void* context ) {
				    auto& client = *static_cast< Client* >( context );
				    client.m_loading.finish( );
				    client.m_render.set_load_presents( false );
				    console_print( "[p2sr] loading: finished\n" );
			    },
			    this,
			};
			require( m_load_hooks.install( m_events ) && m_load_hooks.add_listener( load_listener ), "the load hooks couldn't start: the loading screen and load_progress_fps are off" );
		}
		// the game's own challenge mode stats popups never show (#167); found
		// out on the game thread: without the commands the row goes off, and
		// p2sr_status says why.
		HideCmPopup::sources_t popup_sources{ };
		popup_sources.m_events  = &m_events;
		popup_sources.m_context = this;
		popup_sources.m_cvar    = []( void* context ) {
            return static_cast< Client* >( context )->m_engine.cvar( );
		};
		popup_sources.m_failed = []( void* context, const char* why ) {
			auto& client                                                                 = *static_cast< Client* >( context );
			client.m_available[ static_cast< std::size_t >( feature_t::hide_cm_popup ) ] = false;
			client.m_errors.emplace_back( std::string{ "hide_cm_popup unavailable: " } + why );
			client.apply_enabled_state( );
		};
		require( feature_t::hide_cm_popup, m_hide_cm_popup.install( popup_sources ), "hide_cm_popup couldn't start" );
		// a `map` from a challenge mode session runs as `disconnect; map` (#158).
		MapFromChallenge::sources_t map_sources{ };
		map_sources.m_events  = &m_events;
		map_sources.m_state   = &m_game_state;
		map_sources.m_context = this;
		map_sources.m_cvar    = []( void* context ) {
            return static_cast< Client* >( context )->m_engine.cvar( );
		};
		map_sources.m_run = []( void* context, const char* command ) {
			return static_cast< Client* >( context )->run_command( command );
		};
		map_sources.m_failed = []( void* context, const char* why ) {
			static_cast< Client* >( context )->m_errors.emplace_back( std::string{ "map from challenge mode: " } + why );
		};
		require( m_map_from_challenge.install( map_sources ), "map from challenge mode couldn't start" );
		// the OS cursor shows while a client screen is open (#177); without
		// it the game's own input context hides it at the menu. a load keeps
		// the game's cursor: the loading screen takes no clicks.
		if( MenuCursor::supported( ) )
			require( m_menu_cursor.install(
			             m_events,
			             []( void* context ) {
				             return UiBackend::instance( ).wants_input( ) && !static_cast< Client* >( context )->m_loading.covering( );
			             },
			             this ),
			         "menu cursor couldn't start" );

		// this session's attempt stats count the timer's attempts as they
		// end; they listen before the timer so they still see each one.
		require( m_attempts.install( { &m_events, &m_timer } ), "session attempt stats unavailable: no room for their event listeners" );

		// the challenge mode timer follows the bridge's cm_timer events and
		// records each attempt with its splits in the store. its splits
		// compare against what timer_compare picks; a board run (the WR or
		// the run chosen on the Board tab, #304) comes from what the boards
		// (installed later) know when an attempt starts, and again whenever
		// its splits or path arrive (#356).
		timer::timer_sources_t timer_sources{ &m_events, &m_store, nullptr };
		timer_sources.m_config    = &m_config;
		timer_sources.m_board_run = []( void* context, const char* map, timer::comparison_t comparison, timer::board_run_t& run ) {
			return static_cast< Client* >( context )->m_boards.board_run( map, comparison, run );
		};
		timer_sources.m_board_revision = []( void* context ) {
			return static_cast< Client* >( context )->m_boards.runs_revision( );
		};
		// an attempt counts only while run mode's badge is legal (#326);
		// without run mode nothing vouches for it.
		timer_sources.m_not_legal = []( void* context ) {
			const run_mode::RunMode& run_mode = static_cast< const Client* >( context )->m_run_mode;
			return run_mode.installed( ) ? run_mode::counting_reasons( run_mode.badge( ).m_reasons ) : 1u << static_cast< std::uint32_t >( run_mode::reason_t::game_unknown );
		};
		timer_sources.m_context = this;
		require( feature_t::cm_timer, m_timer.install( timer_sources ), "cm_timer couldn't start: no room for its event listeners" );

		// the game's own leaderboard upload runs only for a finish that
		// counts, and never in test mode (#326). not a row: it can't be
		// switched off. found out on the game thread: when the upload can't
		// be guarded, p2sr_status and the run-finished panel say so.
		LeaderboardGuard::sources_t guard_sources{ };
		guard_sources.m_events  = &m_events;
		guard_sources.m_context = this;
		guard_sources.m_allowed = []( void* context, const char*& why ) {
			const Client& client = *static_cast< const Client* >( context );
			return cm::may_upload( client.upload_check( ), why );
		};
		guard_sources.m_failed = []( void* context, const char* why ) {
			static_cast< Client* >( context )->m_errors.emplace_back( std::string{ "leaderboard guard: " } + why );
		};
		// on an OS without its signature (Linux until #342) it stays off,
		// which p2sr_status and the panel already say.
		if( LeaderboardGuard::supported( ) )
			m_leaderboard_guard.install( guard_sources );
		// gameplay hotkeys act only in a map with the console closed; the UI
		// hands over the keys no open screen took.
		require( m_hotkeys.install(
		             m_config,
		             []( void* context ) {
			             const Client& client = *static_cast< const Client* >( context );
			             return client.m_game_state.m_map[ 0 ] && !client.m_game_state.m_loading && !client.m_engine.console_visible( );
		             },
		             this ),
		         "gameplay hotkeys unavailable: no room for their settings listener" );
		UiBackend::instance( ).set_key_listener( &hotkeys::Hotkeys::on_ui_key, &m_hotkeys );
		// the restart key and command always work; the row switches auto-restart.
		// it listens after the timer, so the timer has loaded the PB at a start.
		const restart::restart_sources_t restart_sources{
		    &m_events,
		    &m_config,
		    &m_timer,
		    &m_hotkeys,
		    &m_game_state,
		    []( void* client, const char* command ) {
			    return static_cast< Client* >( client )->run_command( command );
		    },
		    this,
		    &console_print_line,
		    nullptr,
		};
		require( feature_t::auto_restart, m_restart.install( restart_sources ), "restart unavailable: its settings or listeners couldn't be added" );

		// the practice tools (3.6): each checks its row and run mode when used,
		// so nothing here depends on the mode at start.
		practice::practice_sources_t tool_sources{ };
		tool_sources.m_events    = &m_events;
		tool_sources.m_config    = &m_config;
		tool_sources.m_hotkeys   = &m_hotkeys;
		tool_sources.m_state     = &m_game_state;
		tool_sources.m_user_data = m_user_data.c_str( );
		// savestates (#208): the game's own save and load, which the engine
		// bridge keeps in this folder (install_savestates, at the first frame).
		std::error_code savestate_error;
		m_savestate_folder = ( std::filesystem::u8path( m_user_data ) / "savestates" ).u8string( );
		std::filesystem::create_directories( std::filesystem::u8path( m_savestate_folder ), savestate_error );
		const bool savestate_folder = std::filesystem::is_directory( std::filesystem::u8path( m_savestate_folder ), savestate_error );
		tool_sources.m_savestates   = m_savestate_folder.c_str( );
		tool_sources.m_context      = this;
		tool_sources.m_run          = []( void* client, const char* command ) {
            return static_cast< Client* >( client )->run_command( command );
		};
		tool_sources.m_teleport = []( void* client, const vector_t* position, const vector_t* angles, const vector_t* velocity ) {
			return static_cast< Client* >( client )->m_engine.teleport( 0, position, angles, velocity );
		};
		tool_sources.m_cvar = []( void* client, const char* name, float& value ) {
			const con_var_t* variable = static_cast< Client* >( client )->m_engine.find_variable( name );
			if( variable )
				value = variable->value_float( );
			return variable != nullptr;
		};
		tool_sources.m_toast = []( void* client, const char* text ) {
			static_cast< Client* >( client )->m_ui.toast( text, toast_t::success );
		};
		tool_sources.m_mode = []( void* client ) {
			return static_cast< Client* >( client )->m_mode;
		};
		tool_sources.m_row = []( void* client, feature_t row ) {
			const auto&       self  = *static_cast< Client* >( client );
			const std::size_t index = static_cast< std::size_t >( row );
			return index < feature_count && self.m_features[ index ] != 0 && self.m_available[ index ];
		};
		const bool practice_ready = m_practice_tools.install( tool_sources );
		for( const feature_t row : { feature_t::teleports, feature_t::noclip, feature_t::timescale, feature_t::segment_loops } )
			m_available[ static_cast< std::size_t >( row ) ] = practice_ready;
		require( practice_ready, "practice tools unavailable: their key settings or listeners couldn't be added" );
		// the redirect itself goes in at the first frame (install_savestates),
		// which takes the row away again on an OS without its slots; until
		// then nothing can be saved anyway.
		require( feature_t::savestates, practice_ready && savestate_folder,
		         !practice_ready ? "savestates unavailable: the practice tools couldn't start" : "savestates unavailable: <user data>/savestates couldn't be made" );

		// split triggers split that timer. a map's set is read when the map
		// loads: the user's file, else the base set (docs/triggers.md).
		const bool timer_ready = feature_available( feature_t::cm_timer );
		require( feature_t::triggers, timer_ready && m_triggers.install( m_events, triggers::timer_listener( m_timer ) ),
		         timer_ready ? "triggers couldn't start: no room for their event listeners" : "triggers unavailable: they split the CM timer, which couldn't start" );
		// the ghost listens after the timer, so the timer has judged the
		// attempt when the ghost sees it end. it draws into the world while an
		// attempt races it: the run the splits compare against, from the
		// boards' demo of it unless it is the local PB (#360, #371; the boards
		// install later, before any frame).
		ghost::ghost_sources_t ghost_sources{ &m_events, &m_timer, m_user_data.c_str( ), m_screen_lines ? &m_engine.world_draw( ) : nullptr };
		ghost_sources.m_run_demo = []( void* context, const char* map, timer::comparison_t comparison, char* path, std::size_t size ) {
			switch( static_cast< Client* >( context )->m_boards.run_demo( map, comparison, path, size ) ) {
			case boards::run_status_t::ready:
				return ghost::demo_state_t::ready;
			case boards::run_status_t::downloading:
				return ghost::demo_state_t::downloading;
			case boards::run_status_t::no_demo:
				return ghost::demo_state_t::no_demo;
			case boards::run_status_t::unknown:
				return ghost::demo_state_t::unknown;
			default:
				return ghost::demo_state_t::failed;
			}
		};
		ghost_sources.m_board_revision = []( void* context ) {
			return static_cast< Client* >( context )->m_boards.runs_revision( );
		};
		ghost_sources.m_context = this;
		require( feature_t::pb_ghost, timer_ready && m_ghost.install( ghost_sources ),
		         timer_ready ? "pb_ghost couldn't start: no memory for its buffers or no room for its listeners" : "pb_ghost unavailable: it needs the CM timer, which couldn't start" );
		// the coop link (#104): with a partner on the client too, both show
		// the host's timer. it follows the CM timer and talks through the
		// engine bridge's coop channel (#103), whose lines it takes as a guest.
		coop::link_sources_t link_sources{ };
		link_sources.m_events  = &m_events;
		link_sources.m_timer   = &m_timer;
		link_sources.m_context = this;
		link_sources.m_role    = []( void* context ) {
            return static_cast< Client* >( context )->m_game_state.m_coop_role;
		};
		link_sources.m_partner = []( void* context ) {
			return static_cast< Client* >( context )->m_engine.coop_partner( );
		};
		link_sources.m_send = []( void* context, const char* line ) {
			return static_cast< Client* >( context )->m_engine.send_coop_sync( line );
		};
		link_sources.m_set_setting = []( void* context, const char* name, const char* value ) {
			return static_cast< Client* >( context )->m_engine.set_coop_setting( name, value );
		};
		link_sources.m_partner_setting = []( void* context, const char* name ) {
			return static_cast< Client* >( context )->m_engine.coop_partner_setting( name );
		};
		// coop fullgame runs too (#237); the timer refuses to follow until it is installed below.
		link_sources.m_fullgame = &m_fullgame;
		require( feature_t::coop_link, timer_ready && m_coop_link.install( link_sources ),
		         timer_ready ? "coop_link couldn't start: no room for its event listeners" : "coop_link unavailable: it shares the CM timer, which couldn't start" );
		if( feature_available( feature_t::coop_link ) )
			m_engine.set_coop_sync_listener( &coop::Link::sync_listener, &m_coop_link );
		require( m_events.add_listener< map_loaded_event_t >(
		             []( void* client, const map_loaded_event_t& event ) {
			             static_cast< Client* >( client )->map_loaded( event.m_map );
		             },
		             this ),
		         "map loads go unheard: no trigger set loads" );
		// the shipped base sets are copied into user data on a worker; user/ is never touched.
		// then, unless the setting is off, newer upstream sets are fetched online once a day.
		const triggers::base_update_options_t update{ nullptr, nullptr, user_agent( ), unix_time( ), nullptr };
		m_base_triggers.start( ( core_folder( ) + "/triggers/base" ).c_str( ), m_user_data.c_str( ), triggers::base_updates_enabled( m_config ) ? &update : nullptr );
		require( m_events.add_listener< level_start_event_t >(
		             []( void* client, const level_start_event_t& event ) {
			             static_cast< Client* >( client )->level_started( event.m_map );
		             },
		             this ),
		         "level starts go unheard: the main menu's Continue loads its chamber outside challenge mode" );

		// the fullgame timer is the autosplitter row: its category's rules
		// start and end a run across maps, and it splits on map changes.
		// load_removal is how it counts the time between maps.
		require( feature_t::autosplitter, m_fullgame.install( { &m_events, &m_store, &m_config, nullptr } ), "autosplitter couldn't start: no room for its event listeners" );
		require( feature_t::load_removal, feature_available( feature_t::autosplitter ), "load_removal unavailable: the fullgame timer couldn't start" );

		// the HUD draws the timer, speed, inputs and run status over gameplay.
		require_ui( feature_t::hud, hud_document, []( Client& client ) {
			hud::hud_sources_t sources{ };
			sources.m_ui       = &client.m_ui;
			sources.m_config   = &client.m_config;
			sources.m_events   = &client.m_events;
			sources.m_store    = &client.m_store;
			sources.m_timer    = client.feature_available( feature_t::cm_timer ) ? &client.m_timer : nullptr;
			sources.m_attempts = &client.m_attempts;
			sources.m_link     = client.feature_available( feature_t::coop_link ) ? &client.m_coop_link : nullptr;
			sources.m_triggers = &client.m_triggers;
			return client.m_hud.install( sources );
		} );

		// the fullgame timer's own HUD element joins the HUD's registry.
		if( feature_available( feature_t::hud ) && feature_available( feature_t::autosplitter ) )
			require( m_fullgame_hud.install( m_ui, m_events, m_hud.registry( ), m_fullgame ), "the fullgame HUD element couldn't start: the UI refused its document or data" );

		// the settings screen lists every setting the features above added;
		// each edit saves config.ini.
		require_ui( feature_t::settings_screen, settings::SettingsScreen::document, []( Client& client ) {
			return client.m_settings.install( );
		} );

		// the HUD layout editor moves the HUD's elements, mods' included;
		// Settings' HUD section, the pause menu and p2sr_hud_edit open it.
		if( feature_available( feature_t::hud ) ) {
			require( m_hud_editor.install( { &m_ui, &m_config, &m_events, &m_hud } ), "the HUD layout editor couldn't start: the UI refused its document or data" );
			m_settings.set_hud_layout(
			    []( void* context ) {
				    return static_cast< Client* >( context )->open_hud_editor( );
			    },
			    this );
		}

		// the boards: the leaderboard's worker starts here but asks nothing
		// until a screen wants a board (the CM browser, when it shows a
		// chamber; the menu only reads the cache). a board run's demo plays
		// through the CM browser's watch flow, a video opens in the browser.
		m_demo_folder = demo_folder;
		boards::boards_sources_t boards_sources{ };
		boards_sources.m_leaderboard = &m_leaderboard;
		boards_sources.m_events      = &m_events;
		boards_sources.m_config      = &m_config;
		boards_sources.m_actions     = { []( void* context, const char* path, const char* title ) {
                                        return static_cast< Client* >( context )->m_cm_watch.play( path, title );
                                    },
		                                 []( void*, const char* url ) {
                                         return os::open_url( url );
                                     },
		                                 this };
		boards_sources.m_store       = &m_store;
		boards_sources.m_user_data   = m_user_data.c_str( );
		require( feature_t::leaderboards, m_leaderboard.install( m_config, m_store, m_user_data.c_str( ) ) && m_boards.install( boards_sources ),
		         "leaderboards unavailable: the board worker couldn't start or no room for its frame listener" );
		// "you" on the boards is the Steam ID the game runs as, known once a map loads.
		require( m_events.add_listener< level_start_event_t >(
		             []( void* client, const level_start_event_t& ) {
			             auto& self = *static_cast< Client* >( client );
			             self.m_boards.set_steam_id( self.m_engine.local_steam_id( ) );
		             },
		             this ),
		         "level starts go unheard: the boards don't know your Steam ID" );

		// the main menu shows whenever the game is at its own menu (#16 stops
		// the game drawing that one). what it asks of the game goes through
		// the engine bridge.
		require_ui( feature_t::main_menu, menu::MenuScreen::document, []( Client& client ) {
			menu::menu_actions_t actions{ };
			actions.m_context = &client;
			// Continue starts the chamber in challenge mode.
			actions.m_resume = []( void* context, const char* map ) {
				return static_cast< Client* >( context )->start_map( map, true );
			};
			actions.m_open = []( void* context, const char* screen ) {
				auto& client = *static_cast< Client* >( context );
				if( std::strcmp( screen, settings::SettingsScreen::screen_id ) == 0 )
					return client.feature_active( feature_t::settings_screen ) && client.m_settings.open( );
				if( std::strcmp( screen, cm::CmScreen::screen_id ) == 0 )
					return client.m_cm.open( );
				if( std::strcmp( screen, fullgame::FullgameScreen::screen_id ) == 0 )
					return client.m_fullgame_menu.open( );
				if( std::strcmp( screen, practice::PracticeScreen::screen_id ) == 0 )
					return client.m_practice.open( );
				if( std::strcmp( screen, demos::DemosScreen::screen_id ) == 0 )
					return client.m_demos_screen.open( );
				if( std::strcmp( screen, coop_lobby::CoopLobbyScreen::screen_id ) == 0 )
					return client.feature_active( feature_t::coop_lobby ) && client.m_coop_lobby.open( );

				return false;
			};
			actions.m_set_mode = []( void* context, run_mode_t mode ) {
				static_cast< Client* >( context )->set_mode( mode );
			};
			actions.m_quit = []( void* context ) {
				static_cast< Client* >( context )->m_engine.run_command( "quit" );
			};
			// Continue's WR and gap: what the boards know, else their cache.
			actions.m_world_record = []( void* context, const char* map, std::int32_t& ticks ) {
				cm::board_entry_t entry{ no_time, 0 };
				if( !static_cast< Client* >( context )->m_boards.peek( map, entry ) )
					return false;

				ticks = entry.m_world_record_ticks;
				return true;
			};
			actions.m_board_revision = []( void* context ) {
				return static_cast< Client* >( context )->m_boards.revision( );
			};

			menu::MenuScreen::sources_t sources{ };
			sources.m_ui      = &client.m_ui;
			sources.m_store   = &client.m_store;
			sources.m_config  = &client.m_config;
			sources.m_events  = &client.m_events;
			sources.m_actions = actions;
			return client.m_menu.install( sources );
		} );

		// the challenge mode browser opens from the menu and follows its row.
		// Play starts the chamber the way Continue does; Practice switches
		// the mode first, visibly. the boards fill WR, gap, rank and the
		// Board tab; Watch PB demo and a board run's Watch play through the
		// browser's watch flow, which opens the browser again at the end.
		if( feature_available( feature_t::main_menu ) ) {
			m_cm_watch.install( { &m_events,
			                      []( void* context, const char* path, const char* title ) {
				                      return static_cast< Client* >( context )->play_demo( path, title );
			                      },
			                      []( void* context ) {
				                      static_cast< Client* >( context )->m_cm.open( );
			                      },
			                      this } );
			// the controls show over any demo; the inputs element steps aside.
			boards::PlaybackControls::sources_t playback_sources{ };
			playback_sources.m_ui      = &m_ui;
			playback_sources.m_events  = &m_events;
			playback_sources.m_hud     = feature_available( feature_t::hud ) ? &m_hud.registry( ) : nullptr;
			playback_sources.m_context = this;
			playback_sources.m_command = []( void* context, const char* command ) {
				return static_cast< Client* >( context )->m_engine.run_command( command );
			};
			require( m_playback.install( playback_sources ), "the playback controls couldn't start: the UI refused their document or data" );

			cm::cm_actions_t cm_actions{ };
			cm_actions.m_context = this;
			cm_actions.m_play    = []( void* context, const char* map ) {
                return static_cast< Client* >( context )->start_map( map, true );
			};
			cm_actions.m_practice = []( void* context, const char* map ) {
				auto& client = *static_cast< Client* >( context );
				client.set_mode( run_mode_t::practice );
				return client.start_map( map, true );
			};
			cm_actions.m_partner = []( void* context ) {
				const auto& client = *static_cast< const Client* >( context );
				return cm::coop_partner_ready( client.m_game_state.m_coop_role, client.m_engine.coop_partner( ) );
			};
			// without a partner, the coop lobby hosts the chamber; the map
			// starts from there, as a coop session (#143).
			cm_actions.m_coop_lobby = []( void* context, const char* map, bool practice ) {
				auto& client = *static_cast< Client* >( context );
				if( !client.feature_active( feature_t::coop_lobby ) || !client.m_coop_lobby.open( map ) )
					return false;
				if( practice )
					client.set_mode( run_mode_t::practice );
				return true;
			};
			cm_actions.m_feature = []( void* context, feature_t which, bool& available ) {
				const auto& client = *static_cast< const Client* >( context );
				available          = client.feature_available( which );
				return client.feature( which );
			};
			cm_actions.m_set_feature = []( void* context, feature_t which, int value ) {
				return static_cast< Client* >( context )->set_feature( which, value );
			};
			// the newest PB demo of the chamber in the demo index.
			cm_actions.m_watch = []( void* context, const char* map ) {
				auto&                 client = *static_cast< Client* >( context );
				std::vector< demo_t > found( 64 );
				const std::size_t     count = client.m_store.demos( map, found.data( ), found.size( ) );
				for( std::size_t index = 0; index < count; ++index ) {
					const demo_t& demo = found[ index ];
					if( !demo.m_pb )
						continue;

					char            time[ 24 ];
					char            title[ 128 ];
					const cm_map_t* chamber = find_cm_map( map );
					timer::format_time( demo.m_ticks, time, sizeof( time ) );
					std::snprintf( title, sizeof( title ), "%s \xC2\xB7 your PB \xC2\xB7 %s", chamber ? chamber->m_name : map, time );
					return client.m_cm_watch.play( ( client.m_demo_folder + "/" + demo.m_file ).c_str( ), title );
				}

				return false;
			};
			cm_actions.m_board = []( void* context, const char* map, cm::board_entry_t& entry ) {
				return static_cast< Client* >( context )->m_boards.lookup( map, entry );
			};
			cm_actions.m_board_panel = []( void* context, const char* map, boards::board_panel_t& panel ) {
				Client& client = *static_cast< Client* >( context );
				client.m_boards.panel( map, panel, client.m_timer.comparison( ) );
			};
			// a board run becomes what the timer's splits compare against.
			cm_actions.m_compare_run = []( void* context, const char* map, std::int32_t row ) {
				Client& client = *static_cast< Client* >( context );
				if( !client.m_boards.compare( map, row ) )
					return false;

				client.m_timer.set_comparison( timer::comparison_t::board_run );
				return true;
			};
			cm_actions.m_watch_run = []( void* context, const char* map, std::int32_t row ) {
				return static_cast< Client* >( context )->m_boards.watch( map, row );
			};
			cm_actions.m_watch_video = []( void* context, const char* map, std::int32_t row ) {
				return static_cast< Client* >( context )->m_boards.watch_video( map, row );
			};
			cm_actions.m_cancel_download = []( void* context ) {
				static_cast< Client* >( context )->m_boards.cancel_download( );
			};
			cm_actions.m_board_revision = []( void* context ) {
				return static_cast< Client* >( context )->m_boards.revision( );
			};
			cm_actions.m_board_history = []( void* context, const char* map, cm::pb_record_t* records, std::size_t capacity ) {
				return static_cast< Client* >( context )->m_boards.history( map, records, capacity );
			};
			// without the boards the browser keeps its own panel only.
			if( !feature_available( feature_t::leaderboards ) ) {
				cm_actions.m_board_panel = nullptr;
				cm_actions.m_compare_run = nullptr;
			}

			cm::CmScreen::sources_t cm_sources{ };
			cm_sources.m_ui       = &m_ui;
			cm_sources.m_store    = &m_store;
			cm_sources.m_config   = &m_config;
			cm_sources.m_events   = &m_events;
			cm_sources.m_attempts = &m_attempts;
			cm_sources.m_actions  = cm_actions;
			require( m_cm.install( cm_sources ), "the challenge mode browser couldn't start: the UI refused its document or data" );

			// the run-finished panel (#326) replaces the stock scoreboard,
			// which hide_cm_popup keeps closed: it opens at each challenge
			// mode finish while that row is active (finish_opened).
			cm::finish_actions_t finish_actions{ };
			finish_actions.m_context = this;
			finish_actions.m_restart = []( void* context ) {
				return static_cast< Client* >( context )->m_restart.request( );
			};
			finish_actions.m_next = []( void* context, const char* map ) {
				return static_cast< Client* >( context )->m_cm.play_map( map );
			};
			finish_actions.m_leave = []( void* context ) {
				return static_cast< Client* >( context )->run_command( "disconnect" );
			};
			finish_actions.m_browser = []( void* context ) {
				return static_cast< Client* >( context )->m_cm.open( );
			};
			// the attempt's demo, filed at the finish (#350), through the
			// browser's watch flow, which opens the browser again at the end.
			finish_actions.m_watch = []( void* context, const char* map ) {
				auto&             client = *static_cast< Client* >( context );
				const std::string path   = client.m_demos.finished_demo( );
				if( path.empty( ) )
					return false;

				// its move into the demos folder lands first.
				client.m_demos.flush( );
				char            time[ 16 ];
				char            title[ 128 ];
				const cm_map_t* chamber = find_cm_map( map );
				timer::format_time( client.m_timer.ticks( ), time, sizeof( time ), client.m_timer.interval_per_tick( ) );
				std::snprintf( title, sizeof( title ), "%s \xC2\xB7 this run \xC2\xB7 %s", chamber ? chamber->m_name : map, time );
				const bool played = client.m_cm_watch.play( path.c_str( ), title );
				console_print( "[p2sr] run finished: watch demo %s: %s\n", played ? "plays" : "couldn't play", path.c_str( ) );
				return played;
			};
			// the stock scoreboard pauses the game: its leaderboard_open runs
			// gameui_activate, and the GameUI's activation sends setpause
			// nomsg (docs/re/frontend.md). the panel does the same, and the
			// pause takeover keeps any menu from opening over it; without the
			// takeover the stock in-game menu would, so the game runs on.
			// gameui_hide, the stock Resume, ends it after Restart, Watch
			// demo and Esc; Next and Back leave the map, which ends it.
			finish_actions.m_pause = []( void* context ) {
				auto& client = *static_cast< Client* >( context );
				return client.m_pause_takeover.hooked( ) && client.run_command( "gameui_activate" );
			};
			finish_actions.m_resume = []( void* context ) {
				static_cast< Client* >( context )->run_command( "gameui_hide" );
			};
			finish_actions.m_paused = []( void* context ) {
				return static_cast< const Client* >( context )->m_pause_takeover.game_ui_visible( );
			};
			require( m_cm_finish.install( { &m_ui, &m_events, finish_actions } ) &&
			             m_events.add_listener< timer_finish_event_t >(
			                 []( void* context, const timer_finish_event_t& event ) {
				                 if( event.m_timer == timer_kind_t::challenge_mode )
					                 static_cast< Client* >( context )->finish_opened( );
			                 },
			                 this ),
			         "the run-finished panel couldn't start: the UI refused its document or data" );

			// the Fullgame and Practice screens follow the menu's row too. New
			// game loads the category's first map, out of challenge mode, so
			// the fullgame timer's start rule fires; Chapter select and
			// Practice switch to practice mode first. Continue loads the
			// game's newest save; the save folder is only read.
			fullgame::FullgameScreen::sources_t fullgame_sources{ };
			fullgame_sources.m_ui      = &m_ui;
			fullgame_sources.m_store   = &m_store;
			fullgame_sources.m_config  = &m_config;
			fullgame_sources.m_events  = &m_events;
			m_saves_folder             = folder_of( os::executable_path( ) ) + "/portal2/SAVE";
			fullgame_sources.m_saves   = m_saves_folder.c_str( );
			fullgame_sources.m_actions = { []( void* context, const char* map, bool practice ) {
				                              auto& client = *static_cast< Client* >( context );
				                              if( practice )
					                              client.set_mode( run_mode_t::practice );
				                              return client.start_map( map, false );
			                              },
			                               []( void* context, const char* save ) {
				                               char command[ 96 ];
				                               std::snprintf( command, sizeof( command ), "load %s", save );
				                               return static_cast< Client* >( context )->m_engine.run_command( command );
			                               },
			                               this };
			require( m_fullgame_menu.install( fullgame_sources ), "the Fullgame screen couldn't start: the UI refused its document or data" );

			practice::PracticeScreen::sources_t practice_sources{ };
			practice_sources.m_ui      = &m_ui;
			practice_sources.m_config  = &m_config;
			practice_sources.m_events  = &m_events;
			practice_sources.m_actions = { []( void* context, const char* map ) {
				                              auto& client = *static_cast< Client* >( context );
				                              client.set_mode( run_mode_t::practice );
				                              return client.start_map( map, false );
			                              },
			                               this };
			require( m_practice.install( practice_sources ), "the Practice screen couldn't start: the UI refused its document or data" );

			// the Demos screen lists the demo index; Play goes through the
			// bridge's play_demo (an absolute path into user data) with the
			// playback controls, Delete through Demos, which forgets the row
			// and removes the file on its worker, and Open folder through the
			// system's file manager.
			demos::DemosScreen::sources_t demos_sources{ };
			demos_sources.m_ui      = &m_ui;
			demos_sources.m_store   = &m_store;
			demos_sources.m_events  = &m_events;
			demos_sources.m_folder  = demo_folder.c_str( );
			demos_sources.m_actions = { []( void* context, const char* path, const char* title ) {
				                           return static_cast< Client* >( context )->play_demo( path, title );
			                           },
			                            []( void* context, const char* file ) {
				                            return static_cast< Client* >( context )->m_demos.delete_demo( file );
			                            },
			                            []( void*, const char* folder ) {
				                            return os::open_folder( folder );
			                            },
			                            this };
			require( m_demos_screen.install( demos_sources ), "the Demos screen couldn't start: the UI refused its document or data" );
		}

		// mods start last, so they see every client setting and HUD element
		// already in place. a mod that fails is listed in p2sr_status and on
		// the Mods page and turns no client feature off; -p2sr_safe loads
		// none. mod commands and cvars wait for the engine's console (#91).
		mods::mod_services_t mod_services{ };
		mod_services.m_events    = &m_events;
		mod_services.m_config    = &m_config;
		mod_services.m_store     = m_store.opened( ) ? &m_store : nullptr;
		mod_services.m_ui        = &m_ui;
		mod_services.m_state     = &m_game_state;
		mod_services.m_user_data = m_user_data.c_str( );
		mod_services.m_mode      = m_mode;
		mod_services.m_safe_mode = m_safe_mode;
		mod_services.m_hud       = feature_available( feature_t::hud ) ? &m_hud.registry( ) : nullptr;
		mod_services.m_log       = &console_print_line;
		// timer_ticks reads the timers that started.
		mod_services.m_cm_timer       = feature_available( feature_t::cm_timer ) ? &m_timer : nullptr;
		mod_services.m_fullgame_timer = feature_available( feature_t::autosplitter ) ? &m_fullgame : nullptr;
		// first-party mods (the LiveSplit bridge) ship in the client's own mods/ folder.
		static const std::string client_folder = core_folder( );
		mod_services.m_client_folder           = client_folder.c_str( );
		require( m_mods.start( mod_services ), "mods unavailable: the loader couldn't start" );
		for( const mods::mod_status_t& mod : m_mods.status( ) ) {
			if( mods::mod_state( mod ) == mods::mod_state_t::failed ) {
				m_ui.toast( "A mod couldn't load; Settings > Mods says why", toast_t::warning );
				break;
			}
		}

		// the game's options join the settings screen's navigation, before
		// the Mods page. values are the game's cvars and binds, read when a
		// page opens and changed through console commands, as the stock menu
		// does; the game writes its config itself.
		if( feature_available( feature_t::settings_screen ) ) {
			game_options::sources_t options{ };
			options.m_variable = []( void* context, const char* name, float& value ) {
				const con_var_t* variable = static_cast< Client* >( context )->m_engine.find_variable( name );
				if( !variable )
					return false;

				value = variable->value_float( );
				return true;
			};
			options.m_command = []( void* context, const char* command ) {
				return static_cast< Client* >( context )->m_engine.run_command( command );
			};
			// the material system's video mode; without it (p2sr_status says
			// why) the screen size, with the display mode unknown.
			options.m_video_mode = []( void* context, game_options::video_mode_t& mode ) {
				const EngineBridge& engine = static_cast< Client* >( context )->m_engine;
				bool                windowed{ };
				bool                borderless{ };
				if( engine.video_mode( mode.m_width, mode.m_height, windowed, borderless ) ) {
					mode.m_display = game_options::display_mode_t::fullscreen;
					if( windowed )
						mode.m_display = borderless ? game_options::display_mode_t::borderless : game_options::display_mode_t::windowed;
					return true;
				}

				view_matrix_t matrix{ };
				float         width{ };
				float         height{ };
				if( !engine.view( matrix, width, height ) )
					return false;

				mode = { static_cast< std::int32_t >( width ), static_cast< std::int32_t >( height ), game_options::display_mode_t::unknown };
				return true;
			};
			options.m_binding = []( void* context, std::int32_t code ) {
				return static_cast< Client* >( context )->m_engine.key_binding( code );
			};
			options.m_context = this;
			require( m_game_options.install( options, m_ui, m_settings ), "the game options pages couldn't start: the UI refused their document or data" );
		}

		// the Mods page joins the settings screen's navigation.
		if( feature_available( feature_t::settings_screen ) ) {
			const std::string    mods_folder = m_user_data + "/mods";
			mods::mods_sources_t mods_sources{ };
			mods_sources.m_ui        = &m_ui;
			mods_sources.m_config    = &m_config;
			mods_sources.m_events    = &m_events;
			mods_sources.m_settings  = &m_settings;
			mods_sources.m_folder    = mods_folder.c_str( );
			mods_sources.m_safe_mode = m_safe_mode;
			mods_sources.m_context   = &m_mods;
			mods_sources.m_status    = []( void* loader ) {
                return static_cast< const mods::ModLoader* >( loader )->status( );
			};
			require( m_mods_screen.install( mods_sources ), "the Mods page couldn't start: the UI refused its document or data" );
		}

		// the pause menu: Esc in a level opens it instead of the game's own,
		// after the game paused the stock way (frontend/pause_takeover.h).
		// Resume is the engine's gameui_hide, the stock unpause; Restart
		// resumes, then takes the restart key's path; Exit to menu leaves the
		// map, so the main menu shows. on an OS without the takeover's
		// signature the row just stays unavailable and the stock menu stays.
		if( PauseTakeover::supported( ) ) {
			require_ui( feature_t::pause_menu, pause::PauseScreen::document, []( Client& client ) {
				pause::pause_actions_t actions{ };
				actions.m_context = &client;
				actions.m_resume  = []( void* context ) {
                    return static_cast< Client* >( context )->run_command( "gameui_hide" );
				};
				actions.m_restart = []( void* context ) {
					auto& client = *static_cast< Client* >( context );
					return client.run_command( "gameui_hide" ) && client.m_restart.request( );
				};
				actions.m_settings = []( void* context ) {
					auto& client = *static_cast< Client* >( context );
					return client.feature_active( feature_t::settings_screen ) && client.m_settings.open( );
				};
				actions.m_exit = []( void* context ) {
					return static_cast< Client* >( context )->run_command( "disconnect" );
				};
				actions.m_quit = []( void* context ) {
					static_cast< Client* >( context )->run_command( "quit" );
				};
				actions.m_set_mode = []( void* context, run_mode_t mode ) {
					static_cast< Client* >( context )->set_mode( mode );
				};
				actions.m_paused = []( void* context ) {
					return static_cast< const Client* >( context )->m_pause_takeover.game_ui_visible( );
				};
				actions.m_hud_layout = []( void* context ) {
					return static_cast< Client* >( context )->open_hud_editor( );
				};
				if( !client.m_pause.install( { &client.m_ui, &client.m_events, &client.m_game_state, actions } ) )
					return false;

				PauseTakeover::sources_t takeover{ };
				takeover.m_events  = &client.m_events;
				takeover.m_context = &client;
				// the game's UI is up and paused; the client's menu opens only in a running map.
				takeover.m_open = []( void* context ) {
					auto&               client = *static_cast< Client* >( context );
					const game_state_t& state  = client.m_game_state;
					return client.feature_active( feature_t::pause_menu ) && state.m_map[ 0 ] && !state.m_loading && client.m_pause.open( );
				};
				// the run-finished panel paused the game the stock way: it stays the only thing over it.
				takeover.m_keep_closed = []( void* context ) {
					return static_cast< const Client* >( context )->m_cm_finish.holding( );
				};
				// found out on the game thread: the row goes off, and p2sr_status says why.
				takeover.m_failed = []( void* context, const char* why ) {
					auto& client                                                              = *static_cast< Client* >( context );
					client.m_available[ static_cast< std::size_t >( feature_t::pause_menu ) ] = false;
					client.m_errors.emplace_back( std::string{ "pause_menu unavailable: " } + why );
					client.apply_enabled_state( );
				};
				return client.m_pause_takeover.install( takeover );
			} );
		}

		// the coop lobby (#143): the CM browser's coop Play and Practice and a
		// friend's session joined from the Steam overlay open it. it drives
		// the game's own match session through frontend/match_lobby.h; on an
		// OS without its values, or when the game's interfaces aren't found,
		// the row stays unavailable and the stock coop flow stays.
		if( MatchLobby::supported( ) ) {
			require_ui( feature_t::coop_lobby, coop_lobby::CoopLobbyScreen::document, []( Client& client ) {
				coop_lobby::coop_lobby_actions_t actions{ };
				actions.m_context = &client;
				actions.m_state   = []( void* context ) -> const lobby_state_t* {
                    const MatchLobby& match = static_cast< Client* >( context )->m_match_lobby;
                    return match.connected( ) ? &match.state( ) : nullptr;
				};
				actions.m_host = []( void* context, const char* map ) {
					return static_cast< Client* >( context )->m_match_lobby.host( map );
				};
				actions.m_start = []( void* context ) {
					return static_cast< Client* >( context )->m_match_lobby.start( );
				};
				actions.m_leave = []( void* context ) {
					return static_cast< Client* >( context )->m_match_lobby.leave( );
				};
				actions.m_join = []( void* context, std::uint64_t id ) {
					return static_cast< Client* >( context )->m_match_lobby.join( id );
				};
				actions.m_invite_overlay = []( void* context ) {
					return static_cast< Client* >( context )->m_match_lobby.invite_overlay( );
				};
				actions.m_invite = []( void* context, std::uint64_t id ) {
					return static_cast< Client* >( context )->m_match_lobby.invite( id );
				};
				actions.m_friends = []( void* context, lobby_friend_t* out, std::size_t capacity ) {
					return static_cast< Client* >( context )->m_match_lobby.friends( out, capacity );
				};
				actions.m_invites = []( void* context, lobby_invite_t* out, std::size_t capacity ) {
					return static_cast< Client* >( context )->m_match_lobby.invites( out, capacity );
				};
				actions.m_avatar = []( void* context, std::uint64_t id, lobby_avatar_t& out ) {
					return static_cast< Client* >( context )->m_match_lobby.avatar( id, out );
				};
				actions.m_set_mode = []( void* context, run_mode_t mode ) {
					static_cast< Client* >( context )->set_mode( mode );
				};
				if( !client.m_coop_lobby.install( { &client.m_ui, &client.m_events, &client.m_game_state, actions } ) )
					return false;

				MatchLobby::sources_t sources{ };
				sources.m_events  = &client.m_events;
				sources.m_context = &client;
				sources.m_changed = []( void* context ) {
					static_cast< Client* >( context )->m_coop_lobby.changed( );
				};
				// found out on the game thread: the row goes off, and p2sr_status says why.
				sources.m_failed = []( void* context, const char* why ) {
					auto& client                                                              = *static_cast< Client* >( context );
					client.m_available[ static_cast< std::size_t >( feature_t::coop_lobby ) ] = false;
					client.m_errors.emplace_back( std::string{ "coop_lobby unavailable: " } + why );
					client.apply_enabled_state( );
				};
				sources.m_command = []( void* context, const char* command ) {
					return static_cast< Client* >( context )->m_engine.run_command( command );
				};
				return client.m_match_lobby.install( sources );
			} );
		}

		// the client's console (#276): the game's console output, captured
		// by the engine bridge, and the game's console underneath. the
		// console key opens it through the UI's shortcut listener over every
		// screen; the takeover sends showconsole, toggleconsole and -console
		// to it, so the game's panel never shows. without the capture it
		// doesn't open and the game's own console stays (p2sr_status says why).
		require_ui( feature_t::console, console::Console::document, []( Client& client ) {
			console::console_sources_t sources{ };
			sources.m_ui      = &client.m_ui;
			sources.m_events  = &client.m_events;
			sources.m_config  = &client.m_config;
			sources.m_context = &client;
			sources.m_log     = []( void* context ) {
                return static_cast< Client* >( context )->m_engine.console_log( );
			};
			sources.m_commands = []( void* context, console_command_visit_fn_t visit, void* visit_context ) {
				return static_cast< const Client* >( context )->m_engine.visit_console_commands( visit, visit_context );
			};
			sources.m_value = []( void* context, const char* name ) {
				return static_cast< const Client* >( context )->m_engine.console_variable( name );
			};
			sources.m_binding = []( void* context, std::int32_t code ) {
				return static_cast< const Client* >( context )->m_engine.key_binding( code );
			};
			// echoed the way the game's console echoes what is typed.
			sources.m_run = []( void* context, const char* line ) {
				console_print( "] %s\n", line );
				static_cast< Client* >( context )->run_command( line );
			};
			sources.m_history_path = client.m_user_data + "/console_history.txt";
			if( !client.m_console.install( sources ) )
				return false;

			UiBackend::instance( ).set_shortcut_listener( &console::Console::on_shortcut, &client.m_console );
			if( !ConsoleTakeover::supported( ) ) {
				client.m_errors.emplace_back( "console: the game's console panel can't be hidden on this OS yet; the console key opens the client's console" );
				return true;
			}

			ConsoleTakeover::sources_t takeover{ };
			takeover.m_events  = &client.m_events;
			takeover.m_context = &client;
			takeover.m_open    = []( void* context ) {
                auto& client = *static_cast< Client* >( context );
                return client.feature_active( feature_t::console ) && client.m_console.open( );
			};
			// the client's console still opens with its key; only a scripted
			// showconsole may show the game's panel then.
			takeover.m_failed = []( void* context, const char* why ) {
				static_cast< Client* >( context )->m_errors.emplace_back( std::string{ "console: " } + why );
			};
			return client.m_console_takeover.install( takeover );
		} );

		// run mode: the badge goes to the HUD chip and the menu tag whenever
		// it changes (apply_enabled_state, or a game setting it reads), and
		// p2sr_mode switches through set_mode.
		run_mode::RunMode::sources_t run_sources{ };
		run_sources.m_events   = &m_events;
		run_sources.m_engine   = &m_engine;
		run_sources.m_context  = this;
		run_sources.m_set_mode = []( void* client, run_mode_t mode ) {
			static_cast< Client* >( client )->set_mode( mode );
		};
		run_sources.m_badge = []( void* context, const run_mode::badge_t& badge ) {
			auto&      client = *static_cast< Client* >( context );
			const bool legal  = badge.m_level == run_mode::badge_level_t::legal;
			client.m_hud.set_badge( badge.m_text, legal );
			client.m_menu.set_badge( badge.m_text, legal );
			client.m_cm.set_badge( badge.m_text, legal );
			client.m_fullgame_menu.set_badge( badge.m_text, legal );
			client.m_practice.set_badge( badge.m_text, legal );
			client.m_demos_screen.set_badge( badge.m_text, legal );
			client.m_pause.set_badge( badge.m_text, legal );
			client.m_loading.set_badge( badge.m_text, legal );
		};
		require( m_run_mode.install( run_sources ), "run mode couldn't start: no room for its event listeners; the badge doesn't see the game's settings" );
		// a loaded native mod makes the badge "unverified mods" (plan section
		// 4). mods load and unload only at start, so it's read once here.
		m_run_mode.set_mods_source(
		    []( void* loader ) {
			    return static_cast< const mods::ModLoader* >( loader )->unverified_loaded( );
		    },
		    &m_mods );

		// the trigger editor and the trigger view: zones drawn in the world
		// through the bridge, keys through the hotkeys, and a save that the
		// matcher reads at once (map_loaded again), so the next attempt uses
		// it. the Triggers page joins Settings and works in both modes.
		const auto reload_triggers = []( void* context ) {
			auto& client = *static_cast< Client* >( context );
			client.map_loaded( client.m_game_state.m_map );
			client.m_trigger_tools.refresh_view( );
		};
		triggers::tools_sources_t trigger_sources{ };
		trigger_sources.m_events    = &m_events;
		trigger_sources.m_config    = &m_config;
		trigger_sources.m_hotkeys   = &m_hotkeys;
		trigger_sources.m_ui        = m_render.installed( ) ? &m_ui : nullptr;
		trigger_sources.m_state     = &m_game_state;
		trigger_sources.m_user_data = m_user_data.c_str( );
		trigger_sources.m_draw      = m_screen_lines ? &m_engine.world_draw( ) : nullptr;
		trigger_sources.m_view      = []( void* context, view_matrix_t& matrix, float& width, float& height ) {
            return static_cast< const Client* >( context )->m_engine.view( matrix, width, height );
		};
		trigger_sources.m_mode = []( void* context ) {
			return static_cast< const Client* >( context )->m_mode;
		};
		trigger_sources.m_set_view = []( void* context, bool on ) {
			return static_cast< Client* >( context )->set_feature( feature_t::trigger_view, on ? 1 : 0 );
		};
		trigger_sources.m_reload  = reload_triggers;
		trigger_sources.m_context = this;
		const bool tools_ready    = m_trigger_tools.install( trigger_sources );
		require( feature_t::trigger_editor, tools_ready, "trigger_editor couldn't start: its keys, listener or panel were refused" );
		require( feature_t::trigger_view, tools_ready, "trigger_view couldn't start: the trigger editor's tools were refused" );
		if( feature_available( feature_t::settings_screen ) ) {
			triggers::page_sources_t page_sources{ };
			page_sources.m_ui        = &m_ui;
			page_sources.m_events    = &m_events;
			page_sources.m_settings  = &m_settings;
			page_sources.m_user_data = m_user_data.c_str( );
			page_sources.m_state     = &m_game_state;
			page_sources.m_reload    = reload_triggers;
			page_sources.m_context   = this;
			require( m_triggers_page.install( page_sources ), "the Triggers page couldn't start: the UI refused its document or data" );
		}
	}

	void Client::require_ui( feature_t which, const char* document, bool ( *install )( Client& client ) ) {
		std::error_code error;
		const char*     name = feature_info( which ).m_name;
		if( !m_render.installed( ) )
			m_errors.emplace_back( std::string{ name } + " unavailable: the UI can't draw" );
		else if( !std::filesystem::is_regular_file( std::filesystem::u8path( m_ui_folder ) / document, error ) )
			m_errors.emplace_back( std::string{ name } + " unavailable: ui/" + document + " is missing" );
		else
			require( which, install( *this ), ( std::string{ name } + " couldn't start: the UI refused its document or data" ).c_str( ) );
	}

	bool Client::open_hud_editor( ) {
		if( m_hud_editor.showing( ) )
			return true;
		if( !feature_available( feature_t::hud ) )
			return false;

		// the main menu stays open for itself (its frame check would open it
		// again at once), so only its document closes; the pause menu and
		// Settings close the usual way and open again the usual way.
		m_hud_editor_return = 0;
		if( m_ui.showing( menu::MenuScreen::screen_id ) ) {
			m_hud_editor_return |= 1u;
			m_ui.close( menu::MenuScreen::screen_id );
		}
		if( m_pause.showing( ) ) {
			m_hud_editor_return |= 2u;
			m_pause.close( );
		}
		if( m_ui.showing( settings::SettingsScreen::screen_id ) ) {
			m_hud_editor_return |= 4u;
			m_settings.close( );
		}

		const auto back = []( void* context, bool ) {
			auto& client = *static_cast< Client* >( context );
			// the menu only while the game is still at it; the pause menu
			// closes itself at its next frame if the game was resumed meanwhile.
			if( ( client.m_hud_editor_return & 1u ) && client.m_game_state.m_map[ 0 ] == '\0' )
				client.m_ui.open( menu::MenuScreen::screen_id );
			if( client.m_hud_editor_return & 2u )
				client.m_pause.open( );
			if( client.m_hud_editor_return & 4u )
				client.m_settings.open( );
			client.m_hud_editor_return = 0;
		};
		if( m_hud_editor.open( back, this ) )
			return true;

		back( this, false );
		return false;
	}

	// challenge mode starts the way the game's challenge mode menu does.
	// without that path (p2sr_status says why), and for every other start,
	// the map loads and sv_bonus_challenge is set once it started
	// (level_started): a level load recomputes it from the match session,
	// and one left from a challenge mode run could otherwise keep it on.
	cm::upload_check_t Client::upload_check( ) const noexcept {
		return { m_test_mode, m_timer.state( ) != timer::timer_state_t::idle, m_timer.practice( ), m_timer.not_legal( ) };
	}

	void Client::finish_opened( ) {
		// the stock scoreboard shows when hide_cm_popup is off; a demo's
		// finish isn't the player's.
		if( !feature_active( feature_t::hide_cm_popup ) || m_game_state.m_demo_playback || m_timer.state( ) != timer::timer_state_t::finished )
			return;

		cm::finish_input_t input{ };
		input.m_map         = m_timer.map( );
		input.m_ticks       = m_timer.ticks( );
		input.m_previous_pb = m_timer.pb_ticks( );
		input.m_splits      = m_timer.splits( );
		input.m_split_count = m_timer.split_count( );
		input.m_sum_of_best = m_timer.chamber_sum_of_best( );
		input.m_check       = upload_check( );
		input.m_saved       = m_timer.saved( );
		input.m_guarded     = m_leaderboard_guard.hooked( );
		input.m_board_known = feature_available( feature_t::leaderboards ) && m_boards.lookup( input.m_map, input.m_board );
		input.m_coop_guest  = m_timer.following( );

		cm::finish_view_t view{ };
		cm::build_finish( input, view );
		// the attempt's demo was filed at the game's finish, just before this (#350).
		const bool can_watch = !m_demos.finished_demo( ).empty( );
		console_print( "[p2sr] run finished: %s %s, %s; %s\n", view.m_name, view.m_time, view.m_status, view.m_boards );
		m_cm_finish.open( view, can_watch );
	}

	bool Client::start_map( const char* map, bool challenge ) {
		if( !map || ( challenge ? !find_cm_map( map ) : !find_cm_map( map ) && !find_transition_map( map ) ) )
			return false;

		// a coop map never starts in single player (#168): only the host of
		// a coop session with its partner there starts one, and changelevel
		// keeps the partner where disconnect and the challenge mode menu's
		// path would drop them.
		const bool coop = cm::coop_map( map );
		if( coop && !cm::coop_partner_ready( m_game_state.m_coop_role, m_engine.coop_partner( ) ) )
			return false;

		if( !coop && challenge && m_engine.start_challenge_mode( map ) )
			return true;

		// a map command straight from a challenge mode session ends in a
		// fatal error in client.dll (seen in game, #140); leaving the map
		// first doesn't. at the menu it does nothing.
		char command[ 96 ];
		std::snprintf( command, sizeof( command ), "%s %s", coop ? "changelevel" : "disconnect; map", map );
		if( !m_engine.run_command( command ) )
			return false;

		copy_text( m_start_map, map );
		m_start_challenge = challenge;
		return true;
	}

	void Client::level_started( const char* map ) {
		remember_fovs( );
		if( !m_start_map[ 0 ] )
			return;

		if( map && std::strcmp( map, m_start_map ) == 0 )
			m_engine.run_command( m_start_challenge ? "sv_bonus_challenge 1" : "sv_bonus_challenge 0" );
		m_start_map[ 0 ] = '\0';
	}

	// while hold_fov and hold_viewmodel_fov keep their cvars through loads,
	// the client also keeps them through restarts (#249): the live values go
	// into its own config.
	void Client::remember_fovs( ) {
		remember_fov( m_remembered_fov, feature_t::hold_fov );
		remember_fov( m_remembered_viewmodel_fov, feature_t::hold_viewmodel_fov );
	}

	// with hold off, the next load resets the cvar anyway: nothing is kept.
	void Client::remember_fov( game_options::RememberedFov& fov, feature_t hold ) {
		if( !feature_active( hold ) || !fov.cvar( ) )
			return;

		const con_var_t* variable = m_engine.find_variable( fov.cvar( ) );
		if( variable )
			fov.remember( variable->value_float( ) );
	}

	// the game started at 90 and 50: the last session's values come back.
	void Client::restore_fovs( ) {
		const struct {
			const game_options::RememberedFov* m_fov;
			feature_t                          m_hold;
		} kept[]{ { &m_remembered_fov, feature_t::hold_fov }, { &m_remembered_viewmodel_fov, feature_t::hold_viewmodel_fov } };
		for( const auto& entry : kept ) {
			char line[ 48 ]{ };
			if( feature_active( entry.m_hold ) && entry.m_fov->restore_command( line, sizeof( line ) ) )
				m_engine.run_command( line );
		}
	}

	// the controls learn the demo's title and length before it plays.
	bool Client::play_demo( const char* path, const char* title ) {
		m_playback.set_demo( path, title );
		return m_engine.play_demo( path );
	}

	// p2boost's p2boost_trace: the buffer keeps earlier traces, and stopping
	// writes all of it to the user data folder, never next to the game.
	void Client::trace( bool enabled ) {
		if( !m_frame_metrics ) {
			console_print( "[p2sr] frame metrics are unavailable\n" );
			return;
		}

		m_frame_metrics->set_tracing( enabled );
		if( enabled ) {
			console_print( "[p2sr] tracing frames; p2sr_trace 0 writes logs/frame_metrics.csv\n" );
			return;
		}

		std::error_code             error;
		const std::filesystem::path folder = std::filesystem::u8path( m_user_data ) / "logs";
		std::filesystem::create_directories( folder, error );
		const std::string path = ( folder / "frame_metrics.csv" ).u8string( );
		console_print( "[p2sr] metrics %s: %s\n", m_frame_metrics->dump( path ) ? "written" : "write failed", path.c_str( ) );
	}

	// once per load, at its end.
	void Client::log_load( ) {
		UiBackend&                    backend = UiBackend::instance( );
		const present_stats_t         stats   = backend.present_stats( );
		const loading::load_timing_t& timing  = m_loading.timing( );
		backend.trace_presents( nullptr );
		m_render.set_load_presents( false );
		const double average_ms = stats.m_presents > 1 ? static_cast< double >( stats.m_total_interval_us ) / 1000.0 / static_cast< double >( stats.m_presents - 1 ) : 0.0;
		console_print( "[p2sr] loading: presents %u, %u without the loading screen opaque, %u off the game thread; first %.1f ms, first covered %.1f ms, interval avg %.1f ms max %.1f "
		               "ms; own presents %u taking %.1f ms; engine updates %u, longest gap %.1f ms; finished %.1f ms, closed %.1f ms\n",
		               stats.m_presents, stats.m_uncovered, stats.m_other_thread, static_cast< double >( stats.m_first_us ) / 1000.0, static_cast< double >( stats.m_first_covered_us ) / 1000.0,
		               average_ms, static_cast< double >( stats.m_max_interval_us ) / 1000.0, m_render.load_presents( ), static_cast< double >( m_render.load_present_us( ) ) / 1000.0,
		               timing.m_updates, static_cast< double >( timing.m_max_update_gap_us ) / 1000.0, static_cast< double >( timing.m_finished_us ) / 1000.0,
		               static_cast< double >( timing.m_closed_us ) / 1000.0 );
	}

	// once per map load, never during the level: the set is read from disk here.
	void Client::map_loaded( const char* map ) {
		// a key let go during the load never reached us; without this the
		// next press of a hotkey would count as a repeat and do nothing.
		m_hotkeys.release_all( );
		const bool coop = m_game_state.m_coop_role != coop_role_t::none;
		if( m_triggers.load_map( m_user_data.c_str( ), feature_active( feature_t::triggers ) ? map : nullptr, coop, timer::cm_category ) )
			return;

		// a broken file is the player's to fix, so they hear about it.
		console_print( "[p2sr] triggers: %s\n", m_triggers.status( ) );
		char toast[ 192 ];
		std::snprintf( toast, sizeof( toast ), "This map's split triggers couldn't be read: %s", m_triggers.status( ) );
		m_ui.toast( toast, toast_t::warning );
	}

	void Client::require( bool installed, const char* error ) {
		if( !installed )
			m_errors.emplace_back( error );
	}

	void Client::require( feature_t which, bool installed, const char* error ) {
		m_available[ static_cast< std::size_t >( which ) ] = installed;
		require( installed, error );
	}

	void Client::shutdown( ) {
		if( !m_started )
			return;

		// at process exit this runs after the game unloaded its modules. every
		// CommandWrap, hook and patch below then leaves that memory alone
		// (ModuleWatch, #369), so the order here only follows what the
		// features need of each other.

		// the FOVs the player ends the session with, before the engine goes.
		remember_fovs( );
		m_remembered_fov.remove( );
		m_remembered_viewmodel_fov.remove( );

		// the engine bridge goes first: no game event reaches a feature
		// that is being removed. features go next, in the reverse of their
		// install order, so none of them runs against the shared services
		// below after they are gone.
		m_engine.remove( );
		m_events.remove_listeners( this );
		m_feature_settings.remove( );
		// the guard asks the timer and run mode, so it goes before them.
		m_leaderboard_guard.remove( );
		// the badge goes to the HUD and the menu, so it goes before them.
		m_run_mode.remove( );
		// the trigger tools hold hotkey bindings, world shapes and a page in
		// Settings, so they go before the hotkeys, the settings and the UI.
		m_triggers_page.remove( );
		m_trigger_tools.remove( );

		// mods next: they hold HUD elements in the HUD's registry, settings
		// listeners and store writes, so they unload before any feature or
		// service they use. their page goes with them.
		m_mods_screen.remove( );
		m_mods.stop( );
		// the game options pages sit in Settings' navigation like the Mods page.
		m_game_options.remove( );

		// the performance fixes hand mat_queue_mode back and take their
		// patches out; no other feature depends on them.
		m_fixes.remove( );
		// a recording still running stops when the game disconnects; Demos
		// moves what it has and its worker finishes.
		m_demos.remove( );
		// the load hooks call the loading screen and hide_stock_menu, so
		// they come out first.
		m_load_hooks.remove( );
		m_loading.remove( );
		m_hide_stock_menu.remove( );
		m_hide_cm_popup.remove( );
		m_map_from_challenge.remove( );
		// it only listens to frames; the UI it asks stays until the end.
		m_menu_cursor.remove( );
		// the takeover opens the pause menu, so its detour goes first; the
		// pause menu opens the settings screen and restarts through restart.
		m_pause_takeover.remove( );
		m_pause.remove( );
		// the takeover opens the console, so its hooks go first; the console's
		// key reaches it through the UI backend, which stops calling it here.
		m_console_takeover.remove( );
		if( UiBackend::alive( ) )
			UiBackend::instance( ).set_shortcut_listener( nullptr, nullptr );
		m_console.remove( );
		// the match lobby tells the lobby screen of changes, so it goes first;
		// it leaves any session to the game, which ends it at its own shutdown.
		m_match_lobby.remove( );
		m_coop_lobby.remove( );
		// the menu and the HUD read the timer and the triggers split it, so
		// the timer goes last of them, before the store it records into.
		// the browser reads the session stats and the store, and the menu opens it.
		m_cm_finish.remove( );
		m_cm.remove( );
		// the browser's watch flow opens it again, and the controls run
		// engine commands, so both go with the browser.
		m_cm_watch.remove( );
		m_playback.remove( );
		m_fullgame_menu.remove( );
		m_practice.remove( );
		// the Demos screen deletes through Demos (removed above); a Delete
		// after that just fails, since it needs Demos' worker.
		m_demos_screen.remove( );
		m_menu.remove( );
		// the boards after the screens that ask them; the leaderboard's
		// worker stops before the store its cache writes into.
		m_boards.remove( );
		m_leaderboard.remove( );
		// the HUD layout editor edits the HUD's registry.
		m_hud_editor.remove( );
		// the fullgame element sits in the HUD's registry and reads the
		// fullgame timer, so it goes before both.
		m_fullgame_hud.remove( );
		m_hud.remove( );
		m_triggers.remove( );
		m_base_triggers.stop( );
		// the session stats read the timer's attempts.
		m_attempts.remove( );
		// restart reads the timer; the key listener goes before the hotkeys it
		// calls. at process exit the backend may be gone before the client.
		m_restart.remove( );
		m_practice_tools.remove( );
		if( UiBackend::alive( ) )
			UiBackend::instance( ).set_key_listener( nullptr, nullptr );
		m_hotkeys.remove( );
		// the ghost reads the timer, so it goes before it; its queued writes land first.
		m_ghost.remove( );
		// the coop link follows the timer; the bridge, removed first, no longer calls it.
		m_coop_link.remove( );
		m_timer.remove( );
		// the fullgame timer records into the store too.
		m_fullgame.remove( );

		// screens and HUD elements reference feature data models.
		m_ui.close_all( );

		// the render hook stops drawing and shuts RmlUi down before the
		// store goes, and after every feature that owns a screen.
		m_render.remove( );
		// at process exit the backend may be gone before the client.
		if( UiBackend::alive( ) )
			UiBackend::instance( ).set_screen_lines( nullptr );

		// the store finishes its queued writes last, after every feature that
		// records attempts or demos is removed.
		m_store.close( );
		m_available.fill( false );
		m_started = false;
	}

	void Client::set_mode( run_mode_t mode ) {
		if( mode == m_mode )
			return;

		const run_mode_t previous = m_mode;
		m_mode                    = mode;
		apply_enabled_state( );
		m_events.dispatch( mode_changed_event_t{ mode, previous } );
	}

	int Client::feature( feature_t which ) const noexcept {
		const auto index = static_cast< std::size_t >( which );
		return index < feature_count ? m_features[ index ] : 0;
	}

	bool Client::set_feature( feature_t which, int value ) {
		const auto index = static_cast< std::size_t >( which );
		if( index >= feature_count || value < 0 || value > feature_table[ index ].m_maximum )
			return false;

		if( value && !m_available[ index ] )
			return false;

		m_features[ index ] = value;
		apply_enabled_state( );
		// a menu's switch or p2sr_feature: the settings row follows and is saved.
		m_feature_settings.set( which, value );
		return true;
	}

	bool Client::feature_available( feature_t which ) const noexcept {
		const auto index = static_cast< std::size_t >( which );
		return index < feature_count && m_available[ index ];
	}

	bool Client::feature_active( feature_t which ) const noexcept {
		const auto index = static_cast< std::size_t >( which );
		return index < feature_count && p2sr::feature_active( which, m_features[ index ], m_available[ index ], m_mode );
	}

	run_status_t Client::run_status( ) const noexcept {
		return strictest_run_status( m_features, m_available, m_mode );
	}

	// each feature member follows its row: one line per feature,
	// m_x.set_enabled( feature_active( feature_t::x ) ).
	void Client::apply_enabled_state( ) noexcept {
		m_demos.set_enabled( feature_active( feature_t::auto_demos ) );
		m_hide_stock_menu.set_enabled( feature_active( feature_t::hide_stock_menu ) );
		m_loading.set_enabled( feature_active( feature_t::loading_screen ) );
		m_hide_cm_popup.set_enabled( feature_active( feature_t::hide_cm_popup ) );
		m_timer.set_enabled( feature_active( feature_t::cm_timer ) );
		m_restart.set_auto( feature_active( feature_t::auto_restart ) );
		m_ghost.set_enabled( feature_active( feature_t::pb_ghost ) );
		m_hud.set_enabled( feature_active( feature_t::hud ) );
		m_menu.set_enabled( feature_active( feature_t::main_menu ) );
		m_cm.set_enabled( feature_active( feature_t::main_menu ) );
		m_fullgame_menu.set_enabled( feature_active( feature_t::main_menu ) );
		m_practice.set_enabled( feature_active( feature_t::main_menu ) );
		m_demos_screen.set_enabled( feature_active( feature_t::main_menu ) );
		m_playback.set_enabled( feature_active( feature_t::main_menu ) );
		m_boards.set_enabled( feature_active( feature_t::leaderboards ) );
		m_fullgame.set_enabled( feature_active( feature_t::autosplitter ) );
		m_fullgame.set_load_removal( feature_active( feature_t::load_removal ) );
		m_trigger_tools.set_editor_enabled( feature_active( feature_t::trigger_editor ) );
		m_trigger_tools.set_view_enabled( feature_active( feature_t::trigger_view ) );
		m_pause_takeover.set_enabled( feature_active( feature_t::pause_menu ) );
		m_pause.set_enabled( feature_active( feature_t::pause_menu ) );
		m_match_lobby.set_enabled( feature_active( feature_t::coop_lobby ) );
		m_coop_lobby.set_enabled( feature_active( feature_t::coop_lobby ) );
		m_coop_link.set_enabled( feature_active( feature_t::coop_link ) );
		m_console_takeover.set_enabled( feature_active( feature_t::console ) );
		m_console.set_enabled( feature_active( feature_t::console ) );
		m_engine.set_savestates_enabled( feature_active( feature_t::savestates ) );
		// the matcher has no switch: off, it holds no set (the next map load
		// reads one again), and the settings screen just closes.
		if( !feature_active( feature_t::triggers ) )
			m_triggers.clear( );
		if( !feature_active( feature_t::settings_screen ) && m_ui.showing( settings::SettingsScreen::screen_id ) )
			m_settings.close( );
		if( !feature_active( feature_t::settings_screen ) && m_ui.showing( mods::ModsScreen::screen_id ) )
			m_mods_screen.close( );
		if( !feature_active( feature_t::settings_screen ) && m_game_options.showing( ) )
			m_game_options.close( );

		// the menu's status bar follows the features, and the run badge
		// (HUD and menu) follows the mode and the features.
		const char* menu_status[]{ "Auto demos", "Split triggers" };
		const bool  menu_on[]{ feature_active( feature_t::auto_demos ), feature_active( feature_t::triggers ) };
		m_menu.set_status( menu_status, menu_on, 2 );
		m_run_mode.update( m_mode, m_features, m_available );
		// the rows fixes/ serves (the performance rows and hold_fov): each fix
		// gets its row's value while the row is active (on, installed, allowed
		// in this mode), else 0.
		feature_values_t fixes{ };
		for( std::size_t index = 0; index < feature_count; ++index ) {
			if( fixes_row( index ) && feature_active( static_cast< feature_t >( index ) ) )
				fixes[ index ] = m_features[ index ];
		}
		m_fixes.apply( fixes );
	}

	// the fixes installed on the game thread: their rows become available,
	// their failures join the install failures, and every fix gets its row.
	void Client::fixes_installed( ) {
		for( std::size_t index = 0; index < feature_count; ++index ) {
			if( fixes_row( index ) )
				m_available[ index ] = m_fixes.available( static_cast< feature_t >( index ) );
		}
		for( std::size_t index = 0; index < m_fixes.problem_count( ); ++index )
			m_errors.emplace_back( m_fixes.problem( index ) );

		apply_enabled_state( );
		// the FOVs of the last session come back (#249), now that hold_fov
		// and hold_viewmodel_fov are known to be active. this is the first
		// frame, once: the game's own startup config has run.
		restore_fovs( );
	}

	// p2sr_performance (Fixes): every performance row at once, so the fixes
	// are reapplied once.
	void Client::set_performance( const feature_values_t& values ) {
		for( std::size_t index = 0; index < feature_count; ++index ) {
			if( performance_row( index ) ) {
				m_features[ index ] = values[ index ];
				m_feature_settings.set( static_cast< feature_t >( index ), values[ index ] );
			}
		}

		apply_enabled_state( );
	}

	void Client::install_savestates( ) {
		if( !feature_available( feature_t::savestates ) )
			return;

		// a failed redirect: the bridge lists what it couldn't find among its
		// own problems.
		if( !m_engine.savestates_supported( ) ) {
			m_available[ static_cast< std::size_t >( feature_t::savestates ) ] = false;
			m_errors.emplace_back( "savestates unavailable: the file system's slots for them aren't known on this OS yet (#351)" );
		} else if( !m_engine.redirect_savestates( m_savestate_folder.c_str( ) ) ) {
			m_available[ static_cast< std::size_t >( feature_t::savestates ) ] = false;
			m_errors.emplace_back( "savestates unavailable: the game's saves couldn't be kept out of its folder (see the engine bridge above)" );
		}
		apply_enabled_state( );
	}

	void Client::connect_console( void* context, const frame_event_t& ) {
		auto& client = *static_cast< Client* >( context );
		client.m_events.remove_listener< frame_event_t >( &connect_console, context );
		client.install_savestates( );
		// without the console the bridge already lists that p2sr_status and
		// its other commands are missing; these go with them.
		client.m_engine.add_command( "p2sr_feature", "List features, or read or set one: p2sr_feature [name] [value].", &FeatureCommand );
		// p2sr_test_teleport <x> <y> <z>: moves the player without sv_cheats,
		// so a game test reaches a chamber's end the way a run does
		// (tests/game/cm_finish.cfg). only under -p2sr_test, which never
		// reaches the boards.
		if( client.m_test_mode )
			client.m_engine.add_command( "p2sr_test_teleport", "Move the player (test mode only): p2sr_test_teleport <x> <y> <z>.", []( const sdk::CCommand& command ) {
				const vector_t position{ std::strtof( command.Arg( 1 ), nullptr ), std::strtof( command.Arg( 2 ), nullptr ), std::strtof( command.Arg( 3 ), nullptr ) };
				console_print( g_client.m_engine.teleport( 0, &position, nullptr, nullptr ) ? "[p2sr] test teleport: moved\n" : "[p2sr] test teleport: the player couldn't be moved\n" );
			} );
		// p2sr_test_you <board row>: the runner of that row of the loaded
		// chamber's board is "you" until the next level start, so a game
		// test has a board run of its own (tests/game/pb_board.cfg, #360).
		if( client.m_test_mode )
			client.m_engine.add_command( "p2sr_test_you", "Be the runner of a board row of this chamber (test mode only): p2sr_test_you <row>.", []( const sdk::CCommand& command ) {
				std::int32_t row{ };
				const char*  map = g_client.m_timer.map( );
				const bool   ok  = parse_whole( command.Arg( 1 ), row ) && g_client.m_boards.be_row( map, row );
				console_print( ok ? "[p2sr] test you: %s on the board of %s\n" : "[p2sr] test you: no row %s on the board of %s yet\n", command.Arg( 1 ), map[ 0 ] ? map : "no map" );
			} );
		// p2sr_test_capture <name>: the next frame as the player sees it, the
		// client's drawing included, into <user data>/logs/<name>.bmp, so a
		// game test can show a look without a screenshot of anyone's screen
		// (tests/game/ghost_wr.cfg, #371). letters, digits, - and _ only.
		if( client.m_test_mode )
			client.m_engine.add_command( "p2sr_test_capture", "Save the next frame to logs/<name>.bmp (test mode only): p2sr_test_capture <name>.", []( const sdk::CCommand& command ) {
				const char* name = command.Arg( 1 );
				bool        ok   = name[ 0 ] != '\0' && std::strlen( name ) < 64;
				for( const char* at = name; ok && *at; ++at )
					ok = std::isalnum( static_cast< unsigned char >( *at ) ) || *at == '-' || *at == '_';
				if( ok )
					UiBackend::instance( ).request_capture( ( g_client.m_user_data + "/logs/" + name + ".bmp" ).c_str( ), 0 );
				console_print( ok ? "[p2sr] test capture: logs/%s.bmp\n" : "[p2sr] test capture: %s isn't a name of letters, digits, - and _\n", name );
			} );
		// p2sr_cm_play <map>: the browser's Play for one chamber, for the
		// game tests (tests/game/cm_browser.cfg).
		client.m_engine.add_command( "p2sr_cm_play", "Play a chamber through the challenge mode browser: p2sr_cm_play <map>.", []( const sdk::CCommand& command ) {
			const char* map = command.Arg( 1 );
			console_print( g_client.m_cm.play_map( map ) ? "[p2sr] cm browser: playing %s\n" : "[p2sr] cm browser: %s couldn't start\n", map );
		} );
		// p2sr_fullgame_new and p2sr_practice_start <map>: the Fullgame
		// screen's New game and the Practice screen's Start, for the game
		// tests (tests/game/fullgame_menu.cfg).
		client.m_engine.add_command( "p2sr_fullgame_new", "Start a new game through the Fullgame screen.", []( const sdk::CCommand& ) {
			console_print( g_client.m_fullgame_menu.new_game( ) ? "[p2sr] fullgame screen: new game\n" : "[p2sr] fullgame screen: the new game couldn't start\n" );
		} );
		client.m_engine.add_command( "p2sr_practice_start", "Start a map in practice through the Practice screen: p2sr_practice_start <map>.", []( const sdk::CCommand& command ) {
			const char* map = command.Arg( 1 );
			console_print( g_client.m_practice.start_map( map ) ? "[p2sr] practice screen: starting %s\n" : "[p2sr] practice screen: %s couldn't start\n", map );
		} );
		// p2sr_demos_play <file>: the Demos screen's Play for one demo of the
		// index, for the game tests.
		client.m_engine.add_command( "p2sr_demos_play", "Play a recorded demo through the Demos screen: p2sr_demos_play <file>.", []( const sdk::CCommand& command ) {
			const char* file = command.Arg( 1 );
			console_print( g_client.m_demos_screen.play_file( file ) ? "[p2sr] demos screen: playing %s\n" : "[p2sr] demos screen: %s couldn't play\n", file );
		} );
		// p2sr_playback <control> [value] and p2sr_cm_watch_latest: the
		// playback controls and the CM browser's watch flow, for the game
		// test (tests/game/watch.cfg).
		client.m_engine.add_command( "p2sr_playback", "Use the demo playback controls: p2sr_playback pause|seek <ticks>|seek_to <tick>|step|restart|speed <0-4>|stop.", []( const sdk::CCommand& command ) {
			const bool done = g_client.m_playback.command( command.Arg( 1 ), command.Arg( 2 ) );
			console_print( done ? "[p2sr] playback: %s %s\n" : "[p2sr] playback: %s %s didn't run\n", command.Arg( 1 ), command.Arg( 2 ) );
		} );
		// p2sr_ui_probe <screen> [action]: what clicks on the screen's
		// elements reach, and a click on the element with that action
		// ("play()"), for the game tests (tests/game/demo_menu.cfg); the
		// report comes with the next p2sr_ui_probe, after a frame ran it.
		client.m_engine.add_command( "p2sr_ui_probe", "Check what clicks on an open screen reach: p2sr_ui_probe <screen> [action to click]; without a screen, print the last report.", []( const sdk::CCommand& command ) {
			std::string report;
			if( UiBackend::instance( ).probe_report( report ) ) {
				for( std::size_t start = 0, end; start < report.size( ); start = end + 1 ) {
					end = report.find( '\n', start );
					console_print( "%s\n", report.substr( start, end - start ).c_str( ) );
					if( end == std::string::npos )
						break;
				}
			}
			if( command.ArgC( ) > 1 )
				UiBackend::instance( ).request_probe( command.Arg( 1 ), command.Arg( 2 ) );
		} );
		client.m_engine.add_command( "p2sr_cm_watch_latest", "Watch the newest recorded demo through the challenge mode browser's watch flow.", []( const sdk::CCommand& ) {
			demo_t            newest{ };
			const std::size_t count  = g_client.m_store.demos( nullptr, &newest, 1 );
			const bool        played = count == 1 && g_client.m_cm_watch.play( ( g_client.m_demo_folder + "/" + newest.m_file ).c_str( ), newest.m_file );
			if( played )
				console_print( "[p2sr] cm browser: watching %s\n", newest.m_file );
			else
				console_print( "[p2sr] cm browser: no demo to watch\n" );
		} );
		// p2sr_options: the game options pages' reads and edits, for the
		// game test (tests/game/options.cfg).
		client.m_engine.add_command( "p2sr_options", "Check or change the game options pages: p2sr_options refresh|check|set|bind|clear|keys.", []( const sdk::CCommand& command ) {
			const char* arguments[ 4 ]{ command.Arg( 0 ), command.Arg( 1 ), command.Arg( 2 ), command.Arg( 3 ) };
			g_client.m_game_options.command( command.ArgC( ), arguments, &console_print_line, nullptr );
		} );
		// the practice tools' commands (3.6); each says why when it can't act.
		client.m_engine.add_command( "p2sr_bookmark", "Practice: save or load a bookmark: p2sr_bookmark save|load [1-9].", []( const sdk::CCommand& command ) {
			const char* arguments[ 3 ]{ command.Arg( 0 ), command.Arg( 1 ), command.Arg( 2 ) };
			g_client.m_practice_tools.bookmark( command.ArgC( ), arguments, &console_print_line, nullptr );
		} );
		client.m_engine.add_command( "p2sr_savestate", "Practice: save or load a savestate: p2sr_savestate save|load [1-9].", []( const sdk::CCommand& command ) {
			const char* arguments[ 3 ]{ command.Arg( 0 ), command.Arg( 1 ), command.Arg( 2 ) };
			g_client.m_practice_tools.savestate( command.ArgC( ), arguments, &console_print_line, nullptr );
		} );
		client.m_engine.add_command( "p2sr_noclip", "Practice: noclip on or off: p2sr_noclip [0|1].", []( const sdk::CCommand& command ) {
			const char* arguments[ 2 ]{ command.Arg( 0 ), command.Arg( 1 ) };
			g_client.m_practice_tools.noclip( command.ArgC( ), arguments, &console_print_line, nullptr );
		} );
		client.m_engine.add_command( "p2sr_timescale", "Practice: the game's speed: p2sr_timescale <0.1 to 10>.", []( const sdk::CCommand& command ) {
			const char* arguments[ 2 ]{ command.Arg( 0 ), command.Arg( 1 ) };
			g_client.m_practice_tools.timescale( command.ArgC( ), arguments, &console_print_line, nullptr );
		} );
		client.m_engine.add_command( "p2sr_segment", "Practice: loop a segment: p2sr_segment bookmarks <a> <b> | splits <name> <name> | again | stop.", []( const sdk::CCommand& command ) {
			const char* arguments[ 4 ]{ command.Arg( 0 ), command.Arg( 1 ), command.Arg( 2 ), command.Arg( 3 ) };
			g_client.m_practice_tools.segment( command.ArgC( ), arguments, &console_print_line, nullptr );
		} );
		// p2sr_restart: the restart key's command, answered by the restart feature.
		client.m_engine.add_command( "p2sr_restart", "Restart the challenge mode chamber the way the game's own Restart does.", []( const sdk::CCommand& ) {
			g_client.m_restart.request( );
		} );
		// p2sr_hotkey: a gameplay key's action as its press runs it, by its
		// setting, for game tests (tests/game/practice_keys.cfg).
		client.m_engine.add_command( "p2sr_hotkey", "Run a gameplay key's action as if its key went down: p2sr_hotkey <key setting>.", []( const sdk::CCommand& command ) {
			if( !g_client.m_hotkeys.press( g_client.m_config.find( command.Arg( 1 ) ) ) )
				console_print( "[p2sr] p2sr_hotkey: %s isn't a bound key setting, or keys can't act now\n", command.Arg( 1 ) );
		} );
		// p2sr_compare: what the timer's splits compare against
		// (timer_compare); run <row> picks that row of the loaded chamber's
		// Board tab, as its Compare button does (#304).
		client.m_engine.add_command( "p2sr_compare", "Show or pick what the timer's splits compare against: p2sr_compare [pb|best|wr|run [board row]].", []( const sdk::CCommand& command ) {
			char        line[ 1024 ];
			const char* map = g_client.m_timer.map( );
			if( command.ArgC( ) > 2 && std::strcmp( command.Arg( 1 ), "run" ) == 0 ) {
				std::int32_t row{ };
				if( !parse_whole( command.Arg( 2 ), row ) || !g_client.m_boards.compare( map, row ) ) {
					console_print( "[p2sr] compare: no row %s on the board of %s yet (a board not loaded yet is asked for now)\n", command.Arg( 2 ), map[ 0 ] ? map : "no map" );
					return;
				}
			}
			if( command.ArgC( ) > 1 && !timer::compare_command( g_client.m_timer, command.Arg( 1 ), line, sizeof( line ) ) ) {
				console_print( "%s\n", line );
				return;
			}
			timer::format_comparison( g_client.m_timer, line, sizeof( line ) );
			console_print( "%s\n", line );
			if( timer::format_attempt_splits( g_client.m_timer, line, sizeof( line ) ) > 0 )
				console_print( "%s\n", line );
			if( g_client.m_boards.board_run_status( map, g_client.m_timer.comparison( ), line, sizeof( line ) ) )
				console_print( "[p2sr] compare: board run %s\n", line );
			// what the HUD shows of it: the label and target, the time and the delta.
			console_print( "[p2sr] compare: hud \"%s\" time %s delta %s\n", g_client.m_hud.comparison_text( ), g_client.m_hud.time_text( ), g_client.m_hud.delta_text( )[ 0 ] ? g_client.m_hud.delta_text( ) : "none" );
		} );
		// p2sr_trigger: the trigger editor from the console, and the game test (tests/game/trigger_editor.cfg).
		client.m_engine.add_command( "p2sr_trigger", "Edit this map's split triggers: p2sr_trigger edit|zone [name]|inputs|pick <n>|rename <name>|action <a>|rotate <deg>|list|save|done|view 0|1.",
		                             []( const sdk::CCommand& command ) {
			                             const char* arguments[ 3 ]{ command.Arg( 0 ), command.Arg( 1 ), command.Arg( 2 ) };
			                             g_client.m_trigger_tools.command( command.ArgC( ), arguments, &console_print_line, nullptr );
		                             } );
		// p2sr_hud_edit [done|cancel|drag x y to_x to_y [free]]: open the HUD
		// layout editor, close the open one keeping or dropping its changes,
		// or drag in it the way the mouse does (screen pixels; free is Alt),
		// or edit another layout (cm, fullgame, practice), for the game tests
		// (tests/game/hud_editor.cfg). then its state and every element it measured.
		client.m_engine.add_command( "p2sr_hud_edit", "Open the HUD layout editor, close it, drag in it or edit another layout: p2sr_hud_edit [done|cancel|drag <x> <y> <to x> <to y> [free]|layout <cm|fullgame|practice>].", []( const sdk::CCommand& command ) {
			hud::HudEditor&  editor = g_client.m_hud_editor;
			const char*      action = command.ArgC( ) > 1 ? command.Arg( 1 ) : "";
			int              point[ 4 ]{ };
			hud::layout_id_t picked{ };
			if( std::strcmp( action, "done" ) == 0 )
				editor.done( );
			else if( std::strcmp( action, "cancel" ) == 0 )
				editor.cancel( );
			else if( std::strcmp( action, "drag" ) == 0 ) {
				const bool free  = command.ArgC( ) == 7 && std::strcmp( command.Arg( 6 ), "free" ) == 0;
				bool       valid = editor.showing( ) && ( command.ArgC( ) == 6 || free );
				for( int index = 0; index < 4; ++index )
					valid = valid && parse_value( command.Arg( 2 + index ), point[ index ] );
				if( !valid ) {
					console_print( "[p2sr] usage: p2sr_hud_edit drag <x> <y> <to x> <to y> [free], with the editor open\n" );
					return;
				}
				editor.press( static_cast< float >( point[ 0 ] ), static_cast< float >( point[ 1 ] ) );
				editor.move( static_cast< float >( point[ 2 ] ), static_cast< float >( point[ 3 ] ), free );
				editor.release( static_cast< float >( point[ 2 ] ), static_cast< float >( point[ 3 ] ), free );
			} else if( std::strcmp( action, "layout" ) == 0 && command.ArgC( ) == 3 && hud::layout_named( command.Arg( 2 ), picked ) )
				editor.pick_layout( picked );
			else if( action[ 0 ] ) {
				console_print( "[p2sr] usage: p2sr_hud_edit [done|cancel|drag <x> <y> <to x> <to y> [free]|layout <cm|fullgame|practice>]\n" );
				return;
			} else if( !g_client.open_hud_editor( ) )
				console_print( "[p2sr] the HUD layout editor isn't available: see p2sr_status\n" );

			console_print( "[p2sr] hud editor: %s, %u elements, screen %.0fx%.0f, editing %s, in use %s\n", editor.showing( ) ? "open" : "closed",
			               static_cast< unsigned >( g_client.m_hud.registry( ).count( ) ), editor.screen_width( ), editor.screen_height( ), hud::layout_name( editor.layout( ) ),
			               hud::layout_name( g_client.m_hud.layout( ) ) );
			for( std::size_t index = 0; editor.showing( ) && index < editor.item_count( ); ++index ) {
				const hud::editor_item_t& item   = editor.items( )[ index ];
				const hud::layout_t       layout = g_client.m_hud.registry( ).layout( index );
				console_print( "[p2sr]   %s: %s at %.0f,%.0f %.0fx%.0f, %s %+.4f %+.4f%s\n", g_client.m_hud.registry( ).element( index )->m_id.c_str( ), item.m_measured ? "measured" : "not measured",
				               item.m_left, item.m_top, item.m_width, item.m_height, hud::anchor_name( layout.m_anchor ), layout.m_x, layout.m_y, item.m_visible ? "" : ", hidden" );
			}
		} );
		// p2sr_hud_layout: the HUD layout the mode uses, the one shown, and
		// whether each element shows in it, for the game test
		// (tests/game/hud_layouts.cfg).
		client.m_engine.add_command( "p2sr_hud_layout", "Print the HUD layout in use and which elements it shows.", []( const sdk::CCommand& ) {
			const hud::HudRegistry& registry = g_client.m_hud.registry( );
			std::string             elements;
			for( std::size_t index = 0; index < registry.count( ); ++index )
				elements += ( index ? ", " : "" ) + registry.element( index )->m_id + ( registry.visible( index ) ? " shown" : " hidden" );
			console_print( "[p2sr] hud layout: %s (showing %s%s): %s\n", hud::layout_name( g_client.m_hud.layout( ) ), hud::layout_name( registry.selected( ) ),
			               registry.switching( ) ? ", switching" : "", elements.empty( ) ? "no elements" : elements.c_str( ) );
		} );
		// p2sr_hud_splits: the HUD's splits panel in a line, for the game
		// tests (tests/game/trigger_view.cfg).
		client.m_engine.add_command( "p2sr_hud_splits", "Print the HUD's splits panel: each split, x when reached, * on the next.", []( const sdk::CCommand& ) {
			char line[ 512 ];
			g_client.m_hud.format_splits( line, sizeof( line ) );
			console_print( "[p2sr] hud splits: %s\n", line[ 0 ] ? line : "none" );
		} );
		// p2sr_menu: what the main menu's Continue card and Recent PBs show,
		// for the game tests (tests/game/menu_board_pb.cfg).
		client.m_engine.add_command( "p2sr_menu", "Print the main menu's Continue card and recent PBs.", []( const sdk::CCommand& ) {
			const menu::menu_view_t& view = g_client.m_menu.view( );
			std::string              recent;
			for( std::size_t index = 0; index < view.m_recent_count; ++index )
				recent += std::string{ index ? ", " : "" } + view.m_recent[ index ].m_name + " " + view.m_recent[ index ].m_time;
			console_print( "[p2sr] main menu: %s, continue %s, PB %s, WR %s, gap %s; recent PBs: %s\n", g_client.m_menu.showing( ) ? "open" : "closed", view.m_has_continue ? view.m_continue_map : "none",
			               view.m_pb, view.m_world_record, view.m_gap, recent.empty( ) ? "none" : recent.c_str( ) );
		} );
		// p2sr_pause [entry]: whether the pause menu is open and the game
		// paused; with an entry (resume, restart, settings, exit, quit, hud_layout) the
		// open menu's entry is chosen first, and mode flips its Run/Practice
		// switch as Tab does, for the game tests (tests/game/pause.cfg,
		// hud_layouts.cfg). gameui_activate opens the menu the way Esc does.
		client.m_engine.add_command( "p2sr_pause", "Show the pause menu's state, or choose an entry of the open one: p2sr_pause [resume|restart|settings|exit|quit|hud_layout|mode].", []( const sdk::CCommand& command ) {
			const char* const names[]{ "resume", "restart", "settings", "exit", "quit", "hud_layout" };
			const char*       name = command.ArgC( ) > 1 ? command.Arg( 1 ) : "";
			if( std::strcmp( name, "mode" ) == 0 && g_client.m_pause.showing( ) )
				g_client.m_pause.key( ui_key::tab );
			for( std::size_t entry = 0; name[ 0 ] && entry < sizeof( names ) / sizeof( names[ 0 ] ); ++entry ) {
				if( std::strcmp( name, names[ entry ] ) == 0 && g_client.m_pause.showing( ) )
					g_client.m_pause.activate( static_cast< pause::entry_t >( entry ) );
			}
			console_print( "[p2sr] pause menu: %s, game %s, game ui %s, takeover %s\n", g_client.m_pause.showing( ) ? "open" : "closed", g_client.m_game_state.m_paused ? "paused" : "running",
			               g_client.m_pause_takeover.game_ui_visible( ) ? "up" : "down", g_client.m_pause_takeover.hooked( ) ? "hooked" : "not hooked" );
		} );
		// p2sr_console [open|close|type <text>|submit|filter <text>|select <row> <offset> <row> <offset>|select_input <from> <to>|up|down|select_all|copy|cut|paste <text>]: the
		// client's console's state after the action, for the game test
		// (tests/game/console.cfg). type and submit go through the screen's
		// own input, as typing and Enter do; showconsole opens it the way the
		// console key's bind does.
		client.m_engine.add_command( "p2sr_console", "Show the client's console's state, or act on it: p2sr_console [open|close|type <text>|submit|filter <text>|select <row> <offset> <row> <offset>|select_input <from> <to>|up|down|select_all|copy|cut|paste <text>].", []( const sdk::CCommand& command ) {
			console::Console& console = g_client.m_console;
			const char*       action  = command.ArgC( ) > 1 ? command.Arg( 1 ) : "";
			std::string       text;
			for( int index = 2; index < command.ArgC( ); ++index )
				text += ( index > 2 ? " " : "" ) + std::string{ command.Arg( index ) };
			if( std::strcmp( action, "open" ) == 0 ) {
				if( g_client.feature_active( feature_t::console ) )
					console.open( );
			} else if( std::strcmp( action, "close" ) == 0 )
				console.close( );
			else if( std::strcmp( action, "type" ) == 0 )
				console.set_input( text.c_str( ) );
			else if( std::strcmp( action, "submit" ) == 0 )
				console.submit( );
			// up, down: the arrow keys in the input line.
			else if( std::strcmp( action, "up" ) == 0 || std::strcmp( action, "down" ) == 0 )
				console.key( action[ 0 ] == 'u' ? ui_key::up : ui_key::down, false, false );
			else if( std::strcmp( action, "filter" ) == 0 )
				console.set_filter( text.c_str( ) );
			// select <row> <offset> <row> <offset>: output, as a drag selects it.
			else if( std::strcmp( action, "select" ) == 0 && command.ArgC( ) == 6 )
				console.select_output( std::strtoul( command.Arg( 2 ), nullptr, 10 ), std::strtoul( command.Arg( 3 ), nullptr, 10 ), std::strtoul( command.Arg( 4 ), nullptr, 10 ),
				                       std::strtoul( command.Arg( 5 ), nullptr, 10 ) );
			// select_input <from> <to>: part of the input line.
			else if( std::strcmp( action, "select_input" ) == 0 && command.ArgC( ) == 4 )
				console.select_input( std::strtoul( command.Arg( 2 ), nullptr, 10 ), std::strtoul( command.Arg( 3 ), nullptr, 10 ) );
			// select_all, copy, cut, paste: Ctrl+A, Ctrl+C, Ctrl+X and Ctrl+V.
			// what copy and cut put on the clipboard is printed, and paste
			// pastes text; the clipboard gets back the text it held before, so
			// a test run doesn't leave its own text on the player's clipboard.
			else if( std::strcmp( action, "select_all" ) == 0 )
				console.key( ui_key::a, true, false );
			else if( std::strcmp( action, "copy" ) == 0 || std::strcmp( action, "cut" ) == 0 || std::strcmp( action, "paste" ) == 0 ) {
				std::string kept;
				const bool  had_text = os::paste_text( kept );
				const bool  paste    = std::strcmp( action, "paste" ) == 0;
				if( paste )
					os::copy_text( text.c_str( ) );
				console.key( paste ? ui_key::v : action[ 1 ] == 'o' ? ui_key::c
				                                                    : ui_key::x,
				             true, false );
				console.frame( );
				std::string clipboard;
				os::paste_text( clipboard );
				if( !paste ) {
					for( char& character : clipboard )
						character = character == '\n' ? '|' : character;
					console_print( "[p2sr] console clipboard: %s\n", clipboard.c_str( ) );
				}
				// a clipboard without text before (empty, or a picture it
				// can't hold on to) is left empty rather than with the test's text.
				os::copy_text( had_text ? kept.c_str( ) : "" );
			}
			// the state as of the next frame's work, which runs a submitted line.
			console.frame( );

			const ConsoleLog* log = g_client.m_engine.console_log( );
			console_print( "[p2sr] console: %s, game console %s, takeover %s, capture %s (%zu lines), %zu shown, %zu suggestions%s%s, %zu history\n", console.showing( ) ? "open" : "closed",
			               g_client.m_engine.console_visible( ) ? "visible" : "hidden", g_client.m_console_takeover.hooked( ) ? "hooked" : "not hooked", log ? "on" : "off",
			               log ? log->count( ) : 0, console.row_count( ), console.suggestion_count( ), console.suggestion_count( ) ? ", first " : "",
			               console.suggestion_count( ) ? console.suggestions( )[ 0 ].m_name : "", console.history_size( ) );
			// the three newest shown lines, oldest first; the state line above isn't among them yet.
			for( std::size_t index = console.row_count( ) < 3 ? console.row_count( ) : 3; index > 0; --index )
				console_print( "[p2sr] console line: %s\n", console.rows( )[ index - 1 ].m_text );
			// the input line with its selection in brackets.
			std::size_t       start{ };
			std::size_t       end{ };
			const std::string input    = console.input( );
			const bool        selected = console.input_selection( start, end );
			console_print( "[p2sr] console input: %s%s%s%s%s\n", input.substr( 0, start ).c_str( ), selected ? "[" : "", input.substr( start, end - start ).c_str( ), selected ? "]" : "",
			               input.substr( end ).c_str( ) );
		} );
		// p2sr_coop_lobby [open [map]|leave|start]: the coop lobby's state;
		// with an action, the lobby screen's own first (open hosts the
		// chamber), for the game test (tests/game/coop_lobby.cfg).
		client.m_engine.add_command( "p2sr_coop_lobby", "Show the coop lobby's state, or act on it: p2sr_coop_lobby [open [map]|leave|start].", []( const sdk::CCommand& command ) {
			const char* action = command.ArgC( ) > 1 ? command.Arg( 1 ) : "";
			if( std::strcmp( action, "open" ) == 0 ) {
				const bool opened = g_client.feature_active( feature_t::coop_lobby ) && g_client.m_coop_lobby.open( command.ArgC( ) > 2 ? command.Arg( 2 ) : nullptr );
				console_print( opened ? "[p2sr] coop lobby: open\n" : "[p2sr] coop lobby: couldn't open\n" );
			} else if( std::strcmp( action, "leave" ) == 0 ) {
				g_client.m_coop_lobby.leave( );
			} else if( std::strcmp( action, "start" ) == 0 ) {
				console_print( g_client.m_coop_lobby.primary( ) ? "[p2sr] coop lobby: started\n" : "[p2sr] coop lobby: couldn't start\n" );
			}
			g_client.m_match_lobby.print_status( []( void*, const char* line ) { console_print( "[p2sr] %s\n", line ); }, nullptr );
			// the invite list (#314): how many friends it lists and how many show their picture.
			const coop_lobby::CoopLobbyScreen& lobby = g_client.m_coop_lobby;
			unsigned                           pictures{ };
			for( std::size_t row = 0; row < lobby.friend_count( ); ++row )
				pictures += lobby.friend_avatar( row )[ 0 ] ? 1u : 0u;
			console_print( "[p2sr] coop lobby invite list: %u friends, %u with a picture\n", static_cast< unsigned >( lobby.friend_count( ) ), pictures );
		} );
	}

	// p2sr_feature, as p2boost_fix does for its fixes, for every row.
	void Client::feature_command( int arguments, const char* name, const char* value, print_fn_t print, void* context ) {
		if( !print )
			return;

		char       line[ 512 ];
		const auto print_row = [ & ]( std::size_t index, bool described ) {
			const auto which = static_cast< feature_t >( index );
			char       detail[ 160 ]{ };
			if( performance_row( index ) && feature_available( which ) )
				m_fixes.describe( which, detail, sizeof( detail ) );
			format_feature_row( *this, index, detail, line, sizeof( line ) );
			print( context, line );
			if( !described )
				return;

			std::snprintf( line, sizeof( line ), "[p2sr]   %s (0..%d, default %d)", feature_table[ index ].m_help, feature_table[ index ].m_maximum, feature_table[ index ].m_default );
			print( context, line );
		};

		if( arguments <= 1 ) {
			for( std::size_t index = 0; index < feature_count; ++index )
				print_row( index, false );
			print( context, "[p2sr]   p2sr_feature <name> says what one does" );
			return;
		}

		const std::size_t index = find_feature( name );
		if( index == feature_count || arguments > 3 ) {
			print( context, "[p2sr] usage: p2sr_feature [name] [value]; run p2sr_feature for the list" );
			return;
		}

		if( arguments == 3 ) {
			int number{ };
			if( !parse_value( value, number ) || number > feature_table[ index ].m_maximum ) {
				std::snprintf( line, sizeof( line ), "[p2sr] usage: p2sr_feature %s <0..%d>", feature_table[ index ].m_name, feature_table[ index ].m_maximum );
				print( context, line );
				return;
			}
			if( !set_feature( static_cast< feature_t >( index ), number ) ) {
				std::snprintf( line, sizeof( line ), "[p2sr] %s is unavailable on this build", feature_table[ index ].m_name );
				print( context, line );
				return;
			}

			// a performance row set by hand ends what p2sr_performance 0 remembered.
			if( performance_row( index ) )
				m_fixes.forget_saved_performance( );
		}

		print_row( index, arguments == 2 );
	}

	void Client::print_status( print_fn_t print, void* context ) const {
		if( !print )
			return;

		char line[ 512 ];
		std::snprintf( line, sizeof( line ), "[p2sr] p2sr %s: %s, %s mode, run status %s%s", version( ),
		               m_started ? "started" : "not started", run_mode_name( m_mode ), run_status_name( run_status( ) ),
		               m_safe_mode ? ", safe mode" : "" );
		print( context, line );
		std::snprintf( line, sizeof( line ), "[p2sr]   user data  %s", m_user_data.empty( ) ? "(none)" : m_user_data.c_str( ) );
		print( context, line );
		m_run_mode.print_status( print, context );

		for( std::size_t index = 0; index < feature_count; ++index ) {
			format_feature_row( *this, index, nullptr, line, sizeof( line ) );
			print( context, line );
		}

		// what the challenge mode run is doing right now.
		char              time[ 16 ];
		const char* const timer_states[]{ "idle", "running", "finished" };
		timer::format_time( m_timer.ticks( ), time, sizeof( time ), m_timer.interval_per_tick( ) );
		std::snprintf( line, sizeof( line ), "[p2sr]   timer: %s%s%s, %s, %u splits", timer_states[ static_cast< std::size_t >( m_timer.state( ) ) ], m_timer.map( )[ 0 ] ? " on " : "",
		               m_timer.map( ), time, static_cast< unsigned >( m_timer.split_count( ) ) );
		print( context, line );
		timer::format_history( m_store, m_timer.map( ), line, sizeof( line ), m_timer.interval_per_tick( ) );
		print( context, line );
		const char* why{ };
		const bool  counts = cm::may_upload( upload_check( ), why );
		std::snprintf( line, sizeof( line ), "[p2sr]   leaderboard guard: %s; this attempt: %s; %u kept from the boards, %u let through",
		               m_leaderboard_guard.hooked( ) ? "hooked" : "not hooked, the game's own upload can't be blocked", counts ? "may go to the boards" : why,
		               static_cast< unsigned >( m_leaderboard_guard.kept( ) ), static_cast< unsigned >( m_leaderboard_guard.passed( ) ) );
		print( context, line );
		std::snprintf( line, sizeof( line ), "[p2sr]   triggers: %s", m_triggers.status( )[ 0 ] ? m_triggers.status( ) : "no map loaded" );
		print( context, line );
		m_coop_link.print_status( print, context );
		m_fullgame.print_status( print, context );
		char ghost[ 200 ];
		m_ghost.status( ghost, sizeof( ghost ) );
		std::snprintf( line, sizeof( line ), "[p2sr]   ghost: %s", ghost );
		print( context, line );
		char cursor[ 160 ];
		m_menu_cursor.status( cursor, sizeof( cursor ) );
		std::snprintf( line, sizeof( line ), "[p2sr]   menu cursor: %s", cursor );
		print( context, line );
		// the load hooks go in at the first frame.
		if( m_load_hooks.problem( ) )
			std::snprintf( line, sizeof( line ), "[p2sr]   load hooks: unavailable, %s", m_load_hooks.problem( ) );
		else
			std::snprintf( line, sizeof( line ), "[p2sr]   load hooks: %s", m_load_hooks.hooked( ) ? "hooked" : LoadHooks::supported( ) ? "waiting for the engine"
			                                                                                                                            : "unavailable on this OS" );
		print( context, line );
		// the base sets: a folder that can't be written leaves the user/ sets working.
		const triggers::base_install_t& base = m_base_triggers.result( );
		if( !m_base_triggers.done( ) )
			std::snprintf( line, sizeof( line ), "[p2sr]   triggers base: %s", m_started ? "installing" : "not installed" );
		else if( !base.m_problem.empty( ) )
			std::snprintf( line, sizeof( line ), "[p2sr]   triggers base: %s; your own sets in triggers/user still load", base.m_problem.c_str( ) );
		else
			std::snprintf( line, sizeof( line ), "[p2sr]   triggers base: %u sets at %.7s%s, %u updated this start", static_cast< unsigned >( base.m_sets ), base.m_commit.c_str( ),
			               base.m_kept_newer ? " (downloaded)" : "", static_cast< unsigned >( base.m_updated ) );
		print( context, line );
		// the online update of those sets; a failure leaves them as they were.
		const triggers::base_update_t& update = m_base_triggers.update_result( );
		if( !m_base_triggers.update_asked( ) )
			std::snprintf( line, sizeof( line ), "[p2sr]   triggers update: off" );
		else if( !m_base_triggers.done( ) )
			std::snprintf( line, sizeof( line ), "[p2sr]   triggers update: checking" );
		else if( !update.m_problem.empty( ) )
			std::snprintf( line, sizeof( line ), "[p2sr]   triggers update: failed, the installed sets stay: %s", update.m_problem.c_str( ) );
		else if( update.m_updated )
			std::snprintf( line, sizeof( line ), "[p2sr]   triggers update: updated to %.7s", update.m_commit.c_str( ) );
		else
			std::snprintf( line, sizeof( line ), "[p2sr]   triggers update: %s", update.m_checked ? "up to date" : "checked within the last day" );
		print( context, line );

		m_mods.print_status( print, context );

		m_engine.print_status( print, context );

		// the render hook finds out late (after the engine loads) whether it
		// can draw; its problem joins the install failures.
		const char* render_problem = m_render.problem( );
		if( m_errors.empty( ) && !render_problem )
			return;

		print( context, "[p2sr]   issues:" );
		for( const std::string& error : m_errors ) {
			std::snprintf( line, sizeof( line ), "[p2sr]     - %s", error.c_str( ) );
			print( context, line );
		}
		if( render_problem ) {
			std::snprintf( line, sizeof( line ), "[p2sr]     - %s", render_problem );
			print( context, line );
		}
	}

}
