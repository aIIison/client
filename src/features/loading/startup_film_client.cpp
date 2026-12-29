#include "startup_film_client.h"

#include "boot_screen.h"
#include "callback.h"
#include "client.h"
#include "client/game_part.h"
#include "clock.h"
#include "core_start.h"
#include "find_or_add.h"
#include "game_restart.h"
#include "loading_screen.h"
#include "menus/menu_screen.h"
#include "splash.h"
#include "startup_film.h"
#include "ui_backend.h"

#include <cstdint>

namespace p2sr::startup_film {
	namespace {
		// percent, hold, out and in: the game is silent under the film, and softly back when it is seen.
		constexpr const char* mute_command{ "soundfade 100 1000 0.25 0" };
		constexpr const char* unmute_command{ "soundfade 100 0 0 0.5" };

		// frames that what the film covers has to stand: a restart's map starts to load a frame after the menu showed.
		constexpr std::uint32_t settled_frames{ 10 };

		// what it covers is seen: the film is over within this.
		constexpr double last_seconds{ 1.0 };
	}

	StartupFilm::StartupFilm( ) : SelfAdding{ "startup_film", stage_t::menus } {
		after< menu::MenuScreen >( );
	}

	void StartupFilm::install( ) {
		// its row is there only where it can play.
		if( !os::splash_installed( Client::core_folder( ) ) )
			return;

		m_volume = find_or_add( config( ),
		                        { volume_setting, "client", "Menu", "Startup film volume",
		                          "How loud the film at the start is, on top of the master volume.", setting_type_t::integer,
		                          static_cast< double >( default_volume ), 0.0, 100.0, nullptr } );

		// the boot step or the game before this one started it.
		if( &client( ) != &g_client || !os::splash_plays( ) )
			return;

		if( events( ).add_listener< frame_event_t >( member_callback< &StartupFilm::on_frame >, this ) ) {
			UiBackend::instance( ).set_covered( true );
			UiBackend::instance( ).hold_toasts( true );
			get< menu::MenuScreen >( ).hold( );
			m_waits = true;
		}
	}

	bool StartupFilm::start( const char* caption ) {
		if( m_volume == invalid_setting || !plays( client( ).test_mode( ) ) )
			return false;

		float master = 1.0f;
		client( ).game( ).variable_value( master_volume, master );

		const std::int32_t volume = heard_volume( config( ).integer( m_volume ), master );
		if( !os::start_splash( Client::core_folder( ), client( ).user_data( ), volume, caption ) )
			return false;

		client( ).run_command( mute_command );
		return true;
	}

	// every frame until the film is over and the menu is there.
	void StartupFilm::on_frame( const frame_event_t& event ) {
		if( m_seen ) {
			const double since = steady_seconds( ) - m_ends;
			if( since < 0.0 )
				return;

			// its last pictures are see-through. one that is there for longer came to the screen only now.
			if( !os::splash_plays( ) )
				forget( );
			else if( since > last_seconds )
				os::close_splash( );

			return;
		}

		if( m_ends == 0.0 ) {
			if( m_frames++ == 0 )
				client( ).run_command( mute_command );

			if( os::splash_plays( ) && !ready( *event.m_state ) )
				return;

			end( *event.m_state );
		}

		// it ends early when Windows asks the player something.
		if( steady_seconds( ) < m_ends && os::splash_plays( ) )
			return;

		show_game( );
	}

	// whether what the player will see is there: the menu, the screen a restart went back to, or its map with the players
	// where they stood.
	bool StartupFilm::ready( const game_state_t& state ) {
		// a restart goes back from the menu; a map that the command line asked for comes in its place.
		const game_restart::GameRestart& restart = get< game_restart::GameRestart >( );
		const bool                       resumes = restart.waiting( ) && !state.m_map[ 0 ] && get< menu::MenuScreen >( ).on( );
		const bool                       returns = resumes || restart.placing( );
		const bool                       covered = get< loading::BootScreen >( ).showing( ) || get< loading::LoadingScreen >( ).showing( );
		const bool                       moving  = covered || state.m_loading || returns;

		m_settled_frames = moving ? 0 : m_settled_frames + 1;
		return m_settled_frames >= settled_frames;
	}

	void StartupFilm::nearly_ready( ) {
		if( m_waits )
			m_waits = !os::prepare_splash_end( );
	}

	void StartupFilm::end( const game_state_t& state ) {
		const float seconds = os::end_splash( );
		m_ends              = steady_seconds( ) + static_cast< double >( seconds );
		m_waits             = false;

		// a level waits for its player.
		if( state.m_map[ 0 ] && seconds > 0.0f )
			m_paused = client( ).run_command( "setpause nomsg" );

		early_log( "[p2sr] startup film: %s is ready under it after %u frames, and seen in %.2f s",
		           state.m_map[ 0 ] ? state.m_map : "the menu", static_cast< unsigned >( m_frames ),
		           static_cast< double >( seconds ) );
	}

	bool StartupFilm::fade_sound( const char* command ) {
		const bool covered = m_frames != 0 && !m_seen;
		return covered || client( ).run_command( command );
	}

	void StartupFilm::show_game( ) {
		if( m_paused )
			client( ).run_command( "unpause nomsg" );

		client( ).run_command( unmute_command );
		UiBackend::instance( ).set_covered( false );

		m_seen = true;
		m_ends = steady_seconds( ) + static_cast< double >( get< menu::MenuScreen >( ).arrive( ) );
	}

	void StartupFilm::forget( ) {
		UiBackend::instance( ).hold_toasts( false );
		events( ).remove_listener< frame_event_t >( member_callback< &StartupFilm::on_frame >, this );
	}
}
