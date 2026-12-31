#include "loading_screen.h"

#include "boot_screen.h"
#include "challenge_mode/cm_model.h"
#include "client.h"
#include "client_callbacks.h"
#include "console.h"
#include "display_format.h"
#include "fullgame/fullgame.h"
#include "game_display.h"
#include "hide_stock_menu.h"
#include "load_hooks.h"
#include "load_log.h"
#include "match_lobby.h"
#include "menus/game_menu.h"
#include "report.h"
#include "startup_film_client.h"
#include "ui_backend.h"
#include "workshop/local_maps.h"

#include <cstddef>
#include <cstdint>
#include <string>

// the loading screen over every load of the game: what the load hooks tell it, and what it asks of the client. frames
// don't run meanwhile.
namespace p2sr::loading {
	namespace {
		// a second or two before a resumed map is there: what its load has reached by then.
		constexpr std::int32_t nearly_loaded_percent{ 50 };

		double milliseconds( std::int64_t microseconds ) noexcept {
			return static_cast< double >( microseconds ) / 1000.0;
		}
	}

	void LoadingScreen::install( ) {
		// its row switches it on.
		set_enabled( false );

		// a load tells the game its map and the stock front end what shows, without this screen too.
		load_listener_t listener{ };
		listener.m_started  = component_callback< &LoadingScreen::load_started >;
		listener.m_progress = component_callback< &LoadingScreen::load_progress >;
		listener.m_finished = component_callback< &LoadingScreen::load_finished >;
		listener.m_context  = &client( );

		if( !get< LoadHooks >( ).add_listener( listener ) ) {
			fail( "there is no room for its load listener" );
			return;
		}

		if( const std::string problem = get< GameDisplay >( ).ui_problem( document ); !problem.empty( ) ) {
			fail( problem );
			return;
		}

		// what the screen works with.
		sources_t sources{ };
		sources.m_ui      = &ui( );
		sources.m_events  = &events( );
		sources.m_context = &client( );

		// drawing it while the engine runs no frames.
		sources.m_present       = &present_screen;
		sources.m_presents_seen = &presents_seen;

		// when the level's first picture shows.
		sources.m_pictures    = component_callback< &GameDisplay::render, &RenderHook::pictures >;
		sources.m_shown_since = component_callback< &GameDisplay::render, &RenderHook::shown_since >;

		// the fullgame run's time it shows, and what happens when it closes.
		sources.m_run_time = component_callback< &LoadingScreen::run_time_text >;
		sources.m_closed   = component_callback< &LoadingScreen::load_closed >;
		sources.m_settled  = component_callback< &LoadingScreen::bar_settled >;

		// the way out of a coop load that hangs.
		sources.m_leave = component_callback< &LoadingScreen::leave_load >;

		// a workshop map's name and picture.
		sources.m_names   = get< workshop::LocalMaps >( ).names( );
		sources.m_picture = component_callback< &workshop::LocalMaps::picture >;

		if( !install( sources ) )
			fail( "the UI refused its document or data" );
	}

	// a fullgame run's time, standing still under load removal.
	bool LoadingScreen::run_time_text( char* text, std::size_t size ) const {
		const fullgame::Timer& run = get< fullgame::Timer >( );

		if( run.state( ) != timer::timer_state_t::running )
			return false;

		display::format_time( run.ticks( ), text, size, run.interval_per_tick( ) );
		return true;
	}

	// -- a load --

	// the loading screen covers the load, or the stock one draws.
	void LoadingScreen::load_started( const char* level, bool local_server ) {
		// a load straight from the start (a restart's map) takes over from the boot screen: the loading screen opens
		// opaque on the same frame the boot screen fades under it.
		get< BootScreen >( ).hand_over( );

		game( ).search_paths( ).load_began( level, cm::coop_map( level ) );

		if( local_server && level )
			tell_coop_map( level );

		HideStockMenu& stock_menu = get< HideStockMenu >( );
		const bool     hidden     = stock_menu.hiding( );

		// a guest's first load has no name, but its lobby knows the map.
		const char* const map   = level || local_server ? level : get< MatchLobby >( ).joined_workshop_map( );
		const bool        shown = begin( map, local_server );

		m_last_load = shown ? "client" : "stock";

		// its presents are traced, and the UI presents on its own while the engine runs no frames.
		UiBackend::instance( ).trace_presents( shown ? screen_id : nullptr );
		get< GameDisplay >( ).render( ).set_load_presents( shown );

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

	void LoadingScreen::report( Report& report ) const {
		report.state( "loading_screen", state_word( ) );
		report.value( "last_load", m_last_load );
		report.value( "workshop_map_for_two", m_told_coop );
	}

	// the game tells a coop map by its name, which a workshop map doesn't have. what was told goes with the next map.
	void LoadingScreen::tell_coop_map( const char* level ) {
		const bool coop = get< workshop::LocalMaps >( ).coop( level );

		if( coop || m_told_coop ) {
			game( ).set_community_coop( coop );

			// a guest is sent the text, which only the console keeps in step.
			client( ).run_command( coop ? "cm_is_current_community_map_coop 1" : "cm_is_current_community_map_coop 0" );
		}

		m_told_coop = coop;
	}

	// a stage of a level's load: the bar, and the startup film.
	void LoadingScreen::load_progress( std::int32_t stage ) {
		progress( stage );

		if( stage_percent( stage, true, 0 ) >= nearly_loaded_percent )
			get< startup_film::StartupFilm >( ).nearly_ready( );
	}

	void LoadingScreen::load_finished( ) {
		finish( );
		game( ).search_paths( ).load_ended( );
		get< GameDisplay >( ).render( ).set_load_presents( false );
		console_detail( "[p2sr] loading: finished\n" );
	}

	// off the server, and out of the session too: the game may still be in it, and a new invite needs it gone.
	void LoadingScreen::leave_load( ) {
		console_detail( "[p2sr] loading: the player left a load that hangs\n" );
		get< menu::GameMenu >( ).leave_map( );
		get< MatchLobby >( ).leave( );
	}

	void LoadingScreen::load_closed( ) {
		get< HideStockMenu >( ).release_load( );

		UiBackend&            backend = UiBackend::instance( );
		RenderHook&           render  = get< GameDisplay >( ).render( );
		const present_stats_t stats   = backend.present_stats( );
		const load_timing_t&  timing  = m_timing;

		// the load is over: stop tracing, and the UI's own presents with it.
		backend.trace_presents( nullptr );
		log_frames( client( ), load_name( ) );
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

	// the bar is full and its steps are all in.
	void LoadingScreen::bar_settled( ) {
		log_bar( client( ), load_name( ), progress_bar( ), timing( ).m_max_update_gap_us );
	}
}
