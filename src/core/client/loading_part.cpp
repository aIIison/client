#include "loading_part.h"

#include "callback.h"
#include "console.h"
#include "core_start.h"
#include "display_format.h"
#include "feature_table.h"
#include "fullgame/fullgame.h"
#include "game_part.h"
#include "hide_stock_menu.h"
#include "loading/instant_launch.h"
#include "match_lobby.h"
#include "menus/menu_screen.h"
#include "menus_part.h"
#include "part_callbacks.h"
#include "restart_cover.h"
#include "ui_backend.h"
#include "workshop/local_maps.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

// the loading and boot screens, instant savestates, and what the log says about how a load looked.
namespace p2sr {

	namespace {
		// how many entries the frame and bar logs put on a line.
		constexpr std::size_t entries_per_line{ 10 };

		// a second or two before the menu, or a resumed map, is there: what the start or the load has reached by then.
		constexpr std::int32_t nearly_started_percent{ 92 };
		constexpr std::int32_t nearly_loaded_percent{ 50 };

		double milliseconds( std::int64_t microseconds ) noexcept {
			return static_cast< double >( microseconds ) / 1000.0;
		}

		// how many presents the UI has traced: a screen's bar steps only once its last step was presented.
		std::uint32_t presents_seen( void* ) {
			return UiBackend::instance( ).present_stats( ).m_presents;
		}

		void close_cover( void* ) {
			os::close_restart_cover( );
			early_log( "[p2sr] restart: the boot screen is on screen; the cover window closed" );
		}
	}

	// -- the loading screen --

	// it covers every load. the engine says when a load starts, moves on and finishes through the load hooks; frames
	// don't run meanwhile.
	void LoadingPart::install_loading_screen( ) {
		// the screen's frame listener comes before the menu cursor's, so the frame that closes it never shows the
		// cursor.
		m_client->require_ui( feature_t::loading_screen, loading::LoadingScreen::document,
		                      []( Client& client ) { return client.loading( ).start_loading_screen( ); } );
	}

	bool LoadingPart::start_loading_screen( ) {
		loading::LoadingScreen::sources_t sources{ };

		// what the screen works with.
		sources.m_ui      = &m_client->ui( );
		sources.m_events  = &m_client->events( );
		sources.m_context = m_client;

		// drawing it while the engine runs no frames.
		sources.m_present       = loading_callback< &LoadingPart::present_screen >;
		sources.m_presents_seen = &presents_seen;

		// the fullgame run's time it shows, and what happens when it closes.
		sources.m_run_time = loading_callback< &LoadingPart::run_time >;
		sources.m_closed   = loading_callback< &LoadingPart::load_closed >;
		sources.m_settled  = loading_callback< &LoadingPart::bar_settled >;

		// the way out of a coop load that hangs.
		sources.m_leave = loading_callback< &LoadingPart::leave_load >;

		// a workshop map's name and picture.
		sources.m_names   = m_client->get< workshop::LocalMaps >( ).names( );
		sources.m_picture = component_callback< &workshop::LocalMaps::picture >;

		return m_loading.install( sources );
	}

	bool LoadingPart::present_screen( ) {
		return m_client->game( ).m_render.present_ui( loading::present_interval_us );
	}

	// a fullgame run's time, standing still under load removal.
	bool LoadingPart::run_time( char* text, std::size_t size ) const {
		const fullgame::Timer& run = m_client->get< fullgame::Timer >( );

		if( run.state( ) != timer::timer_state_t::running )
			return false;

		display::format_time( run.ticks( ), text, size, run.interval_per_tick( ) );
		return true;
	}

	void LoadingPart::install_load_hooks( ) {
		load_listener_t listener{ };

		listener.m_started  = loading_callback< &LoadingPart::load_started >;
		listener.m_progress = loading_callback< &LoadingPart::load_progress >;
		listener.m_finished = loading_callback< &LoadingPart::load_finished >;
		listener.m_context  = m_client;

		m_client->require( m_load_hooks.install( m_client->events( ) ) && m_load_hooks.add_listener( listener ),
		                   "the load hooks couldn't start: the loading screen is off" );
	}

	// a stage of a level's load: the loading screen's bar and the startup film.
	void LoadingPart::load_progress( std::int32_t stage ) {
		m_loading.progress( stage );

		if( m_splash_waits && loading::stage_percent( stage, true, 0 ) >= nearly_loaded_percent )
			prepare_splash_end( );
	}

	// the loading screen covers the load, or the stock one draws.
	void LoadingPart::load_started( const char* level, bool local_server ) {
		GamePart& game = m_client->game( );

		// a load straight from the start (a restart's map) takes over from the boot screen: the loading screen opens
		// opaque on the same frame the boot screen fades under it.
		m_boot.hand_over( );

		game.m_engine.search_paths( ).load_began( level, cm::coop_map( level ) );

		if( local_server && level )
			tell_coop_map( level );

		HideStockMenu& stock_menu = m_client->get< HideStockMenu >( );
		const bool     hidden     = stock_menu.hiding( );

		// a guest's first load has no name, but its lobby knows the map.
		const char* const map   = level || local_server ? level : m_client->get< MatchLobby >( ).joined_workshop_map( );
		const bool        shown = m_loading.begin( map, local_server );

		// its presents are traced, and the UI presents on its own while the engine runs no frames.
		UiBackend::instance( ).trace_presents( shown ? loading::LoadingScreen::screen_id : nullptr );
		game.m_render.set_load_presents( shown );

		// the stock front end stays hidden under the client's screen, or is shown so the stock loading screen draws
		// when the client's is off.
		stock_menu.load_started( shown );

		const char* name      = level ? level : "(no name)";
		const char* server    = local_server ? "local" : "remote";
		const char* front_end = hidden ? "hidden" : "shown";
		const char* screen    = shown ? "the client's" : "the stock";

		console_detail( "[p2sr] loading: %s started (%s server); the stock front end was %s; %s loading screen\n", name,
		                server, front_end, screen );
	}

	// the game tells a coop map by its name, which a workshop map doesn't have. what was told goes with the next map.
	void LoadingPart::tell_coop_map( const char* level ) {
		const bool coop = m_client->get< workshop::LocalMaps >( ).coop( level );

		if( coop || m_told_coop ) {
			m_client->game( ).m_engine.set_community_coop( coop );

			// a guest is sent the text, which only the console keeps in step.
			m_client->run_command( coop ? "cm_is_current_community_map_coop 1" : "cm_is_current_community_map_coop 0" );
		}

		m_told_coop = coop;
	}

	void LoadingPart::load_finished( ) {
		m_loading.finish( );
		m_client->game( ).m_engine.search_paths( ).load_ended( );
		m_client->game( ).m_render.set_load_presents( false );
		console_detail( "[p2sr] loading: finished\n" );
	}

	// off the server, and out of the session too: the game may still be in it, and a new invite needs it gone.
	void LoadingPart::leave_load( ) {
		console_detail( "[p2sr] loading: the player left a load that hangs\n" );
		m_client->menus( ).leave_map( );
		m_client->get< MatchLobby >( ).leave( );
	}

	void LoadingPart::load_closed( ) {
		m_client->get< HideStockMenu >( ).release_load( );
		log_load( );
	}

	// the bar is full and its steps are all in.
	void LoadingPart::bar_settled( ) {
		log_bar( load_name( ), m_loading.progress_bar( ), m_loading.timing( ).m_max_update_gap_us );
	}

	// -- the boot screen --

	void LoadingPart::install_boot_screen( ) {
		// a restart's switching screen, the boot screen's look.
		m_client->require_ui( feature_t::loading_screen, loading::SwitchingScreen::document, []( Client& client ) {
			return client.loading( ).m_switching.install( client.ui( ), client.events( ) );
		} );

		// only the real game boots.
		if( m_client != &g_client || !m_client->feature( feature_t::loading_screen ) )
			return;

		// the boot screen shares the loading screen's row: from the UI's first frame to the menu, moved and presented
		// by the engine's start-up stages until the engine runs frames.
		m_client->require_ui( feature_t::loading_screen, loading::BootScreen::document,
		                      []( Client& client ) { return client.loading( ).start_boot_screen( ); } );

		if( !m_boot.showing( ) )
			return;

		// without the stages the startup picture's redirect has nothing to run from.
		if( !m_startup_stages.install( ) ) {
			const std::string problem = m_startup_stages.problem( ) ? m_startup_stages.problem( )
			                                                        : "couldn't be watched";

			m_client->require(
			    false,
			    ( "the boot screen's bar moves only from the first frame: the engine's start-up stages " + problem )
			        .c_str( ) );

			return;
		}

		m_startup_stages.set_listener( loading_callback< &LoadingPart::startup_stage >, m_client );

		install_startup_picture( );
	}

	bool LoadingPart::start_boot_screen( ) {
		loading::BootScreen::sources_t sources{ };

		// what the screen works with.
		sources.m_ui      = &m_client->ui( );
		sources.m_events  = &m_client->events( );
		sources.m_context = m_client;

		// drawing it while the engine runs no frames.
		sources.m_present       = loading_callback< &LoadingPart::present_screen >;
		sources.m_presents_seen = &presents_seen;
		sources.m_presents      = game_callback< &GamePart::m_render, &RenderHook::set_load_presents >;

		// when it ends.
		sources.m_ready  = loading_callback< &LoadingPart::boot_ready >;
		sources.m_closed = loading_callback< &LoadingPart::boot_closed >;

		// a restart's cover hands its bar over and closes once this screen is on screen.
		sources.m_cover_percent = loading_callback< &LoadingPart::cover_percent >;
		sources.m_close_cover   = &close_cover;

		// every present the boot screen is on, for the frame-by-frame log.
		UiBackend::instance( ).trace_presents( loading::BootScreen::screen_id );

		return m_boot.install( sources, m_resumed ? switching_caption( m_resume.m_instant ) : nullptr );
	}

	// where a restart's cover has its bar; below 0 without a cover. when it never showed, p2sr's log has the reason.
	float LoadingPart::cover_percent( ) const {
		const float percent = os::restart_cover_percent( );
		if( m_resumed && percent < 0.0f )
			early_log( "[p2sr] restart: no cover window answers" );

		return percent;
	}

	// the menu, or the screen a restart went back to; a map a restart goes back to takes over with its load.
	bool LoadingPart::boot_ready( ) const {
		if( m_resumed )
			return false;

		return m_client->get< menu::MenuScreen >( ).showing( ) || !m_client->get< menu::MenuScreen >( ).on( );
	}

	void LoadingPart::boot_closed( std::int64_t shown_us ) {
		UiBackend::instance( ).trace_presents( nullptr );

		log_frames( "boot" );
		log_bar( "boot", m_boot.progress_bar( ), -1 );

		early_log( "[p2sr] boot: the boot screen showed %.3f s, %u start-up stages, %u presented, the bar at %d%%",
		           static_cast< double >( shown_us ) / 1000000.0, static_cast< unsigned >( m_startup_stages.stages( ) ),
		           static_cast< unsigned >( m_boot.presents( ) ), m_boot.percent( ) );
	}

	// the game's startup picture, drawn before the UI's first frame, shows the boot screen's background and mark.
	void LoadingPart::install_startup_picture( ) {
		const std::string        title  = m_client->ui_folder( ) + "/screens/boot/startup_title.png";
		const std::string        folder = m_client->user_data( ) + "/cache/startup";
		loading::startup_files_t files;

		if( !loading::prepare_startup_files( title, folder, files ) ) {
			m_client->require( false, "the game's startup picture stays: the client's couldn't be written to its "
			                          "cache folder, or its path isn't plain ASCII" );
			return;
		}

		if( m_startup_picture.install( files.m_background.c_str( ), files.m_title.c_str( ) ) )
			return;

		m_client->require(
		    false, ( std::string{ "the game's startup picture stays: " } + m_startup_picture.problem( ) ).c_str( ) );
	}

	// an engine start-up stage on the main thread: the startup picture's redirect, the boot screen's bar and the startup
	// film.
	void LoadingPart::startup_stage( const char* stage ) {
		m_startup_picture.stage( stage );
		m_boot.stage( stage );

		// the menu is next, unless a restart goes back to a map.
		const bool to_map = m_resumed && game_restart::plan( m_resume ).m_action == game_restart::action_t::start_map;
		if( !to_map && loading::boot_stage_percent( stage, 0 ) >= nearly_started_percent )
			prepare_splash_end( );

		// the picture is drawn: say how it went.
		if( std::strcmp( stage, startup_picture_end ) != 0 )
			return;

		const char* problem = m_startup_picture.problem( );

		early_log( "[p2sr] boot: startup picture: %u files the client's%s%s",
		           static_cast< unsigned >( m_startup_picture.redirected( ) ), problem ? "; " : "",
		           problem ? problem : "" );
	}

	// -- instant savestates --

	// the engine's memory has to be in the arena from its first allocation, so the hooks go in before the game is
	// loaded, or not at all. only in a start that asked for them (Practice mode's restart, or the boot step's question
	// after one): a session with them is never legal.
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

		// the next start through the boot step asks after a game with them, and only then.
		if( !game_restart::mark_instant( m_client->user_data( ), m_instant_session ) )
			early_log( "[p2sr] instant savestates: the next start can't know this one's: the user data folder couldn't "
			           "be written" );

		if( installed || !m_instant_start )
			return;

		// asked for, but they didn't go in: the savestates' row says so.
		m_instant_problem = std::string{ "instant savestates couldn't start: " } + error;
	}

	// one line that shows which of instant savestates' hooks this start has: none of them in a default start, and
	// tier0's allocator table as the game uses it, read now.
	void LoadingPart::print_instant_status( print_fn_t print, void* context ) const {
		const savestates::early_state_t state = savestates::early_state( );

		// the allocator table.
		char table[ 128 ];

		if( state.m_table_read )
			std::snprintf( table, sizeof( table ), "tier0's allocator table: %u of %u slots %s",
			               static_cast< unsigned >( state.m_foreign ? state.m_foreign : state.m_checked ),
			               static_cast< unsigned >( state.m_checked ),
			               state.m_foreign ? "point outside tier0 (patched)" : "are tier0's own (unpatched)" );
		else
			std::snprintf( table, sizeof( table ), "tier0's allocator %s",
			               state.m_allocator ? "goes to the arena" : "isn't hooked" );

		// the hooks, or why there are none.
		char line[ 400 ];

		if( state.m_attempted )
			std::snprintf(
			    line, sizeof( line ),
			    "[p2sr]   instant savestates: on this start, never legal: the system's memory and file calls, "
			    "the thread waits and the module guards are hooked; %s; the next start asks",
			    table );
		else
			std::snprintf( line, sizeof( line ),
			               "[p2sr]   instant savestates: off this start (%s): none of their hooks is installed; %s",
			               m_instant_problem.empty( ) ? "not chosen" : m_instant_problem.c_str( ), table );

		print( context, line );
	}

	// -- how a load looked, for the log --

	const char* LoadingPart::load_name( ) const {
		return m_loading.file( )[ 0 ] ? m_loading.file( ) : "load";
	}

	// frame by frame, only while the detail lines are on or a game test runs.
	bool LoadingPart::logs_frames( ) const {
		return console_details( ) || m_client->test_mode( );
	}

	// once per load, at its end: the traced presents one by one. each is its time from the trace's start in ms and how
	// opaque the covering screen was on it (1000 is fully), then "s" where it faded in over a still of the frame before
	// the load, and "*" for one off the arming thread.
	void LoadingPart::log_frames( const char* what ) {
		if( !logs_frames( ) )
			return;

		// a gap frame is one below 1000 without a still: the engine's own drawing showed through.
		const UiBackend&      backend = UiBackend::instance( );
		const present_stats_t stats   = backend.present_stats( );
		const std::size_t     count   = std::min< std::size_t >( stats.m_presents, PresentTrace::max_frames );

		early_log( "[p2sr] frames %s: %u presents, %u gap frames (below 1000 without a still), %u fading in over a "
		           "still, %u off the game thread",
		           what, static_cast< unsigned >( stats.m_presents ), static_cast< unsigned >( stats.m_uncovered ),
		           static_cast< unsigned >( stats.m_stilled ), static_cast< unsigned >( stats.m_other_thread ) );

		// then each present, a few to a line.
		for( std::size_t first = 0; first < count; first += entries_per_line ) {
			const std::size_t end = std::min( count, first + entries_per_line );
			char              line[ 400 ];
			std::size_t       used = 0;

			// used counts what an entry would have taken, so a full line ends the loop.
			for( std::size_t index = first; index < end && used < sizeof( line ); ++index ) {
				const present_frame_t frame = backend.present_frame( index );

				const int written = std::snprintf( line + used, sizeof( line ) - used, "%s+%.1f %u%s%s",
				                                   index == first ? "" : ", ", milliseconds( frame.m_us ),
				                                   static_cast< unsigned >( frame.m_opacity ), frame.m_still ? "s" : "",
				                                   frame.m_thread ? "*" : "" );

				used += written > 0 ? static_cast< std::size_t >( written ) : 0;
			}

			early_log( "[p2sr] frames %s #%u: %s", what, static_cast< unsigned >( first ), line );
		}
	}

	// a loading or boot screen's bar step by step, each step presented before the next: its largest step and longest
	// stand-still, then each step's time in ms, the bar and the engine's stage. gap_us is the load's longest gap
	// between the engine's progress calls, or -1.
	void LoadingPart::log_bar( const char* what, const loading::ProgressBar& bar, std::int64_t gap_us ) {
		if( !logs_frames( ) )
			return;

		// how it moved, over all.
		const loading::bar_sample_t* samples = bar.samples( );
		const std::size_t            count   = bar.sample_count( );
		const loading::bar_motion_t  motion  = bar.motion( );

		early_log( "[p2sr] bar %s: %u steps, largest step %.2f, longest still %.1f ms, longest engine gap %.1f ms",
		           what, static_cast< unsigned >( count ), static_cast< double >( motion.m_max_step ),
		           milliseconds( motion.m_max_still_us ), milliseconds( gap_us ) );

		// then each step, a few to a line.
		for( std::size_t first = 0; first < count; first += entries_per_line ) {
			const std::size_t end = std::min( count, first + entries_per_line );
			char              line[ 400 ];
			std::size_t       used = 0;

			// used counts what an entry would have taken, so a full line ends the loop.
			for( std::size_t index = first; index < end && used < sizeof( line ); ++index ) {
				const loading::bar_sample_t& sample = samples[ index ];

				const int written = std::snprintf( line + used, sizeof( line ) - used, "%s+%.1f %.2f s%d",
				                                   index == first ? "" : ", ", milliseconds( sample.m_us ),
				                                   static_cast< double >( sample.m_bar ),
				                                   static_cast< int >( sample.m_stage ) );

				used += written > 0 ? static_cast< std::size_t >( written ) : 0;
			}

			early_log( "[p2sr] bar %s #%u: %s", what, static_cast< unsigned >( first ), line );
		}
	}

	void LoadingPart::log_load( ) {
		UiBackend&                    backend = UiBackend::instance( );
		RenderHook&                   render  = m_client->game( ).m_render;
		const present_stats_t         stats   = backend.present_stats( );
		const loading::load_timing_t& timing  = m_loading.timing( );

		// the load is over: stop tracing, and the UI's own presents with it.
		backend.trace_presents( nullptr );
		log_frames( load_name( ) );
		render.set_load_presents( false );

		// the time between two presents, on average.
		double average_ms = 0.0;

		if( stats.m_presents > 1 )
			average_ms = milliseconds( stats.m_total_interval_us ) / static_cast< double >( stats.m_presents - 1 );

		// everything in one line.
		console_detail( "[p2sr] loading: presents %u, %u without the loading screen opaque, %u off the game thread; "
		                "first %.1f ms, first covered %.1f ms, interval avg %.1f ms max %.1f "
		                "ms; own presents %u taking %.1f ms; engine updates %u, longest gap %.1f ms; finished %.1f ms, "
		                "closed %.1f ms; still %u fading in, read in %.1f ms\n",
		                stats.m_presents, stats.m_uncovered, stats.m_other_thread, milliseconds( stats.m_first_us ),
		                milliseconds( stats.m_first_covered_us ), average_ms, milliseconds( stats.m_max_interval_us ),
		                render.load_presents( ), milliseconds( render.load_present_us( ) ), timing.m_updates,
		                milliseconds( timing.m_max_update_gap_us ), milliseconds( timing.m_finished_us ),
		                milliseconds( timing.m_closed_us ), stats.m_stilled, milliseconds( backend.still_us( ) ) );
	}
}
