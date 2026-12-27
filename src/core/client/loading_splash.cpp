#include "loading_part.h"

#include "clock.h"
#include "core_start.h"
#include "find_or_add.h"
#include "loading/startup_film.h"
#include "menus_part.h"
#include "splash.h"
#include "ui_backend.h"

#include <cstdint>

// the startup film (os/splash.h) over the game's start and over a restart: what lies under it stands still and silent
// until it is seen. a level's own loads have nothing to do with it.
namespace p2sr {

	namespace {
		// percent, hold, out and in: the game is silent under the film, and softly back when it is seen.
		constexpr const char* mute_command{ "soundfade 100 1000 0.25 0" };
		constexpr const char* unmute_command{ "soundfade 100 0 0 0.5" };

		// frames that what the film covers has to stand: a restart's map starts to load a frame after the menu showed.
		constexpr std::uint32_t settled_frames{ 10 };

		// what it covers is seen: the film is over within this.
		constexpr double last_seconds{ 1.0 };
	}

	void LoadingPart::install_splash( ) {
		// its rows are there only where it can play.
		if( !os::splash_installed( Client::core_folder( ) ) )
			return;

		const startup_film::choice_t defaults;

		m_film_on = find_or_add( m_client->config( ),
		                         { startup_film::toggle_setting, "client", "Menu", "Startup film",
		                           "Plays when the game starts and when instant savestates are switched.",
		                           setting_type_t::toggle, defaults.m_on ? 1.0 : 0.0, 0.0, 1.0, nullptr } );

		m_film_volume = find_or_add( m_client->config( ),
		                             { startup_film::volume_setting, "client", "Menu", "Startup film volume",
		                               "In percent. 0 is silent.", setting_type_t::integer,
		                               static_cast< double >( defaults.m_volume ), 0.0, 100.0, nullptr } );

		// the boot step or the game before this one started it.
		if( m_client != &g_client || !os::splash_plays( ) )
			return;

		if( m_client->events( ).add_listener< frame_event_t >( loading_callback< &LoadingPart::splash_frame >,
		                                                       m_client ) ) {
			UiBackend::instance( ).set_covered( true );
			UiBackend::instance( ).hold_toasts( true );
			m_client->menus( ).m_menu.hold( );
			m_splash_waits = true;
		}
	}

	// a restart's film starts in the game that ends. false when it is off or can't play.
	bool LoadingPart::start_splash( ) {
		const Config& config = m_client->config( );
		if( m_film_on == invalid_setting || !config.toggle( m_film_on ) )
			return false;

		if( !os::start_splash( Client::core_folder( ), m_client->user_data( ), config.integer( m_film_volume ) ) )
			return false;

		m_client->run_command( mute_command );
		return true;
	}

	// every frame until the film is over and the menu is there.
	void LoadingPart::splash_frame( const frame_event_t& event ) {
		if( m_splash_seen ) {
			const double since = steady_seconds( ) - m_splash_ends;
			if( since < 0.0 )
				return;

			// its last pictures are see-through. one that is there for longer came to the screen only now.
			if( !os::splash_plays( ) )
				forget_splash( );
			else if( since > last_seconds )
				os::close_splash( );

			return;
		}

		if( m_splash_ends == 0.0 ) {
			if( m_splash_frames++ == 0 )
				m_client->run_command( mute_command );

			if( os::splash_plays( ) && !splash_ready( *event.m_state ) )
				return;

			end_splash( *event.m_state );
		}

		// it ends early when Windows asks the player something.
		if( steady_seconds( ) < m_splash_ends && os::splash_plays( ) )
			return;

		show_under_splash( );
	}

	// whether what the player will see is there: the menu, the screen a restart went back to, or its map with the players
	// where they stood.
	bool LoadingPart::splash_ready( const game_state_t& state ) {
		// a restart goes back from the menu; a map that the command line asked for comes in its place.
		const bool resumes = m_resumed && !state.m_map[ 0 ] && m_client->feature_active( feature_t::main_menu );
		const bool moving  = m_boot.showing( ) || m_loading.showing( ) || state.m_loading || resumes || m_placing;

		m_settled_frames = moving ? 0 : m_settled_frames + 1;
		return m_settled_frames >= settled_frames;
	}

	// a second or two before that: the film begins to leave, and hangs in the air until it really is there.
	void LoadingPart::prepare_splash_end( ) {
		if( m_splash_waits )
			m_splash_waits = !os::prepare_splash_end( );
	}

	void LoadingPart::end_splash( const game_state_t& state ) {
		const float seconds = os::end_splash( );
		m_splash_ends       = steady_seconds( ) + static_cast< double >( seconds );
		m_splash_waits      = false;

		// a level waits for its player.
		if( state.m_map[ 0 ] && seconds > 0.0f )
			m_splash_paused = m_client->run_command( "setpause nomsg" );

		early_log( "[p2sr] startup film: %s is ready under it after %u frames, and seen in %.2f s",
		           state.m_map[ 0 ] ? state.m_map : "the menu", static_cast< unsigned >( m_splash_frames ),
		           static_cast< double >( seconds ) );
	}

	// under the film the game stays silent, and the film's end brings the sound back.
	bool LoadingPart::fade_sound( const char* command ) {
		const bool covered = m_splash_frames != 0 && !m_splash_seen;
		return covered || m_client->run_command( command );
	}

	void LoadingPart::show_under_splash( ) {
		if( m_splash_paused )
			m_client->run_command( "unpause nomsg" );

		m_client->run_command( unmute_command );
		UiBackend::instance( ).set_covered( false );

		m_splash_seen = true;
		m_splash_ends = steady_seconds( ) + static_cast< double >( m_client->menus( ).m_menu.arrive( ) );
	}

	void LoadingPart::forget_splash( ) {
		UiBackend::instance( ).hold_toasts( false );
		m_client->events( ).remove_listener< frame_event_t >( loading_callback< &LoadingPart::splash_frame >,
		                                                      m_client );
	}
}
