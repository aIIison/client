#include "clock.h"
#include "player_linux.h"
#include "splash_messages_linux.h"
#include "user_data.h"
#include "window_linux.h"
#include "x11_linux.h"

#include <signal.h>
#include <sys/types.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>

// p2sr_splash: the startup film, in a program of its own, so that a loading game never holds it up. p2sr starts it, and
// so does a game before it restarts itself (os/splash_linux.cpp).
namespace p2sr::splash {
	namespace {
		// as they stand on the command line. volumes are from 0 to 100 there.
		struct options_t {
			std::string m_film;
			std::string m_data;
			float       m_volume{ };
			pid_t       m_game{ };
			std::string m_caption;

			// only when it asks about instant savestates (question.h).
			bool          m_asks{ };
			menu_sounds_t m_menu;
		};

		// what a slider says is how loud something seems, not how strong the signal is.
		float read_volume( const char* text ) {
			const float volume = static_cast< float >( std::clamp( std::atoi( text ), 0, 100 ) ) / 100.0f;
			return volume * volume;
		}

		bool read_options( int count, char** arguments, options_t& options ) {
			if( count != 6 && count != 8 )
				return false;

			options.m_film    = arguments[ 1 ];
			options.m_data    = arguments[ 2 ];
			options.m_volume  = read_volume( arguments[ 3 ] );
			options.m_game    = static_cast< pid_t >( std::strtol( arguments[ 4 ], nullptr, 10 ) );
			options.m_caption = arguments[ 5 ];
			options.m_asks    = count == 8;

			if( options.m_asks )
				options.m_menu = { arguments[ 6 ], read_volume( arguments[ 7 ] ) };

			return options.m_game > 0;
		}

		// the game may have blocked or ignored signals, and a new process inherits that.
		void limit_life( ) {
			sigset_t none;
			sigemptyset( &none );
			sigprocmask( SIG_SETMASK, &none, nullptr );
			signal( SIGALRM, SIG_DFL );
			signal( SIGTERM, SIG_DFL );

			// whoever started it may have stopped waiting for it.
			signal( SIGPIPE, SIG_IGN );
			alarm( longest_life_seconds );
		}

		// one line per film, in the log folder.
		void write_log( const options_t& options, const std::string& line ) {
			const std::time_t now = std::time( nullptr );
			std::tm           local{ };
			localtime_r( &now, &local );

			char time[ 32 ];
			std::strftime( time, sizeof( time ), "%Y-%m-%d %H:%M:%S ", &local );

			const std::string text = time + line + "\n";
			os::append_file( options.m_data + "/logs/splash.log", text.data( ), text.size( ) );
		}

		// tells whoever started the film that it plays. false once nobody waits for that any more.
		bool report( ) {
			const bool heard = write( os::splash_message::report_file, "1", 1 ) == 1;
			close( os::splash_message::report_file );

			return heard;
		}

		std::string play( const options_t& options ) {
			const double started = steady_seconds( );

			Display           display;
			const std::string problem = display.open( );
			if( !problem.empty( ) )
				return "no film: " + problem;

			Player player;
			if( !player.open( options.m_film ) )
				return player.problem( ).empty( ) ? "no film: no decoder for it" : "no film: " + player.problem( );

			if( !report( ) )
				return "no film: it was too late";

			Window           window{ display };
			window_options_t place{ };
			place.m_place_file = options.m_data + "/cache/splash_place";
			place.m_game       = options.m_game;
			place.m_caption    = options.m_caption;
			place.m_fonts      = options.m_film + "/../ui/theme/fonts";
			place.m_asks       = options.m_asks;
			if( !window.open( place ) )
				return "no film: its window couldn't be opened";

			if( !player.start( options.m_volume, options.m_menu ) )
				return "no film: its pictures couldn't be decoded";

			const double ready = steady_seconds( );
			window.run( player );

			const Window::numbers_t& numbers = window.numbers( );
			char                     line[ 280 ];
			std::snprintf( line, sizeof( line ),
			               "on screen after %.0f ms; %d pictures shown, %d skipped, left at %d; longest gap %.1f ms; decoded "
			               "%s, paced by %s, %d draws; %s; stood still for %.1f s",
			               ( ready - started ) * 1000.0, numbers.m_shown, numbers.m_skipped, numbers.m_left, numbers.m_longest,
			               player.decoder( ).c_str( ),
			               numbers.m_waited * 2 > numbers.m_draws ? "the screen" : "the clock", numbers.m_draws,
			               numbers.m_captioned ? "with its text" : "without text", numbers.m_asked );

			return line;
		}
	}
}

int main( int count, char** arguments ) {
	using namespace p2sr::splash;

	options_t options;
	if( !read_options( count, arguments, options ) )
		return 2;

	limit_life( );
	write_log( options, play( options ) );

	return 0;
}
