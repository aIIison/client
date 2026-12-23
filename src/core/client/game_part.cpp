#include "game_part.h"

#include "boards/boards.h"
#include "callback.h"
#include "challenge_mode/cm_screen.h"
#include "chat_takeover.h"
#include "config.h"
#include "console.h"
#include "console_takeover.h"
#include "coop/coop_link.h"
#include "coop/coop_lobby_screen.h"
#include "coop/host_swap.h"
#include "demos_part.h"
#include "events.h"
#include "feature_table.h"
#include "fullgame/fullgame_screen.h"
#include "game_state.h"
#include "hud/crosshair.h"
#include "hud/hud.h"
#include "hud/hud_editor.h"
#include "import_part.h"
#include "leaderboard.h"
#include "loading_part.h"
#include "match_lobby.h"
#include "menus/menu_screen.h"
#include "menus/pause_screen.h"
#include "mod_loader.h"
#include "modpacks/modpacks.h"
#include "pause_takeover.h"
#include "practice/practice_screen.h"
#include "recorded_partner/recorded_partner.h"
#include "recorded_partner/test_drive.h"
#include "run/preflight_screen.h"
#include "run_part.h"
#include "settings/session_panel.h"
#include "settings/setting_binds.h"
#include "settings/settings_model.h"
#include "settings_part.h"
#include "tools_part.h"
#include "ui.h"
#include "ui_backend.h"
#include "vulkan_layer.h"

#include <cstddef>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>

namespace p2sr {

	namespace {
		// the engine bridge serves p2sr_status from the console.
		void print_client_status( void* client, print_fn_t print, void* context ) {
			static_cast< const Client* >( client )->print_status( print, context );
		}

		// the display adjustments reached the fixes after they installed
		// (attach_display): partner_view_fps follows.
		void display_handed( Client& client, const char* problem ) {
			client.available( )[ static_cast< std::size_t >( feature_t::partner_view_fps ) ] =
			    client.game( ).m_fixes.available( feature_t::partner_view_fps );
			if( problem )
				client.require( false, problem );
			client.apply_enabled_state( );
		}
	}

	// the fixes installed on the game thread: their rows become available,
	// their failures join the install failures, and every fix gets its row.
	void GamePart::fixes_installed( ) {
		for( std::size_t index = 0; index < feature_count; ++index ) {
			if( fixes_row( index ) )
				m_client->available( )[ index ] = m_fixes.available( static_cast< feature_t >( index ) );
		}
		for( std::size_t index = 0; index < m_fixes.problem_count( ); ++index )
			m_client->require( false, m_fixes.problem( index ) );

		// viewsnaps need the count divider on the game's mouse read.
		const bool divider = m_fixes.raw_mouse( ).divider_installed( );
		if( m_client->tools( ).m_viewsnaps_ready && !divider )
			m_client->require(
			    false, "viewsnaps unavailable: they need the game's mouse read, which isn't hooked on this build" );
		m_client->available( )[ static_cast< std::size_t >( feature_t::viewsnaps ) ] =
		    m_client->tools( ).m_viewsnaps_ready && divider;

		m_client->apply_enabled_state( );

		// the options of the last session come back, now that
		// hold_fov and hold_viewmodel_fov are known to be active. this is the
		// first frame, once: the game's own startup config has run.
		m_client->settings( ).restore_options( false );
		m_client->settings( ).m_cvar_rows.set_ready( );

		// a cfg the game ran at its start bound imported keys again.
		m_client->imports( ).keep_imported_binds( );
	}

	// p2sr_performance (Fixes): every performance row at once, so the fixes
	// are reapplied once.
	void GamePart::set_performance( const feature_values_t& values ) {
		for( std::size_t index = 0; index < feature_count; ++index ) {
			if( performance_row( index ) ) {
				m_client->features( )[ index ] = values[ index ];
				m_client->settings( ).m_feature_settings.set( static_cast< feature_t >( index ), values[ index ] );
			}
		}

		m_client->apply_enabled_state( );
	}

	// other server plugins are kept out from the engine's start, so the hook
	// goes in now. without it the bridge's detection still marks a run with one.
	void GamePart::install_plugin_block( ) {
		m_client->require( m_plugin_block.install( ),
		                   ( std::string{ "server plugins aren't blocked: " } +
		                     ( m_plugin_block.problem( ) ? m_plugin_block.problem( ) : "the block couldn't start" ) +
		                     "; one that loads makes the run unverified" )
		                       .c_str( ) );
	}

	void GamePart::install_bridge( game_state_t& state ) {
		// the engine bridge fires the game events and fills m_game_state. it
		// waits for the engine in the background, so which of its pieces
		// failed is only known later; it reports those itself.
		// the frame trace records on every frame the bridge sees, with or
		// without the performance fixes; p2sr_trace is the bridge's command.
		m_frame_metrics.reset( new( std::nothrow ) FrameMetrics{ } );

		m_client->require( m_frame_metrics != nullptr, "p2sr_trace unavailable: no memory for the frame trace" );
		m_engine.set_frame_trace( m_frame_metrics.get( ), member_callback< &Client::game, &GamePart::trace >,
		                          m_client );
		m_render.set_frame_trace( m_frame_metrics.get( ) );
		vulkan_layer( ).set_metrics( m_frame_metrics.get( ) );
		m_render.set_present_timing( &m_fixes.present_timing( ) );

		m_client->require( m_client->events( ).add_listener< frame_event_t >( &follow_window_vsync, m_client ),
		                   "mat_vsync in a window is unavailable: no room for its frame listener" );

		// world drawing: the bridge projects its shapes into these lines every
		// frame and the UI draws them.
		m_screen_lines.reset( new( std::nothrow ) ScreenLines{ } );

		m_client->require( m_screen_lines != nullptr, "world drawing unavailable: no memory for its lines" );
		m_engine.set_screen_lines( m_screen_lines.get( ) );
		UiBackend::instance( ).set_screen_lines( m_screen_lines.get( ) );
		m_engine.set_scene_draw( &UiBackend::DrawScene, &UiBackend::instance( ) );

		// a test run never writes the player's own config.
		if( m_client->test_mode( ) )
			m_engine.keep_config_out_of_cloud( );

		m_client->require( m_engine.install( m_client->events( ), state, &print_client_status, m_client ),
		                   "game events unavailable: the engine bridge couldn't start" );
	}

	void GamePart::install_fixes( ) {
		// the performance fixes install on the game thread at the first frame
		// (Fixes::start), so every performance row stays unavailable until
		// fixes_installed( ) fills them in from what actually installed.
		const Fixes::host_t fixes_host{
		    m_client,
		    []( Client& client ) { client.game( ).fixes_installed( ); },
		    []( Client& client, const feature_values_t& values ) { client.game( ).set_performance( values ); },
		    m_frame_metrics.get( ),
		    &m_client->loading( ).m_load_hooks,
		    &display_handed,
		    // p2sr_coop_spawn_test is development: off in Run mode.
		    []( Client& client, const char* command ) {
			    return client.run( ).m_run_mode.allow_development( command, &console_print_line, nullptr );
		    },
		};

		m_client->require( m_fixes.start( m_client->events( ), fixes_host ), "performance fixes couldn't start" );
	}

	void GamePart::install_stock_menu( ) {
		// front-end trims; on an OS without their values the rows just stay
		// unavailable in p2sr_status.
		if( HideStockMenu::supported( ) )
			m_client->require( feature_t::hide_stock_menu, m_hide_stock_menu.install( m_client->events( ) ),
			                   "hide_stock_menu couldn't start" );
	}

	void GamePart::install_front_end( ) {
		// the game's own challenge mode stats popups never show; found
		// out on the game thread: without the commands the row goes off, and
		// p2sr_status says why.
		HideCmPopup::sources_t popup_sources{ };
		popup_sources.m_events  = &m_client->events( );
		popup_sources.m_context = m_client;
		popup_sources.m_cvar    = member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::cvar >;
		popup_sources.m_failed  = &Client::row_failed< feature_t::hide_cm_popup >;

		// without the cheated-run popup's handler the row still keeps
		// the other popups closed; p2sr_status says which one stays.
		popup_sources.m_problem = []( void* context, const char* why ) {
			static_cast< Client* >( context )->require( false, ( std::string{ "hide_cm_popup: " } + why ).c_str( ) );
		};

		m_client->require( feature_t::hide_cm_popup, m_hide_cm_popup.install( popup_sources ),
		                   "hide_cm_popup couldn't start" );

		// a `map` from a challenge mode session runs as `disconnect; map`.
		MapFromChallenge::sources_t map_sources{ };
		map_sources.m_events  = &m_client->events( );
		map_sources.m_state   = &m_client->game_state( );
		map_sources.m_context = m_client;
		map_sources.m_cvar    = member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::cvar >;
		map_sources.m_run     = member_callback< &Client::run_command >;
		map_sources.m_failed  = []( void* context, const char* why ) {
            static_cast< Client* >( context )->require( false,
			                                             ( std::string{ "map from challenge mode: " } + why ).c_str( ) );
		};

		m_client->require( m_map_from_challenge.install( map_sources ), "map from challenge mode couldn't start" );

		// the OS cursor shows while a client screen is open; without
		// it the game's own input context hides it at the menu. a load keeps
		// the game's cursor (the loading screen takes no clicks), and so does a
		// demo with its UI or its playback bar hidden, unless it asks "Leave
		// the demo?".
		m_client->require(
		    m_menu_cursor.install(
		        m_client->events( ),
		        []( void* context ) {
			        const auto& client = *static_cast< const Client* >( context );
			        return UiBackend::instance( ).wants_input( ) && !client.loading( ).m_loading.covering( ) &&
			               ( !client.demos( ).m_playback.bar_out_of_sight( ) || client.demos( ).m_playback.asking( ) );
		        },
		        m_client ),
		    "menu cursor couldn't start" );
	}

	// the run saves are the approved ones bundled in the client
	// folder, whatever the mode. A build without them still gets the
	// redirect; the Fullgame screen says they are missing.
	void GamePart::install_save_redirect( ) {
		// a failed redirect: the bridge lists what it couldn't find among its
		// own problems.
		const char* problem = nullptr;
		if( !m_engine.save_redirect_supported( ) )
			problem = "the file system's slots for them aren't known on this OS";
		else if( !m_engine.redirect_saves( Client::run_saves_folder( ).c_str( ) ) )
			problem = "the game's saves couldn't be kept out of its folder (see the engine bridge above)";
		m_client->require(
		    !problem, ( std::string{ "run saves (Vault, Container Ride) unavailable: " } + ( problem ? problem : "" ) )
		                  .c_str( ) );
	}

	bool GamePart::variable_value( const char* name, float& value ) const {
		// r_intensity is the display adjustments' command, not a cvar.
		if( name && std::strcmp( name, "r_intensity" ) == 0 ) {
			value = m_display.intensity( );
			return m_display.installed( );
		}

		// the menu sounds' rows are the client's settings.
		if( m_client->settings( ).m_menu_sounds.value( name, value ) )
			return true;

		const con_var_t* variable = m_engine.find_variable( name );
		if( !variable )
			return false;

		value = variable->value_float( );
		return true;
	}

	bool GamePart::variable_text( const char* name, std::string& text ) const {
		const con_var_t* variable = m_engine.find_variable( name );
		if( !variable )
			return false;

		text = variable->value_text( );
		return true;
	}

	// p2boost's p2boost_trace: the buffer keeps earlier traces, and stopping
	// writes all of it to the user data folder, never next to the game.
	void GamePart::trace( bool enabled ) {
		if( !m_frame_metrics ) {
			console_print( "[p2sr] frame metrics are unavailable\n" );
			return;
		}

		// the game thread's mouse messages are counted only while tracing.
		if( enabled )
			m_frame_metrics->set_counting_mouse( m_mouse_messages.start( m_frame_metrics.get( ) ) );
		else
			m_mouse_messages.stop( );
		m_frame_metrics->set_tracing( enabled );
		if( enabled ) {
			console_print( "[p2sr] tracing frames; p2sr_trace 0 writes logs/frame_metrics.csv\n" );
			return;
		}

		std::error_code             error;
		const std::filesystem::path folder = std::filesystem::u8path( m_client->user_data( ) ) / "logs";
		std::filesystem::create_directories( folder, error );
		const std::string path = ( folder / "frame_metrics.csv" ).u8string( );
		console_print( "[p2sr] metrics %s: %s\n", m_frame_metrics->dump( path ) ? "written" : "write failed",
		               path.c_str( ) );

		// the trace that ended, in one line scripts/latency_bench.ps1 reads.
		const frame_summary_t summary = m_frame_metrics->summary( );

		// input to display: the driver's own word that a frame was
		// shown, through the client's Vulkan layer; why there is none.
		const char* no_display = summary.m_display_frames ? nullptr : vulkan_layer( ).display_problem( );
		console_print( "[p2sr] trace summary: frames %u, average %.1f fps, 1%% low %.1f fps, 0.1%% low %.1f fps, frame "
		               "time sd %.3f ms; "
		               "input to present (%u frames) p50 %.3f p90 %.3f p99 %.3f max %.3f ms; mouse messages per frame "
		               "(%u frames) average %.2f max %u; "
		               "input to display (%u frames) p50 %.3f p90 %.3f p99 %.3f max %.3f ms%s%s\n",
		               static_cast< unsigned >( summary.m_frames ), summary.m_average_fps, summary.m_low_1_fps,
		               summary.m_low_01_fps, summary.m_frame_sd_ms, static_cast< unsigned >( summary.m_latency_frames ),
		               summary.m_latency_p50_ms, summary.m_latency_p90_ms, summary.m_latency_p99_ms,
		               summary.m_latency_max_ms, static_cast< unsigned >( summary.m_mouse_frames ),
		               summary.m_mouse_average, summary.m_mouse_max,
		               static_cast< unsigned >( summary.m_display_frames ), summary.m_display_p50_ms,
		               summary.m_display_p90_ms, summary.m_display_p99_ms, summary.m_display_max_ms,
		               no_display ? "; none: " : "", no_display ? no_display : "" );
	}
}
