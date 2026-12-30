#include "boot_screen.h"

#include "client.h"
#include "client_callbacks.h"
#include "core_start.h"
#include "game_display.h"
#include "game_restart.h"
#include "load_log.h"
#include "loading_screen.h"
#include "menus/menu_screen.h"
#include "restart_cover.h"
#include "startup_files.h"
#include "startup_film_client.h"
#include "ui_backend.h"

#include <cstdint>
#include <cstring>
#include <string>

// the boot screen over the real game's start: from the UI's first frame to the menu, moved and presented by the engine's
// start-up stages until the engine runs frames.
namespace p2sr::loading {
	namespace {
		// a second or two before the menu is there: what the start has reached by then.
		constexpr std::int32_t nearly_started_percent{ 92 };

		void close_cover_window( void* ) {
			os::close_restart_cover( );
			early_log( "[p2sr] restart: the boot screen is on screen; the cover window closed" );
		}
	}

	void SwitchingScreen::install( ) {
		if( const std::string problem = get< GameDisplay >( ).ui_problem( document ); !problem.empty( ) )
			fail( problem );
		else if( !install( ui( ), events( ) ) )
			fail( "the UI refused its document or data" );
	}

	void BootScreen::install( ) {
		// only the real game boots.
		if( &client( ) != &g_client || !get< LoadingScreen >( ).value( ) )
			return;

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
		sources.m_presents      = component_callback< &GameDisplay::render, &RenderHook::set_load_presents >;

		// when it ends.
		sources.m_ready  = component_callback< &BootScreen::menu_ready >;
		sources.m_closed = component_callback< &BootScreen::boot_closed >;

		// a restart's cover hands its bar over and closes once this screen is on screen.
		sources.m_cover_percent = component_callback< &BootScreen::cover_bar >;
		sources.m_close_cover   = &close_cover_window;

		// every present the boot screen is on, for the frame-by-frame log.
		UiBackend::instance( ).trace_presents( screen_id );

		if( !install( sources, get< game_restart::GameRestart >( ).start_caption( ) ) ) {
			fail( "the UI refused its document or data" );
			return;
		}

		follow_start( );
	}

	// without the stages the startup picture's redirect has nothing to run from.
	void BootScreen::follow_start( ) {
		if( !m_stages.install( ) ) {
			const std::string problem = m_stages.problem( ) ? m_stages.problem( ) : "couldn't be watched";

			client( ).require(
			    false,
			    ( "the boot screen's bar moves only from the first frame: the engine's start-up stages " + problem )
			        .c_str( ) );

			return;
		}

		m_stages.set_listener( component_callback< &BootScreen::start_reached >, &client( ) );

		show_startup_picture( );
	}

	// where a restart's cover has its bar; below 0 without a cover. when it never showed, p2sr's log has the reason.
	float BootScreen::cover_bar( ) const {
		const float percent = os::restart_cover_percent( );
		if( percent < 0.0f && get< game_restart::GameRestart >( ).waiting( ) )
			early_log( "[p2sr] restart: no cover window answers" );

		return percent;
	}

	// the menu, or the screen a restart went back to; a map a restart goes back to takes over with its load.
	bool BootScreen::menu_ready( ) const {
		if( get< game_restart::GameRestart >( ).waiting( ) )
			return false;

		const menu::MenuScreen& menu = get< menu::MenuScreen >( );
		return menu.showing( ) || !menu.on( );
	}

	void BootScreen::boot_closed( std::int64_t shown_us ) {
		UiBackend::instance( ).trace_presents( nullptr );

		log_frames( client( ), "boot" );
		log_bar( client( ), "boot", progress_bar( ), -1 );

		early_log( "[p2sr] boot: the boot screen showed %.3f s, %u start-up stages, %u presented, the bar at %d%%",
		           static_cast< double >( shown_us ) / 1000000.0, static_cast< unsigned >( m_stages.stages( ) ),
		           static_cast< unsigned >( presents( ) ), percent( ) );
	}

	// the game's startup picture, drawn before the UI's first frame, shows the boot screen's background and mark.
	void BootScreen::show_startup_picture( ) {
		const std::string title  = client( ).ui_folder( ) + "/screens/boot/startup_title.png";
		const std::string folder = client( ).user_data( ) + "/cache/startup";
		startup_files_t   files;

		if( !prepare_startup_files( title, folder, files ) ) {
			client( ).require( false, "the game's startup picture stays: the client's couldn't be written to its "
			                          "cache folder, or its path isn't plain ASCII" );
			return;
		}

		if( m_picture.install( files.m_background.c_str( ), files.m_title.c_str( ) ) )
			return;

		client( ).require(
		    false, ( std::string{ "the game's startup picture stays: " } + m_picture.problem( ) ).c_str( ) );
	}

	// an engine start-up stage on the main thread: the startup picture's redirect, the boot screen's bar and the startup
	// film.
	void BootScreen::start_reached( const char* stage ) {
		m_picture.stage( stage );
		this->stage( stage );

		// the menu is next, unless a restart goes back to a map.
		if( boot_stage_percent( stage, 0 ) >= nearly_started_percent && !get< game_restart::GameRestart >( ).goes_to_map( ) )
			get< startup_film::StartupFilm >( ).nearly_ready( );

		// the picture is drawn: say how it went.
		if( std::strcmp( stage, startup_picture_end ) != 0 )
			return;

		const char* problem = m_picture.problem( );

		early_log( "[p2sr] boot: startup picture: %u files the client's%s%s",
		           static_cast< unsigned >( m_picture.redirected( ) ), problem ? "; " : "",
		           problem ? problem : "" );
	}
}
