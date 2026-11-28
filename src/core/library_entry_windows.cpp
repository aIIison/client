#include "bridge_logic.h"
#include "client.h"
#include "ui_backend.h"
#include "version.h"

#include <Windows.h>
#include <shellapi.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr {
	namespace {
		// the engine console doesn't exist yet when the core loads, so the
		// first lines go to the debugger and to the boot log,
		// %APPDATA%\P2SR Client\logs\p2sr.log, which p2sr.exe opened. the
		// core's own logging replaces this once os/ (#17) and the engine
		// bridge (#8) are in.
		void early_log( const char* text ) {
			SYSTEMTIME time{ };
			GetLocalTime( &time );
			char line[ 256 ]{ };
			std::snprintf( line, sizeof( line ), "%02u:%02u:%02u.%03u %s\n", time.wHour, time.wMinute, time.wSecond, time.wMilliseconds, text );
			OutputDebugStringA( line );

			wchar_t     path[ MAX_PATH ]{ };
			const DWORD length = GetEnvironmentVariableW( L"APPDATA", path, MAX_PATH );
			if( length == 0 || length + 32 >= MAX_PATH )
				return;
			wcscat_s( path, L"\\P2SR Client\\logs\\p2sr.log" );

			// append-only and shared, like p2sr.exe's own handle on the file.
			const HANDLE file = CreateFileW( path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr );
			if( file == INVALID_HANDLE_VALUE )
				return;

			DWORD written{ };
			WriteFile( file, line, static_cast< DWORD >( std::strlen( line ) ), &written, nullptr );
			CloseHandle( file );
		}
	}
}

namespace p2sr {
	namespace {
		// %APPDATA%\P2SR Client as UTF-8 with '/' separators; empty when
		// APPDATA isn't set.
		std::string user_data_folder( ) {
			wchar_t     path[ MAX_PATH ]{ };
			const DWORD length = GetEnvironmentVariableW( L"APPDATA", path, MAX_PATH );
			if( length == 0 || length + 16 >= MAX_PATH )
				return { };

			wcscat_s( path, L"\\P2SR Client" );
			const int   size = WideCharToMultiByte( CP_UTF8, 0, path, -1, nullptr, 0, nullptr, nullptr );
			std::string out( size > 0 ? static_cast< std::size_t >( size - 1 ) : 0, '\0' );
			if( size > 1 )
				WideCharToMultiByte( CP_UTF8, 0, path, -1, out.data( ), size, nullptr, nullptr );
			for( char& character : out ) {
				if( character == '\\' )
					character = '/';
			}

			return out;
		}

		std::string utf8( const wchar_t* text ) {
			const int   size = WideCharToMultiByte( CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr );
			std::string out( size > 0 ? static_cast< std::size_t >( size - 1 ) : 0, '\0' );
			if( size > 1 )
				WideCharToMultiByte( CP_UTF8, 0, text, -1, out.data( ), size, nullptr, nullptr );
			return out;
		}

		// -p2sr_data <path> on the game's command line moves the user data
		// folder, for tests and portable installs; '/' separators like the
		// default.
		std::string user_data_override( ) {
			int       count{ };
			wchar_t** arguments = CommandLineToArgvW( GetCommandLineW( ), &count );
			if( !arguments )
				return { };

			std::vector< std::string > owned;
			owned.reserve( static_cast< std::size_t >( count ) );
			for( int index = 0; index < count; ++index )
				owned.push_back( utf8( arguments[ index ] ) );
			LocalFree( arguments );

			std::vector< const char* > pointers;
			for( const std::string& argument : owned )
				pointers.push_back( argument.c_str( ) );

			const launch_options_t options = parse_launch_options( count, pointers.data( ) );
			std::string            out     = options.m_data ? options.m_data : "";
			for( char& character : out ) {
				if( character == '\\' )
					character = '/';
			}

			return out;
		}
	}
}

// p2sr.exe calls this after loading the core and before LauncherMain, on
// the main thread and outside the loader lock: the client's features install
// here, before any game module loads. 0 when the client can't start (no user
// data folder); the game still runs then.
// flags: 1 = -p2sr_safe, 2 = -p2sr_ui_test (open the UI test document).
extern "C" __declspec( dllexport ) int p2sr_core_start( int flags ) {
	const std::string user_data_moved = p2sr::user_data_override( );
	const std::string user_data       = user_data_moved.empty( ) ? p2sr::user_data_folder( ) : user_data_moved;
	const bool        started         = p2sr::g_client.startup( { user_data.c_str( ), ( flags & 1 ) != 0 } );
	p2sr::early_log( started ? "[p2sr] client started" : "[p2sr] client couldn't start: no user data folder" );
	if( started && ( flags & 2 ) ) {
		p2sr::g_client.ui( ).add_screen( "ui_test", "test/test.rml" );
		p2sr::g_client.ui( ).open( "ui_test" );

		// 5 seconds after the UI starts drawing, and 45 seconds after that,
		// the back buffer goes to logs/ui_test_1.bmp and ui_test_2.bmp, so a
		// test run can check the UI without looking at the screen. The gap
		// leaves time for a video mode change, to see the UI survive it.
		p2sr::UiBackend::instance( ).request_capture( ( user_data + "/logs/ui_test_1.bmp" ).c_str( ), 5000 );
		p2sr::UiBackend::instance( ).request_capture( ( user_data + "/logs/ui_test_2.bmp" ).c_str( ), 45000 );
	}

	return started ? 1 : 0;
}

// lets p2sr.exe check that it loaded the core from the same build.
extern "C" __declspec( dllexport ) const char* p2sr_core_version( ) {
	return p2sr::version( );
}

// the real start-up (Client::install_features) arrives with a later task;
// for now the core proves it is in the process before the engine.
BOOL WINAPI DllMain( HINSTANCE instance, DWORD reason, LPVOID reserved ) {
	static_cast< void >( reserved );
	if( reason == DLL_PROCESS_ATTACH ) {
		DisableThreadLibraryCalls( instance );
		// p2sr.exe loads the core before launcher.dll; if engine.dll is
		// already here, something else loaded us and the log says so.
		p2sr::early_log( GetModuleHandleW( L"engine.dll" ) ? "[p2sr] loaded after engine" : "[p2sr] loaded before engine" );
	}

	return TRUE;
}
