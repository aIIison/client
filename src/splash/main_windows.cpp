#include "player_windows.h"
#include "taskbar.h"
#include "text_windows.h"
#include "window_windows.h"

#include <mfapi.h>
#include <shellapi.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>

// p2sr_splash.exe: the startup film, in a program of its own, so that a loading game never holds it up. p2sr.exe starts
// it, and so does a game before it restarts itself (os/splash.h).
namespace p2sr::splash {
	namespace {
		// as they stand on the command line. volumes are from 0 to 100 there.
		struct options_t {
			std::wstring m_film;
			std::wstring m_data;
			float        m_volume{ };
			DWORD        m_game{ };
			std::wstring m_caption;

			// only when it asks about instant savestates (question.h).
			bool          m_asks{ };
			menu_sounds_t m_menu;
		};

		// what a slider says is how loud something seems, not how strong the signal is.
		float read_volume( const wchar_t* text ) {
			const float volume = static_cast< float >( std::clamp( _wtoi( text ), 0, 100 ) ) / 100.0f;
			return volume * volume;
		}

		bool read_options( options_t& options ) {
			int             count{ };
			wchar_t** const arguments = CommandLineToArgvW( GetCommandLineW( ), &count );
			if( !arguments || ( count != 6 && count != 8 ) )
				return false;

			options.m_film    = arguments[ 1 ];
			options.m_data    = arguments[ 2 ];
			options.m_volume  = read_volume( arguments[ 3 ] );
			options.m_game    = std::wcstoul( arguments[ 4 ], nullptr, 10 );
			options.m_caption = arguments[ 5 ];
			options.m_asks    = count == 8;

			if( options.m_asks )
				options.m_menu = { os::to_utf8( arguments[ 6 ] ), read_volume( arguments[ 7 ] ) };

			LocalFree( arguments );

			return options.m_game != 0;
		}

		// one line per film, in the log folder.
		void write_log( const options_t& options, const std::string& line ) {
			FILE* file{ };
			if( _wfopen_s( &file, ( options.m_data + L"\\logs\\splash.log" ).c_str( ), L"a" ) != 0 || !file )
				return;

			SYSTEMTIME now{ };
			GetLocalTime( &now );
			std::fprintf( file, "%04d-%02d-%02d %02d:%02d:%02d %s\n", now.wYear, now.wMonth, now.wDay, now.wHour,
			              now.wMinute, now.wSecond, line.c_str( ) );
			std::fclose( file );
		}

		std::string play( const options_t& options ) {
			const ULONGLONG started = GetTickCount64( );

			Window window;
			Player player;
			player.open_files( options.m_film, options.m_volume, options.m_menu );

			if( !window.make_device( ) )
				return "no film: there is no graphics device for it";

			if( !player.open( window.device( ) ) )
				return "no film: its files couldn't be played";

			window_options_t place{ };
			place.m_place_file = options.m_data + L"\\cache\\splash_place";
			place.m_game       = options.m_game;
			place.m_caption    = os::to_utf8( options.m_caption );
			place.m_fonts      = os::to_utf8( options.m_film ) + "/../ui/theme/fonts";
			place.m_asks       = options.m_asks;
			if( !window.open( place ) )
				return "no film: its window couldn't be opened";

			const ULONGLONG ready = GetTickCount64( );
			window.run( player );

			const Window::numbers_t& numbers = window.numbers( );
			char                     line[ 240 ];
			std::snprintf( line, sizeof( line ),
			               "on screen after %llu ms; %d pictures shown, %d skipped, left at %d; longest gap %.1f ms; decoded %s, "
			               "paced by %s; %s; stood still for %.1f s",
			               ready - started, numbers.m_shown, numbers.m_skipped, numbers.m_left, numbers.m_longest,
			               player.on_graphics_card( ) ? "on the graphics card" : "on the processor",
			               numbers.m_composed ? "the screen" : "the clock",
			               numbers.m_captioned ? "with its text" : "without text", numbers.m_asked );

			return line;
		}
	}
}

int WINAPI wWinMain( HINSTANCE, HINSTANCE, PWSTR, int ) {
	using namespace p2sr::splash;

	options_t options{ };
	if( !read_options( options ) )
		return 2;

	// a question is on the taskbar, as the game is.
	p2sr::os::claim_taskbar_button( );

	// the game fills every core while it starts; the film needs little, but on time.
	SetPriorityClass( GetCurrentProcess( ), HIGH_PRIORITY_CLASS );
	SetProcessDpiAwarenessContext( DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 );

	if( FAILED( CoInitializeEx( nullptr, COINIT_MULTITHREADED ) ) || FAILED( MFStartup( MF_VERSION ) ) )
		return 1;

	write_log( options, play( options ) );
	MFShutdown( );

	return 0;
}
