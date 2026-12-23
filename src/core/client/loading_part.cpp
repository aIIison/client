#include "loading_part.h"

#include "boards/demo_watch.h"
#include "boards/playback.h"
#include "callback.h"
#include "chat_takeover.h"
#include "config.h"
#include "console.h"
#include "coop/chat.h"
#include "coop/coop_link.h"
#include "coop/coop_lobby_screen.h"
#include "coop/host_swap.h"
#include "core_start.h"
#include "custom_actions/custom_actions_page.h"
#include "demos/demo_stamps.h"
#include "demos/demos.h"
#include "demos/demos_screen.h"
#include "display_format.h"
#include "events.h"
#include "feature_table.h"
#include "fullgame/fullgame_hud.h"
#include "game_options/game_options_screen.h"
#include "game_part.h"
#include "hud/crosshair.h"
#include "hud/hud.h"
#include "hud/hud_editor.h"
#include "import/livesplit_import.h"
#include "import/sar_import_screen.h"
#include "loading/instant_launch.h"
#include "match_lobby.h"
#include "menus_part.h"
#include "modpacks/modpacks.h"
#include "modpacks/modpacks_page.h"
#include "mods_screen.h"
#include "recorded_partner/recorded_partner.h"
#include "recorded_partner/test_drive.h"
#include "restart_cover.h"
#include "run_part.h"
#include "settings/about_page.h"
#include "settings/feature_settings.h"
#include "settings/settings_screen.h"
#include "triggers/trigger_tools.h"
#include "triggers/triggers.h"
#include "triggers/triggers_page.h"
#include "ui.h"
#include "ui_backend.h"
#include "update_check/update_check.h"
#include "viewsnaps/viewsnap_hud.h"
#include "viewsnaps/viewsnaps.h"
#include "viewsnaps/viewsnaps_page.h"
#include "viewsnaps/viewsnaps_panel.h"
#include "vulkan_layer.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace p2sr {

	namespace {
		// a fullgame run's time, standing still under load removal.
		bool run_time( void* context, char* text, std::size_t size ) {
			const fullgame::Timer& run = static_cast< Client* >( context )->run( ).m_fullgame;
			if( run.state( ) != timer::timer_state_t::running )
				return false;
			display::format_time( run.ticks( ), text, size, run.interval_per_tick( ) );
			return true;
		}

		// the loading screen's sources.
		bool start_loading_screen( Client& client ) {
			loading::LoadingScreen::sources_t sources{ };
			sources.m_ui      = &client.ui( );
			sources.m_events  = &client.events( );
			sources.m_context = &client;
			sources.m_closed  = []( void* context ) {
                auto& client = *static_cast< Client* >( context );
                client.game( ).m_hide_stock_menu.release_load( );
                client.loading( ).log_load( );
			};
			sources.m_presents_seen = []( void* ) { return UiBackend::instance( ).present_stats( ).m_presents; };
			sources.m_settled       = []( void* context ) {
                auto& client = *static_cast< Client* >( context );
                client.loading( ).log_bar(
                    client.loading( ).m_loading.file( )[ 0 ] ? client.loading( ).m_loading.file( ) : "load",
                    client.loading( ).m_loading.progress_bar( ),
                    client.loading( ).m_loading.timing( ).m_max_update_gap_us );
			};
			sources.m_present = []( void* context ) {
				return static_cast< Client* >( context )->game( ).m_render.present_ui( loading::present_interval_us );
			};
			sources.m_run_time = &run_time;
			return client.loading( ).m_loading.install( sources );
		}

		void boot_closed( void* context, std::int64_t shown_us ) {
			auto& client = *static_cast< Client* >( context );
			UiBackend::instance( ).trace_presents( nullptr );
			client.loading( ).log_frames( "boot" );
			client.loading( ).log_bar( "boot", client.loading( ).m_boot.progress_bar( ), -1 );
			early_log( "[p2sr] boot: the boot screen showed %.3f s, %u start-up stages, %u presented, the bar at %d%%",
			           static_cast< double >( shown_us ) / 1000000.0,
			           static_cast< unsigned >( client.loading( ).m_startup_stages.stages( ) ),
			           static_cast< unsigned >( client.loading( ).m_boot.presents( ) ),
			           client.loading( ).m_boot.percent( ) );
		}

		// the boot screen's sources.
		bool start_boot_screen( Client& client ) {
			loading::BootScreen::sources_t boot{ };
			boot.m_ui      = &client.ui( );
			boot.m_events  = &client.events( );
			boot.m_context = &client;
			boot.m_present = []( void* context ) {
				return static_cast< Client* >( context )->game( ).m_render.present_ui( loading::present_interval_us );
			};
			boot.m_presents_seen = []( void* ) { return UiBackend::instance( ).present_stats( ).m_presents; };
			boot.m_presents      = []( void* context, bool enabled ) {
                static_cast< Client* >( context )->game( ).m_render.set_load_presents( enabled );
			};
			// the menu, or the screen a restart went back to; a map a
			// restart goes back to takes over with its load.
			boot.m_ready = []( void* context ) {
				const Client& client = *static_cast< const Client* >( context );
				return !client.loading( ).m_resumed &&
				       ( client.menus( ).m_menu.showing( ) || !client.feature_active( feature_t::main_menu ) );
			};
			boot.m_closed = &boot_closed;
			// a restart's cover hands its bar over and closes
			// once this screen is on screen.
			boot.m_cover_percent = []( void* ) { return os::restart_cover_percent( ); };
			boot.m_close_cover   = []( void* ) {
                os::close_restart_cover( );
                early_log( "[p2sr] restart: the boot screen is on screen; the cover window closed" );
			};
			// every present the boot screen is on, for the frame-by-frame log.
			UiBackend::instance( ).trace_presents( loading::BootScreen::screen_id );
			return client.loading( ).m_boot.install(
			    boot, client.loading( ).m_resumed
			              ? client.loading( ).switching_caption( client.loading( ).m_resume.m_instant )
			              : nullptr );
		}

		// a load starts: the loading screen covers it, or the stock one draws.
		void load_started( void* context, const char* level, bool local_server ) {
			auto& client = *static_cast< Client* >( context );
			// a load straight from the start (a restart's map) takes
			// over from the boot screen: the loading screen opens
			// opaque on the same frame the boot screen fades under it.
			client.loading( ).m_boot.hand_over( );
			const bool hidden = client.game( ).m_hide_stock_menu.hiding( );
			const bool shown  = client.loading( ).m_loading.begin( level, local_server );
			UiBackend::instance( ).trace_presents( shown ? loading::LoadingScreen::screen_id : nullptr );
			client.game( ).m_render.set_load_presents( shown );
			client.game( ).m_hide_stock_menu.load_started( shown );
			console_detail( "[p2sr] loading: %s started (%s server); the stock front end was %s; %s loading screen\n",
			                level ? level : "(no name)", local_server ? "local" : "remote", hidden ? "hidden" : "shown",
			                shown ? "the client's" : "the stock" );
		}
	}

	void LoadingPart::install_loading_screen( ) {
		// the client's loading screen covers every load. the engine
		// says when a load starts, moves on and finishes through the load
		// hooks; frames don't run meanwhile. at the start the stock front
		// end stays hidden under the client's screen, or is shown so the
		// stock loading screen draws when the client's is off. the screen's
		// frame listener comes before the menu cursor's, so the frame that
		// closes it never shows the cursor.
		m_client->require_ui( feature_t::loading_screen, loading::LoadingScreen::document, &start_loading_screen );
	}

	void LoadingPart::install_boot_screen( ) {
		// the boot screen shares the loading screen's row: from the
		// UI's first frame to the menu, moved and presented by the engine's
		// start-up stages until the engine runs frames.
		// a restart's switching screen, the boot screen's look.
		m_client->require_ui( feature_t::loading_screen, loading::SwitchingScreen::document, []( Client& client ) {
			return client.loading( ).m_switching.install( client.ui( ), client.events( ) );
		} );
		if( m_client == &g_client && m_client->feature( feature_t::loading_screen ) ) {
			m_client->require_ui( feature_t::loading_screen, loading::BootScreen::document, &start_boot_screen );
			if( m_boot.showing( ) && m_startup_stages.install( ) ) {
				m_startup_stages.set_listener( &startup_stage, m_client );
				// the game's startup picture, drawn before the UI's first
				// frame, shows the boot screen's background and mark.
				loading::startup_files_t files;
				if( !loading::prepare_startup_files( m_client->ui_folder( ) + "/screens/boot/startup_title.png",
				                                     m_client->user_data( ) + "/cache/startup", files ) )
					m_client->require( false,
					                   "the game's startup picture stays: the client's couldn't be written to its "
					                   "cache folder, or its path isn't plain ASCII" );
				else if( !m_startup_picture.install( files.m_background.c_str( ), files.m_title.c_str( ) ) )
					m_client->require(
					    false, ( std::string{ "the game's startup picture stays: " } + m_startup_picture.problem( ) )
					               .c_str( ) );
			} else if( m_boot.showing( ) )
				m_client->require(
				    false,
				    ( std::string{
				          "the boot screen's bar moves only from the first frame: the engine's start-up stages " } +
				      ( m_startup_stages.problem( ) ? m_startup_stages.problem( ) : "couldn't be watched" ) )
				        .c_str( ) );
		}
	}

	void LoadingPart::install_load_hooks( ) {
		if( LoadHooks::supported( ) ) {
			const load_listener_t load_listener{
			    &load_started,
			    member_callback< &Client::loading, &LoadingPart::m_loading, &loading::LoadingScreen::progress >,
			    []( void* context ) {
				    auto& client = *static_cast< Client* >( context );
				    client.loading( ).m_loading.finish( );
				    client.game( ).m_render.set_load_presents( false );
				    console_detail( "[p2sr] loading: finished\n" );
			    },
			    m_client,
			};
			m_client->require( m_load_hooks.install( m_client->events( ) ) &&
			                       m_load_hooks.add_listener( load_listener ),
			                   "the load hooks couldn't start: the loading screen is off" );
		}
	}

	// the engine's memory has to be in the arena from its first allocation:
	// the hooks go in now, before the game is loaded, or not at all this run.
	// only in a start asked for them, by Practice mode's restart or the boot
	// step's question after one: a session with them is never
	// legal, so a default start has none of their hooks, and no savestates.
	void LoadingPart::install_instant_savestates( ) {
		// the tests' clients run in a process that never loads the game.
		if( m_client != &g_client ) {
			if( m_instant_start )
				m_instant_problem = "they need the game";
			return;
		}

		char       error[ 160 ];
		const bool installed = m_instant_start && savestates::install_early( error, sizeof( error ) );

		// anything it hooked stays for the session, even after a failure.
		m_instant_session = m_instant_start && savestates::early_state( ).m_attempted;

		// the next start through the boot step asks after a game with them,
		// and only then.
		if( !game_restart::mark_instant( m_client->user_data( ), m_instant_session ) )
			early_log( "[p2sr] instant savestates: the next start can't know this one's: the user data folder couldn't "
			           "be written" );
		if( installed || !m_instant_start )
			return;

		m_instant_problem = std::string{ "instant savestates couldn't start: " } + error;

		m_client->require( feature_t::savestates, false, ( "savestates unavailable: " + m_instant_problem ).c_str( ) );
	}

	// an engine start-up stage on the main thread: the startup
	// picture's redirect and the boot screen's bar.
	void LoadingPart::startup_stage( void* context, const char* stage ) {
		LoadingPart& client = static_cast< Client* >( context )->loading( );
		client.m_startup_picture.stage( stage );
		client.m_boot.stage( stage );
		if( std::strcmp( stage, "DrawStartupGraphic - Finish" ) == 0 )
			early_log( "[p2sr] boot: startup picture: %u files the client's%s%s",
			           static_cast< unsigned >( client.m_startup_picture.redirected( ) ),
			           client.m_startup_picture.problem( ) ? "; " : "",
			           client.m_startup_picture.problem( ) ? client.m_startup_picture.problem( ) : "" );
	}

	// once per load, at its end.
	// the traced presents one by one, into the client's log while
	// the detail lines are on or a game test runs: each one's time from the
	// trace's start in ms and how opaque the covering screen was on it (1000
	// is fully), ten to a line, "s" marking one where it faded in over a
	// still of the frame before the load and "*" one off the arming thread.
	// a gap frame is one below 1000 without a still: the engine's own
	// drawing showed through.
	void LoadingPart::log_frames( const char* what ) {
		if( !console_details( ) && !m_client->test_mode( ) )
			return;

		const UiBackend&      backend = UiBackend::instance( );
		const present_stats_t stats   = backend.present_stats( );
		const std::size_t     count   = std::min< std::size_t >( stats.m_presents, PresentTrace::max_frames );
		early_log( "[p2sr] frames %s: %u presents, %u gap frames (below 1000 without a still), %u fading in over a "
		           "still, %u off the game thread",
		           what, static_cast< unsigned >( stats.m_presents ), static_cast< unsigned >( stats.m_uncovered ),
		           static_cast< unsigned >( stats.m_stilled ), static_cast< unsigned >( stats.m_other_thread ) );
		for( std::size_t first = 0; first < count; first += 10 ) {
			char        line[ 400 ];
			std::size_t used = 0;
			for( std::size_t index = first; index < count && index < first + 10 && used < sizeof( line ); ++index ) {
				const present_frame_t frame   = backend.present_frame( index );
				const int             written = std::snprintf(
                    line + used, sizeof( line ) - used, "%s+%.1f %u%s%s", index == first ? "" : ", ",
                    static_cast< double >( frame.m_us ) / 1000.0, static_cast< unsigned >( frame.m_opacity ),
                    frame.m_still ? "s" : "", frame.m_thread ? "*" : "" );
				used += written > 0 ? static_cast< std::size_t >( written ) : 0;
			}
			early_log( "[p2sr] frames %s #%u: %s", what, static_cast< unsigned >( first ), line );
		}
	}

	// a loading or boot screen's bar step by step, each step
	// presented before the next, like log_frames: its largest step and
	// longest stand-still (and the load's longest gap between the engine's
	// progress calls, gap_us, or -1), then each step's time in ms, the bar
	// and the engine's stage, ten to a line.
	void LoadingPart::log_bar( const char* what, const loading::ProgressBar& bar, std::int64_t gap_us ) {
		if( !console_details( ) && !m_client->test_mode( ) )
			return;

		const loading::bar_sample_t* samples = bar.samples( );
		const std::size_t            count   = bar.sample_count( );
		const loading::bar_motion_t  motion  = bar.motion( );
		early_log( "[p2sr] bar %s: %u steps, largest step %.2f, longest still %.1f ms, longest engine gap %.1f ms",
		           what, static_cast< unsigned >( count ), static_cast< double >( motion.m_max_step ),
		           static_cast< double >( motion.m_max_still_us ) / 1000.0, static_cast< double >( gap_us ) / 1000.0 );
		for( std::size_t first = 0; first < count; first += 10 ) {
			char        line[ 400 ];
			std::size_t used = 0;
			for( std::size_t index = first; index < count && index < first + 10 && used < sizeof( line ); ++index ) {
				const loading::bar_sample_t& sample = samples[ index ];
				const int                    written =
				    std::snprintf( line + used, sizeof( line ) - used, "%s+%.1f %.2f s%d", index == first ? "" : ", ",
				                   static_cast< double >( sample.m_us ) / 1000.0, static_cast< double >( sample.m_bar ),
				                   static_cast< int >( sample.m_stage ) );
				used += written > 0 ? static_cast< std::size_t >( written ) : 0;
			}
			early_log( "[p2sr] bar %s #%u: %s", what, static_cast< unsigned >( first ), line );
		}
	}

	void LoadingPart::log_load( ) {
		UiBackend&                    backend = UiBackend::instance( );
		const present_stats_t         stats   = backend.present_stats( );
		const loading::load_timing_t& timing  = m_loading.timing( );
		backend.trace_presents( nullptr );
		log_frames( m_loading.file( )[ 0 ] ? m_loading.file( ) : "load" );
		m_client->game( ).m_render.set_load_presents( false );
		const double average_ms = stats.m_presents > 1 ? static_cast< double >( stats.m_total_interval_us ) / 1000.0 /
		                                                     static_cast< double >( stats.m_presents - 1 )
		                                               : 0.0;
		console_detail( "[p2sr] loading: presents %u, %u without the loading screen opaque, %u off the game thread; "
		                "first %.1f ms, first covered %.1f ms, interval avg %.1f ms max %.1f "
		                "ms; own presents %u taking %.1f ms; engine updates %u, longest gap %.1f ms; finished %.1f ms, "
		                "closed %.1f ms; still %u fading in, read in %.1f ms\n",
		                stats.m_presents, stats.m_uncovered, stats.m_other_thread,
		                static_cast< double >( stats.m_first_us ) / 1000.0,
		                static_cast< double >( stats.m_first_covered_us ) / 1000.0, average_ms,
		                static_cast< double >( stats.m_max_interval_us ) / 1000.0,
		                m_client->game( ).m_render.load_presents( ),
		                static_cast< double >( m_client->game( ).m_render.load_present_us( ) ) / 1000.0,
		                timing.m_updates, static_cast< double >( timing.m_max_update_gap_us ) / 1000.0,
		                static_cast< double >( timing.m_finished_us ) / 1000.0,
		                static_cast< double >( timing.m_closed_us ) / 1000.0, stats.m_stilled,
		                static_cast< double >( backend.still_us( ) ) / 1000.0 );
	}

	// one line that shows which of instant savestates' hooks this start
	// has: none of them in a default start, and tier0's allocator table as
	// the game uses it, read now.
	void LoadingPart::print_instant_status( print_fn_t print, void* context ) const {
		const savestates::early_state_t state = savestates::early_state( );
		char                            table[ 128 ];
		if( state.m_table_read )
			std::snprintf( table, sizeof( table ), "tier0's allocator table: %u of %u slots %s",
			               static_cast< unsigned >( state.m_foreign ? state.m_foreign : state.m_checked ),
			               static_cast< unsigned >( state.m_checked ),
			               state.m_foreign ? "point outside tier0 (patched)" : "are tier0's own (unpatched)" );
		else
			std::snprintf( table, sizeof( table ), "tier0's allocator %s",
			               state.m_allocator ? "goes to the arena" : "isn't hooked" );

		char line[ 400 ];
		if( state.m_attempted )
			std::snprintf( line, sizeof( line ),
			               "[p2sr]   instant savestates: on this start, never legal: ntdll's memory and file calls, "
			               "the thread waits and the module guards are hooked; %s; the next start asks",
			               table );
		else
			std::snprintf( line, sizeof( line ),
			               "[p2sr]   instant savestates: off this start (%s): none of their hooks is installed; %s",
			               m_instant_problem.empty( ) ? "not chosen" : m_instant_problem.c_str( ), table );
		print( context, line );
	}
}
