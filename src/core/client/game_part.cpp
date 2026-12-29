#include "game_part.h"

#include "callback.h"
#include "console.h"
#include "demos_part.h"
#include "events.h"
#include "feature_table.h"
#include "game_state.h"
#include "import_part.h"
#include "loading_part.h"
#include "menus_part.h"
#include "part_callbacks.h"
#include "run/run_mode.h"
#include "run_part.h"
#include "settings_part.h"
#include "tools_part.h"
#include "ui_backend.h"
#include "vulkan_layer.h"

#include <cstddef>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>

// the engine bridge, the performance fixes and the front-end trims: how they install, and what they tell the client.
namespace p2sr {

	namespace {
		// the display adjustments reached the fixes after they installed (attach_display): partner_view_fps follows.
		void display_handed( Client& client, const char* problem ) {
			client.available( )[ static_cast< std::size_t >( feature_t::partner_view_fps ) ] =
			    client.game( ).m_fixes.available( feature_t::partner_view_fps );

			if( problem )
				client.require( false, problem );

			client.apply_enabled_state( );
		}
	}

	// -- the engine --

	// other server plugins are kept out from the engine's start, so the hook goes in now. without it the bridge's
	// detection still marks a run with one.
	void GamePart::install_plugin_block( ) {
		const bool installed = m_plugin_block.install( );

		const std::string problem = m_plugin_block.problem( ) ? m_plugin_block.problem( ) : "the block couldn't start";

		m_client->require(
		    installed,
		    ( "server plugins aren't blocked: " + problem + "; one that loads makes the run unverified" ).c_str( ) );
	}

	void GamePart::install_bridge( game_state_t& state ) {
		// the frame trace records on every frame the bridge sees, with or without the performance fixes;
		// p2sr_trace is the bridge's command.
		m_frame_metrics.reset( new( std::nothrow ) FrameMetrics{ } );
		m_client->require( m_frame_metrics != nullptr, "p2sr_trace unavailable: no memory for the frame trace" );

		m_engine.set_frame_trace( m_frame_metrics.get( ), game_callback< &GamePart::trace >, m_client );
		m_render.set_frame_trace( m_frame_metrics.get( ) );
		vulkan_layer( ).set_metrics( m_frame_metrics.get( ) );
		m_render.set_present_timing( &m_fixes.present_timing( ) );

		// the window's place, and its vsync.
		const bool follows_window = m_client->events( ).add_listener< frame_event_t >(
		    game_callback< &GamePart::follow_window >, m_client );

		m_client->require( follows_window, "mat_vsync in a window is unavailable: no room for its frame listener" );

		// world drawing: the bridge projects its shapes into these lines every frame and the UI draws them.
		m_screen_lines.reset( new( std::nothrow ) ScreenLines{ } );
		m_client->require( m_screen_lines != nullptr, "world drawing unavailable: no memory for its lines" );
		m_engine.set_screen_lines( m_screen_lines.get( ) );
		UiBackend::instance( ).set_screen_lines( m_screen_lines.get( ) );
		m_engine.set_scene_draw( member_callback< &UiBackend::draw_scene >, &UiBackend::instance( ) );
		m_engine.set_scene_backdrop( &m_render.scene_backdrop( ) );

		// a test run never writes the player's own config.
		if( m_client->test_mode( ) )
			m_engine.keep_config_out_of_cloud( );

		// the engine bridge fires the game events and fills state. it waits for the engine in the background, so
		// which of its pieces failed is only known later; it reports those itself. it serves p2sr_status too.
		const bool installed = m_engine.install( m_client->events( ), state, member_callback< &Client::print_status >,
		                                         m_client );

		m_client->require( installed, "game events unavailable: the engine bridge couldn't start" );
	}

	// the run saves are the approved ones bundled in the client folder, whatever the mode. a build without them still
	// gets the redirect; the Fullgame screen says they are missing.
	void GamePart::install_save_redirect( ) {
		// the bridge lists what it couldn't find among its own problems.
		m_client->require( m_engine.redirect_saves( Client::run_saves_folder( ).c_str( ) ),
		                   "run saves (Vault, Container Ride) unavailable: the game's saves couldn't be kept out of "
		                   "its folder (see the engine bridge above)" );
	}

	// -- the performance fixes --

	void GamePart::install_fixes( ) {
		// they install on the game thread at the first frame (Fixes::start), so every performance row stays
		// unavailable until fixes_installed( ) fills them in from what actually installed.
		Fixes::host_t host{ };

		host.m_client          = m_client;
		host.m_installed       = []( Client& client ) { client.game( ).fixes_installed( ); };
		host.m_set_performance = []( Client& client, const feature_values_t& values ) {
			client.game( ).set_performance( values );
		};

		host.m_metrics        = m_frame_metrics.get( );
		host.m_rush           = &m_engine.rush( );
		host.m_load_hooks     = &m_client->loading( ).m_load_hooks;
		host.m_display_handed = &display_handed;

		// p2sr_coop_spawn_test is development: off in Run mode.
		host.m_development = []( Client& client, const char* command ) {
			return client.run( ).m_run_mode.allow_development( command, &console_print_line, nullptr );
		};

		m_client->require( m_fixes.start( m_client->events( ), host ), "performance fixes couldn't start" );
	}

	// on the game thread: every fix has installed or failed.
	void GamePart::fixes_installed( ) {
		feature_flags_t& available = m_client->available( );

		// their rows become available, and their failures join the install failures.
		for( std::size_t index = 0; index < feature_count( ); ++index ) {
			if( fixes_row( index ) )
				available[ index ] = m_fixes.available( static_cast< feature_t >( index ) );
		}

		for( std::size_t index = 0; index < m_fixes.problem_count( ); ++index )
			m_client->require( false, m_fixes.problem( index ) );

		// viewsnaps need the count divider on the game's mouse read.
		const bool ready   = m_client->tools( ).m_viewsnaps_ready;
		const bool divider = m_fixes.raw_mouse( ).divider_installed( );

		if( ready && !divider )
			m_client->require(
			    false, "viewsnaps unavailable: they need the game's mouse read, which isn't hooked on this build" );

		available[ static_cast< std::size_t >( feature_t::viewsnaps ) ] = ready && divider;

		// the ones that add themselves, which come out at the game's own shutdown too.
		m_client->components( ).install( stage_t::first_frame );
		m_client->events( ).add_listener< client_shutdown_event_t >( game_callback< &GamePart::game_quits >, m_client );

		// every fix gets its row.
		m_client->apply_enabled_state( );

		// the options of the last session come back, now that hold_fov and hold_viewmodel_fov are known to be
		// active. this is the first frame, once: the game's config has run, and runs again once Steam has answered.
		m_client->settings( ).restore_options( false );
		m_client->settings( ).m_cvar_rows.set_ready( );

		// what a snap or a custom action held as the last game ended.
		m_client->settings( ).m_held_values.put_back_record( );

		// a cfg the game ran at its start bound imported keys again.
		m_client->imports( ).keep_imported_binds( );
	}

	// the modules they patch are still loaded.
	void GamePart::game_quits( const client_shutdown_event_t& ) {
		m_client->components( ).remove( stage_t::first_frame );
	}

	// p2sr_performance (Fixes): every performance row at once, so the fixes are reapplied once.
	void GamePart::set_performance( const feature_values_t& values ) {
		for( std::size_t index = 0; index < feature_count( ); ++index ) {
			if( !performance_row( index ) )
				continue;

			m_client->features( )[ index ] = values[ index ];
			m_client->settings( ).m_feature_settings.set( static_cast< feature_t >( index ), values[ index ] );
		}

		m_client->apply_enabled_state( );
	}

	// -- the front-end trims --

	void GamePart::install_stock_menu( ) {
		const bool installed = m_hide_stock_menu.install( m_client->events( ), m_client->menus( ).m_pause_takeover );
		m_client->require( feature_t::hide_stock_menu, installed, "hide_stock_menu couldn't start" );
	}

	void GamePart::install_front_end( ) {
		// the game's own challenge mode stats popups never show. found out on the game thread: without the
		// commands the row goes off, and p2sr_status says why.
		HideCmPopup::sources_t popup_sources{ };

		popup_sources.m_events  = &m_client->events( );
		popup_sources.m_context = m_client;
		popup_sources.m_cvar    = engine_callback< &EngineBridge::cvar >;
		popup_sources.m_failed  = &Client::row_failed< feature_t::hide_cm_popup >;
		popup_sources.m_problem = game_callback< &GamePart::popup_problem >;

		m_client->require( feature_t::hide_cm_popup, m_hide_cm_popup.install( popup_sources ),
		                   "hide_cm_popup couldn't start" );

		// a `map` from a challenge mode session runs as `disconnect; map`.
		MapFromChallenge::sources_t map_sources{ };

		map_sources.m_events  = &m_client->events( );
		map_sources.m_state   = &m_client->game_state( );
		map_sources.m_context = m_client;
		map_sources.m_cvar    = engine_callback< &EngineBridge::cvar >;
		map_sources.m_run     = member_callback< &Client::run_command >;
		map_sources.m_failed  = game_callback< &GamePart::map_command_failed >;

		m_client->require( m_map_from_challenge.install( map_sources ), "map from challenge mode couldn't start" );

		// a `playdemo` while a map runs leaves the map first.
		DemoFromMap::sources_t demo_sources{ };

		demo_sources.m_events  = &m_client->events( );
		demo_sources.m_state   = &m_client->game_state( );
		demo_sources.m_context = m_client;
		demo_sources.m_cvar    = engine_callback< &EngineBridge::cvar >;
		demo_sources.m_run     = member_callback< &Client::run_command >;
		demo_sources.m_failed  = game_callback< &GamePart::playdemo_failed >;

		m_client->require( m_demo_from_map.install( demo_sources ), "a demo from a map couldn't start" );

		// the game's noclip stays off in Run mode.
		NoclipGuard::sources_t noclip_sources{ };

		noclip_sources.m_events  = &m_client->events( );
		noclip_sources.m_context = m_client;
		noclip_sources.m_cvar    = engine_callback< &EngineBridge::cvar >;
		noclip_sources.m_allowed = game_callback< &GamePart::may_noclip >;
		noclip_sources.m_failed  = game_callback< &GamePart::noclip_guard_failed >;

		m_client->require( m_noclip_guard.install( noclip_sources ), "the noclip guard couldn't start" );

		// the OS cursor shows while a client screen is open; without it the game's own input context hides it at
		// the menu.
		m_client->require(
		    m_menu_cursor.install( m_client->events( ), game_callback< &GamePart::cursor_wanted >, m_client ),
		    "menu cursor couldn't start" );
	}

	// without the cheated-run popup's handler the row still keeps the other popups closed; p2sr_status says which one
	// stays.
	void GamePart::popup_problem( const char* why ) {
		m_client->require( false, ( std::string{ "hide_cm_popup: " } + why ).c_str( ) );
	}

	void GamePart::map_command_failed( const char* why ) {
		m_client->require( false, ( std::string{ "map from challenge mode: " } + why ).c_str( ) );
	}

	void GamePart::playdemo_failed( const char* why ) {
		m_client->require( false, why );
	}

	bool GamePart::may_noclip( ) {
		return run_mode::require_practice( m_client->mode( ), "noclip" );
	}

	void GamePart::noclip_guard_failed( const char* why ) {
		m_client->require( false, why );
	}

	bool GamePart::cursor_wanted( ) const {
		if( !UiBackend::instance( ).wants_input( ) )
			return false;

		// a load keeps the game's cursor, unless there is something to click: its Leave button, or the console over it.
		const loading::LoadingScreen& loading = m_client->loading( ).m_loading;
		const bool                    clicks  = loading.can_leave( ) || m_client->menus( ).m_console.over_loading( );
		if( loading.covering( ) && !clicks )
			return false;

		// so does a demo with its UI or its playback bar hidden, unless it asks "Leave the demo?".
		const DemosPart& demos = m_client->demos( );

		return !demos.m_playback.bar_out_of_sight( ) || demos.m_playback.asking( );
	}

	// -- the game's cvars --

	bool GamePart::variable_value( const char* name, float& value ) const {
		// p2sr_intensity is the display adjustments' command, not a cvar.
		if( name && std::strcmp( name, "p2sr_intensity" ) == 0 ) {
			value = m_display.intensity( );
			return m_display.installed( );
		}

		// the menu sounds' rows are the client's settings.
		if( m_client->settings( ).m_menu_sounds.value( name, value ) )
			return true;

		const sdk::ConVar* variable = m_engine.find_variable( name );
		if( !variable )
			return false;

		value = variable->GetFloat( );
		return true;
	}

	bool GamePart::variable_text( const char* name, std::string& text ) const {
		const sdk::ConVar* variable = m_engine.find_variable( name );
		if( !variable )
			return false;

		text = variable->GetString( );
		return true;
	}

	// -- the frame trace --

	// p2boost's p2boost_trace: the buffer keeps earlier traces, and stopping writes all of it to the user data folder,
	// never next to the game.
	void GamePart::trace( bool enabled ) {
		if( !m_frame_metrics ) {
			console_print( "[p2sr] frame metrics are unavailable\n" );
			return;
		}

		// the game thread's mouse messages are counted only while tracing.
		if( enabled ) {
			m_frame_metrics->set_counting_mouse( m_mouse_messages.start(
			    member_callback< &FrameMetrics::record_mouse_message >, m_frame_metrics.get( ) ) );
			m_frame_metrics->set_tracing( true );

			console_print( "[p2sr] tracing frames; p2sr_trace 0 writes logs/frame_metrics.csv\n" );
			return;
		}

		m_mouse_messages.stop( );
		m_frame_metrics->set_tracing( false );

		// write every frame kept.
		std::error_code             error;
		const std::filesystem::path folder = std::filesystem::u8path( m_client->user_data( ) ) / "logs";
		std::filesystem::create_directories( folder, error );

		const std::string path    = ( folder / "frame_metrics.csv" ).u8string( );
		const bool        written = m_frame_metrics->dump( path );

		console_print( "[p2sr] metrics %s: %s\n", written ? "written" : "write failed", path.c_str( ) );

		print_trace_summary( );
	}

	// the trace that ended, in one line scripts/latency_bench.ps1 reads.
	void GamePart::print_trace_summary( ) const {
		const frame_summary_t summary = m_frame_metrics->summary( );

		// input to display is the driver's own word that a frame was shown, through the client's Vulkan layer.
		// without any, the line ends with why.
		const char* no_display = summary.m_display_frames ? nullptr : vulkan_layer( ).display_problem( );

		const char* before_why = no_display ? "; none: " : "";

		console_print(
		    "[p2sr] trace summary: frames %u, average %.1f fps, 1%% low %.1f fps, 0.1%% low %.1f fps, frame "
		    "time sd %.3f ms; "
		    "input to present (%u frames) p50 %.3f p90 %.3f p99 %.3f max %.3f ms; mouse messages per frame "
		    "(%u frames) average %.2f max %u; "
		    "input to display (%u frames) p50 %.3f p90 %.3f p99 %.3f max %.3f ms%s%s\n",
		    static_cast< unsigned >( summary.m_frames ), summary.m_average_fps, summary.m_low_1_fps,
		    summary.m_low_01_fps, summary.m_frame_sd_ms, static_cast< unsigned >( summary.m_latency_frames ),
		    summary.m_latency_p50_ms, summary.m_latency_p90_ms, summary.m_latency_p99_ms, summary.m_latency_max_ms,
		    static_cast< unsigned >( summary.m_mouse_frames ), summary.m_mouse_average, summary.m_mouse_max,
		    static_cast< unsigned >( summary.m_display_frames ), summary.m_display_p50_ms, summary.m_display_p90_ms,
		    summary.m_display_p99_ms, summary.m_display_max_ms, before_why, no_display ? no_display : "" );
	}
}
