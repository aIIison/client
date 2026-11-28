#include "bridge_logic.h"
#include "client.h"
#include "engine_signatures.h"
#include "interface_factory.h"
#include "interfaces/engine.h"
#include "module.h"
#include "os.h"
#include "test_mode.h"
#include "text_windows.h"
#include "ui_backend.h"
#include "user_data.h"
#include "version.h"
#include "vmt.h"

#include <Windows.h>
#include <shellapi.h>

#include <cstdarg>
#include <cwchar>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace p2sr {
	namespace {
		// the user data folder this run uses: the default until start-up has
		// read -p2sr_data.
		std::string g_user_data = os::user_data_folder( );

		// the engine console doesn't exist yet when the core loads, so the
		// first lines go to the debugger and to the boot log,
		// <user data>/logs/p2sr.log, which p2sr.exe opened.
		void early_log( const char* format, ... ) {
			char         line[ 1024 ]{ };
			std::va_list arguments;
			va_start( arguments, format );
			const std::size_t length = os::format_log_line( line, sizeof( line ), format, arguments );
			va_end( arguments );

			os::debug_print( line );
			if( !g_user_data.empty( ) )
				os::append_file( g_user_data + "/logs/p2sr.log", line, length );
		}

		std::string utf8( const wchar_t* text ) {
			return os::to_utf8( text, std::wcslen( text ) );
		}

		// the value after a switch on the game's command line; empty without it.
		std::string switch_value( const wchar_t* name ) {
			int       count{ };
			wchar_t** arguments = CommandLineToArgvW( GetCommandLineW( ), &count );
			if( !arguments )
				return { };

			std::string value;
			for( int index = 0; index + 1 < count; ++index ) {
				if( _wcsicmp( arguments[ index ], name ) == 0 ) {
					value = utf8( arguments[ index + 1 ] );
					break;
				}
			}
			LocalFree( arguments );
			return value;
		}

		// -p2sr_test <script>: its result goes to <user data>/logs/test.log,
		// which scripts/game_test.ps1 reads, and to the early log.
		std::string g_test_log;
		TestMode    g_test_mode;

		void test_log( const char* line ) {
			early_log( "%s", line );
			if( g_test_log.empty( ) )
				return;

			const std::string text = std::string( line ) + "\n";
			os::append_file( g_test_log, text.data( ), text.size( ) );
		}

		// a console command through the engine client, found once. It goes into
		// the engine's command buffer unrestricted (ClientCmd_Unrestricted,
		// slot 108, docs/re/test_mode.md) and runs at the engine's own point in
		// the frame, as if typed into the console. ClientCmd (slot 7) refuses
		// commands like map (FCVAR_CLIENTCMD_CAN_EXECUTE), and ExecuteClientCmd
		// would run them at once, inside the frame callback the test is
		// stepped from.
		constexpr std::size_t client_cmd_unrestricted_slot{ 108 };

		bool run_engine_command( const char* command ) {
			static sdk::IVEngineClient* client{ };
			if( !client ) {
				const Module engine{ game::portal2_engine_signatures( ).engine_module };
				if( !engine )
					return false;
				client = sdk::InterfaceFactory{ engine }.get< sdk::IVEngineClient >( );
			}
			if( !client )
				return false;
			using client_cmd_fn_t = void( P2SR_THISCALL* )( void*, const char* );
			vfunc< client_cmd_fn_t >( client, client_cmd_unrestricted_slot )( client, command );
			return true;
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
	if( !user_data_moved.empty( ) )
		p2sr::g_user_data = user_data_moved;
	const std::string user_data = p2sr::g_user_data;
	const bool        started   = p2sr::g_client.startup( { user_data.c_str( ), ( flags & 1 ) != 0 } );
	p2sr::early_log( started ? "[p2sr] client started" : "[p2sr] client couldn't start: no user data folder" );

	// a scripted in-game check, run from the frame event.
	if( const std::string script = p2sr::switch_value( L"-p2sr_test" ); started && !script.empty( ) ) {
		std::error_code error;
		std::filesystem::create_directories( std::filesystem::u8path( user_data + "/logs" ), error );
		p2sr::g_test_log = user_data + "/logs/test.log";
		std::filesystem::remove( std::filesystem::u8path( p2sr::g_test_log ), error );
		p2sr::g_test_mode.install( p2sr::g_client.events( ), script.c_str( ), &p2sr::test_log, &p2sr::run_engine_command );
	}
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
		p2sr::early_log( p2sr::os::find_module( "engine.dll" ) ? "[p2sr] loaded after engine" : "[p2sr] loaded before engine" );
	}

	return TRUE;
}
