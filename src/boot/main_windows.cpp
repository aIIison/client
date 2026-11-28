#include "boot_hooks.h"
#include "boot_launch.h"
#include "boot_log.h"
#include "boot_text.h"
#include "text.h"

#include <Windows.h>

#include <cstring>
#include <string>
#include <vector>

// p2sr.exe: does what portal2.exe does before LauncherMain (docs/re/loader.md),
// from its own folder outside the game, with the core loaded first. Steam
// starts it as "<client>\p2sr.exe" "<game>\portal2.exe" <game arguments>.
namespace p2sr::boot {
	namespace {
		// bin/launcher.dll's export. the caller cleans the stack (cdecl,
		// WINAPIV), and only the instance is used: the command line comes from
		// GetCommandLineA.
		using launcher_main_fn_t = int( WINAPIV* )( HINSTANCE instance, HINSTANCE previous, LPSTR command_line, int show );

		// p2sr_core.dll's version export, to catch a core from another build.
		using core_version_fn_t = const char*(WINAPIV*)( );

		constexpr const wchar_t* dialog_title = L"P2SR Client";

		// a reason the game can't start: logged, shown in one dialog, and the
		// boot step exits before the game has started.
		int fail( std::string message ) {
			// one log line per failure: the dialog's paragraphs become spaces.
			std::string line = message;
			for( char& value : line )
				if( value == '\n' )
					value = ' ';
			write_log( "[p2sr] boot failed: %s", line.c_str( ) );
			if( !log_path( ).empty( ) )
				message += "\n\nThe log is at " + log_path( ) + ".";
			MessageBoxW( nullptr, to_wide( message ).c_str( ), dialog_title, MB_OK | MB_ICONERROR );

			return 1;
		}

		bool file_exists( const std::string& path ) {
			const DWORD attributes = GetFileAttributesW( to_wide( path ).c_str( ) );

			return attributes != INVALID_FILE_ATTRIBUTES && !( attributes & FILE_ATTRIBUTE_DIRECTORY );
		}

		// an absolute path with \ separators and no . or .. parts.
		std::string full_path( const std::string& path ) {
			const std::wstring wide   = to_wide( path );
			const DWORD        length = GetFullPathNameW( wide.c_str( ), 0, nullptr, nullptr );
			if( length == 0 )
				return path;

			std::wstring buffer( length, L'\0' );
			const DWORD  written = GetFullPathNameW( wide.c_str( ), length, buffer.data( ), nullptr );
			if( written == 0 || written >= length )
				return path;
			buffer.resize( written );

			// a root like C:\ keeps its separator; anything longer drops a trailing one.
			if( buffer.size( ) > 3 && buffer.back( ) == L'\\' )
				buffer.pop_back( );

			return to_utf8( buffer );
		}

		std::string module_path( HMODULE module ) {
			std::wstring buffer( 32768, L'\0' );
			const DWORD  length = GetModuleFileNameW( module, buffer.data( ), static_cast< DWORD >( buffer.size( ) ) );
			if( length == 0 || length >= buffer.size( ) )
				return { };
			buffer.resize( length );

			return to_utf8( buffer );
		}

		// a small text file Steam keeps; anything over 4 MB isn't one.
		bool read_file( const std::string& path, std::string& contents ) {
			const HANDLE file = CreateFileW( to_wide( path ).c_str( ), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr );
			if( file == INVALID_HANDLE_VALUE )
				return false;

			LARGE_INTEGER size{ };
			bool          ok = GetFileSizeEx( file, &size ) && size.QuadPart <= 4 * 1024 * 1024;
			if( ok ) {
				contents.resize( static_cast< std::size_t >( size.QuadPart ) );
				DWORD read{ };
				ok = contents.empty( ) || ( ReadFile( file, contents.data( ), static_cast< DWORD >( contents.size( ) ), &read, nullptr ) && read == contents.size( ) );
			}
			CloseHandle( file );

			return ok;
		}

		// a folder the game can start from: portal2.exe and bin\launcher.dll.
		bool game_root( const std::string& root ) {
			return file_exists( root + "\\" + game_executable_name ) && file_exists( root + "\\bin\\launcher.dll" );
		}

		std::string registry_text( HKEY root, const wchar_t* key, const wchar_t* value ) {
			wchar_t buffer[ MAX_PATH * 2 ]{ };
			DWORD   size = sizeof( buffer );
			if( RegGetValueW( root, key, value, RRF_RT_REG_SZ, nullptr, buffer, &size ) != ERROR_SUCCESS )
				return { };

			return to_utf8( buffer );
		}

		// Steam's own folder, from the user's registry, else the machine's.
		std::string steam_folder( ) {
			std::string folder = registry_text( HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath" );
			if( folder.empty( ) )
				folder = registry_text( HKEY_LOCAL_MACHINE, L"SOFTWARE\\Valve\\Steam", L"InstallPath" );
			if( folder.empty( ) )
				return { };

			return full_path( folder );
		}

		// Portal 2's folder in Steam's libraries, for when p2sr.exe is started
		// without the game's path.
		std::string find_game_in_steam( ) {
			const std::string steam = steam_folder( );
			if( steam.empty( ) ) {
				write_log( "[p2sr] Steam's folder isn't in the registry" );
				return { };
			}

			std::vector< std::string > libraries{ steam };
			for( const char* file : { "\\steamapps\\libraryfolders.vdf", "\\config\\libraryfolders.vdf" } ) {
				std::string text;
				if( !read_file( steam + file, text ) )
					continue;

				for( const std::string& folder : steam_library_folders( text ) ) {
					const std::string library = full_path( folder );
					bool              known   = false;
					for( const std::string& other : libraries )
						known = known || CompareStringOrdinal( to_wide( other ).c_str( ), -1, to_wide( library ).c_str( ), -1, TRUE ) == CSTR_EQUAL;
					if( !known )
						libraries.push_back( library );
				}
			}

			// the app manifest says which library holds the game and its folder name.
			const std::string manifest_name = std::string{ "\\steamapps\\appmanifest_" } + game_app_id + ".acf";
			for( const std::string& library : libraries ) {
				std::string manifest;
				if( !read_file( library + manifest_name, manifest ) )
					continue;

				std::string install_dir = steam_install_dir( manifest );
				if( install_dir.empty( ) )
					install_dir = "Portal 2";
				const std::string root = library + "\\steamapps\\common\\" + install_dir;
				if( game_root( root ) )
					return root;

				write_log( "[p2sr] %s lists Portal 2 in %s, but the game isn't there", ( library + manifest_name ).c_str( ), root.c_str( ) );
			}

			// no usable manifest: try the default folder name in every library.
			for( const std::string& library : libraries ) {
				const std::string root = library + "\\steamapps\\common\\Portal 2";
				if( game_root( root ) )
					return root;
			}

			write_log( "[p2sr] Portal 2 isn't in any of Steam's %u libraries", static_cast< unsigned >( libraries.size( ) ) );
			return { };
		}

		// portal2.exe puts <root>\bin\ in front of PATH, so launcher.dll's
		// dependencies and the modules the engine loads by name resolve there.
		bool prepend_path( const std::string& root ) {
			const std::wstring bin    = to_wide( root + "\\bin\\" );
			const DWORD        length = GetEnvironmentVariableW( L"PATH", nullptr, 0 );
			std::wstring       path( length, L'\0' );
			if( length > 0 )
				path.resize( GetEnvironmentVariableW( L"PATH", path.data( ), length ) );

			return SetEnvironmentVariableW( L"PATH", ( bin + L";" + path ).c_str( ) ) != FALSE;
		}

		// sets a variable only when whoever started us didn't.
		void set_default_environment( const wchar_t* name, const std::string& value ) {
			if( GetEnvironmentVariableW( name, nullptr, 0 ) == 0 )
				SetEnvironmentVariableW( name, to_wide( value ).c_str( ) );
		}

		int boot( HINSTANCE instance, int show ) {
			open_log( );
			write_log( "[p2sr] p2sr.exe %s starting", P2SR_VERSION );

			// read before the hooks go in; afterwards these report the game.
			const std::string own_command_line = to_utf8( GetCommandLineW( ) );
			const std::string own_path         = module_path( nullptr );
			const std::string client_folder    = folder_of( own_path );
			write_log( "[p2sr] command line: %s", own_command_line.c_str( ) );
			if( client_folder.empty( ) )
				return fail( "p2sr.exe couldn't find its own folder." );

			// the game folder: from %command% when Steam passed it, else from
			// Steam's libraries.
			const launch_t launch = parse_launch( own_command_line );
			std::string    root;
			if( !launch.m_game_executable.empty( ) ) {
				const std::string executable = full_path( launch.m_game_executable );
				root                         = folder_of( executable );
				if( !file_exists( executable ) )
					return fail( "P2SR Client was asked to start " + executable + ", but that file doesn't exist.\n\nCheck that Portal 2 is installed, then start it from Steam again." );
				if( !game_root( root ) )
					return fail( root + " has no bin\\launcher.dll.\n\nVerify the integrity of the game files in Steam: Portal 2, Properties, Installed Files." );
				write_log( "[p2sr] game folder from the command line: %s", root.c_str( ) );
			} else {
				root = find_game_in_steam( );
				if( root.empty( ) )
					return fail( "Portal 2 wasn't found.\n\nStart P2SR Client from Steam. Set this as Portal 2's launch option (Properties, General, Launch Options):\n\n\"" + own_path + "\" %command%" );
				write_log( "[p2sr] game folder from Steam's libraries: %s", root.c_str( ) );
			}

			const std::string core_path = client_folder + "\\p2sr_core.dll";
			if( !file_exists( core_path ) )
				return fail( "p2sr_core.dll is missing from " + client_folder + ".\n\nReinstall P2SR Client; p2sr.exe and p2sr_core.dll belong in the same folder." );

			// what the game sees: its own executable and our arguments.
			const std::string game_executable = root + "\\" + game_executable_name;
			const std::string game_arguments  = with_default_switches( launch.m_game_arguments );
			const std::string game_line       = game_command_line( game_executable, launch.m_game_arguments );
			write_log( "[p2sr] game command line: %s", game_line.c_str( ) );

			std::string error;
			if( !install_game_identity( game_executable, game_line, error ) )
				return fail( "P2SR Client couldn't prepare the game process: " + error + "." );

			// the process state portal2.exe would have. none of it touches the
			// game folder: PATH and the DLL directory make <root>\bin and
			// <root> (portal2.exe's own folder) searched for modules, the
			// working directory is the one Steam gives the game, and the app
			// id tells steam_api which game this is when Steam didn't start
			// us, without a steam_appid.txt of ours in the game folder.
			if( !prepend_path( root ) )
				return fail( "P2SR Client couldn't set PATH: " + system_error_text( GetLastError( ) ) + "." );
			if( !SetDllDirectoryW( to_wide( root ).c_str( ) ) )
				return fail( "P2SR Client couldn't add the game folder to the DLL search path: " + system_error_text( GetLastError( ) ) + "." );
			if( !SetCurrentDirectoryW( to_wide( root ).c_str( ) ) )
				return fail( "P2SR Client couldn't switch to the game folder " + root + ": " + system_error_text( GetLastError( ) ) + "." );
			set_default_environment( L"SteamAppId", game_app_id );
			set_default_environment( L"SteamGameId", game_app_id );

			log_module_loads( );

			// the core goes first, so it is in place before any game module.
			const HMODULE core = LoadLibraryExW( to_wide( core_path ).c_str( ), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH );
			if( !core )
				return fail( "p2sr_core.dll couldn't be loaded from " + client_folder + ": " + system_error_text( GetLastError( ) ) + ".\n\nReinstall P2SR Client." );

			const auto  core_version = reinterpret_cast< core_version_fn_t >( GetProcAddress( core, "p2sr_core_version" ) );
			const char* version      = core_version ? core_version( ) : nullptr;
			if( !version )
				return fail( core_path + " isn't a P2SR Client core library.\n\nReinstall P2SR Client." );
			if( std::strcmp( version, P2SR_VERSION ) != 0 )
				return fail( std::string{ "p2sr_core.dll is version " } + version + ", but p2sr.exe is version " + P2SR_VERSION + ".\n\nReinstall P2SR Client so both come from the same build." );
			write_log( "[p2sr] core %s loaded", version );

			// install the client's features now, before any game module.
			using core_start_fn_t = int( WINAPIV* )( int flags );
			const auto core_start = reinterpret_cast< core_start_fn_t >( GetProcAddress( core, "p2sr_core_start" ) );
			const int  flags      = ( game_arguments.find( "-p2sr_safe" ) != std::string::npos ? 1 : 0 ) | ( game_arguments.find( "-p2sr_ui_test" ) != std::string::npos ? 2 : 0 );
			if( !core_start || !core_start( flags ) )
				write_log( "[p2sr] the client didn't start; the game runs without it" );

			const std::string launcher_path = root + "\\bin\\launcher.dll";
			const HMODULE     launcher      = LoadLibraryExW( to_wide( launcher_path ).c_str( ), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH );
			if( !launcher )
				return fail( "The game's launcher.dll couldn't be loaded from " + root + "\\bin: " + system_error_text( GetLastError( ) ) + ".\n\nVerify the integrity of the game files in Steam: Portal 2, Properties, Installed Files." );

			const auto launcher_main = reinterpret_cast< launcher_main_fn_t >( GetProcAddress( launcher, "LauncherMain" ) );
			if( !launcher_main )
				return fail( launcher_path + " has no LauncherMain. This version of Portal 2 isn't supported." );

			// launcher.dll ignores this and reads GetCommandLineA, which now
			// reports the same arguments.
			std::string launcher_arguments = to_ansi( to_wide( game_arguments ) );
			write_log( "[p2sr] starting the game" );
			const int result = launcher_main( instance, nullptr, launcher_arguments.data( ), show );
			write_log( "[p2sr] the game exited with %d", result );

			return result;
		}
	}
}

int WINAPI wWinMain( HINSTANCE instance, HINSTANCE previous, PWSTR command_line, int show ) {
	static_cast< void >( previous );
	static_cast< void >( command_line );

	return p2sr::boot::boot( instance, show );
}
