#include "boot_hooks.h"
#include "boot_instant.h"
#include "boot_launch.h"
#include "boot_log.h"
#include "boot_update.h"
#include "config_file.h"
#include "files.h"
#include "loading/startup_film.h"
#include "os.h"
#include "p2sr_version.h"
#include "relaunch.h"
#include "restart_cover.h"
#include "splash.h"
#include "text.h"
#include "text_windows.h"
#include "user_data.h"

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
		using launcher_main_fn_t = int( WINAPIV* )( HINSTANCE instance, HINSTANCE previous, LPSTR command_line,
		                                            int show );

		// p2sr_core.dll's version export, to catch a core from another build.
		using core_version_fn_t = const char*(WINAPIV*)( );

		constexpr const wchar_t* dialog_title = L"P2SR Client";

		// Steam's library and manifest files are small; anything over 4 MB isn't one.
		constexpr std::size_t max_steam_file{ 4 * 1024 * 1024 };

		// a reason the game can't start: logged, shown in one dialog, and the
		// boot step exits before the game has started.
		int fail( std::string message ) {
			// one log line per failure: the dialog's paragraphs become spaces.
			std::string line = message;
			for( char& value : line )
				if( value == '\n' )
					value = ' ';

			write_log( "[p2sr] boot failed: %s", line.c_str( ) );

			// a restart's cover or the startup film would hide the dialog.
			os::close_restart_cover( );
			os::close_splash( );

			if( !log_path( ).empty( ) )
				message += "\n\nThe log is at " + log_path( ) + ".";

			MessageBoxW( nullptr, os::to_wide( message ).c_str( ), dialog_title, MB_OK | MB_ICONERROR );

			return 1;
		}

		bool file_exists( const std::string& path ) {
			const DWORD attributes = GetFileAttributesW( os::to_wide( path ).c_str( ) );

			return attributes != INVALID_FILE_ATTRIBUTES && !( attributes & FILE_ATTRIBUTE_DIRECTORY );
		}

		// an absolute path with \ separators and no . or .. parts.
		std::string full_path( const std::string& path ) {
			const std::wstring wide   = os::to_wide( path );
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

			return os::to_utf8( buffer );
		}

		std::string module_path( HMODULE module ) {
			std::wstring buffer( 32768, L'\0' );
			const DWORD  length = GetModuleFileNameW( module, buffer.data( ), static_cast< DWORD >( buffer.size( ) ) );
			if( length == 0 || length >= buffer.size( ) )
				return { };

			buffer.resize( length );

			return os::to_utf8( buffer );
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

			return os::to_utf8( buffer );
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

		bool same_path( const std::string& a, const std::string& b ) {
			return CompareStringOrdinal( os::to_wide( a ).c_str( ), -1, os::to_wide( b ).c_str( ), -1, TRUE ) ==
			       CSTR_EQUAL;
		}

		// Steam's own folder first, then every other one its files list.
		std::vector< std::string > steam_libraries( const std::string& steam ) {
			std::vector< std::string > libraries{ steam };

			for( const char* file : { "\\steamapps\\libraryfolders.vdf", "\\config\\libraryfolders.vdf" } ) {
				std::string text;

				if( !read_file( steam + file, text, max_steam_file ) )
					continue;

				for( const std::string& folder : steam_library_folders( text ) ) {
					const std::string library = full_path( folder );
					bool              known   = false;

					for( const std::string& other : libraries )
						known = known || same_path( other, library );

					if( !known )
						libraries.push_back( library );
				}
			}

			return libraries;
		}

		// the game's folder in a library whose app manifest lists it; else empty.
		std::string game_in_library( const std::string& library ) {
			const std::string manifest_path = library + "\\steamapps\\appmanifest_" + game_app_id + ".acf";
			std::string       manifest;

			if( !read_file( manifest_path, manifest, max_steam_file ) )
				return { };

			std::string install_dir = steam_install_dir( manifest );
			if( install_dir.empty( ) )
				install_dir = "Portal 2";

			const std::string root = library + "\\steamapps\\common\\" + install_dir;
			if( game_root( root ) )
				return root;

			write_log( "[p2sr] %s lists Portal 2 in %s, but the game isn't there", manifest_path.c_str( ),
			           root.c_str( ) );

			return { };
		}

		// Portal 2's folder in Steam's libraries, for when p2sr.exe is started
		// without the game's path.
		std::string find_game_in_steam( ) {
			const std::string steam = steam_folder( );
			if( steam.empty( ) ) {
				write_log( "[p2sr] Steam's folder isn't in the registry" );
				return { };
			}

			const std::vector< std::string > libraries = steam_libraries( steam );
			for( const std::string& library : libraries ) {
				const std::string root = game_in_library( library );
				if( !root.empty( ) )
					return root;
			}

			// no usable manifest: try the default folder name in every library.
			for( const std::string& library : libraries ) {
				const std::string root = library + "\\steamapps\\common\\Portal 2";
				if( game_root( root ) )
					return root;
			}

			write_log( "[p2sr] Portal 2 isn't in any of Steam's %u libraries",
			           static_cast< unsigned >( libraries.size( ) ) );

			return { };
		}

		// portal2.exe puts <root>\bin\ in front of PATH, so launcher.dll's
		// dependencies and the modules the engine loads by name resolve there.
		bool prepend_path( const std::string& root ) {
			const std::wstring bin    = os::to_wide( root + "\\bin\\" );
			const DWORD        length = GetEnvironmentVariableW( L"PATH", nullptr, 0 );
			std::wstring       path( length, L'\0' );

			if( length > 0 )
				path.resize( GetEnvironmentVariableW( L"PATH", path.data( ), length ) );

			return SetEnvironmentVariableW( L"PATH", ( bin + L";" + path ).c_str( ) ) != FALSE;
		}

		// the client's switches in this process's command line, which the
		// game gets too.
		launch_options_t own_options( const std::string& command_line ) {
			std::vector< std::string > arguments;

			for( const argument_t& argument : split_command_line( command_line ) )
				arguments.push_back( argument.m_value );

			return parse_launch_options( arguments );
		}

		// a job that takes its processes down with this one; null when it can't be made.
		// a restart from the game starts its p2sr.exe outside it, so it outlives this one.
		HANDLE make_job( ) {
			const HANDLE job = CreateJobObjectW( nullptr, nullptr );
			if( !job )
				return nullptr;

			JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{ };
			limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE |
			                                          JOB_OBJECT_LIMIT_BREAKAWAY_OK;
			SetInformationJobObject( job, JobObjectExtendedLimitInformation, &limits, sizeof( limits ) );

			return job;
		}

		// runs a suspended process to its end; its exit code.
		DWORD run_to_end( const PROCESS_INFORMATION& process ) {
			ResumeThread( process.hThread );
			CloseHandle( process.hThread );
			WaitForSingleObject( process.hProcess, INFINITE );

			DWORD code = 1;
			GetExitCodeProcess( process.hProcess, &code );
			CloseHandle( process.hProcess );

			return code;
		}

		// starts the p2sr.exe an update just put in place, with this process's command
		// line and window state, and waits for it: whoever started this one (Steam, a
		// shortcut) still sees one game that ends when the game ends.
		int run_updated( const std::string& boot_path ) {
			STARTUPINFOW own{ };
			GetStartupInfoW( &own );

			STARTUPINFOW startup{ };
			startup.cb          = sizeof( startup );
			startup.dwFlags     = own.dwFlags & STARTF_USESHOWWINDOW;
			startup.wShowWindow = own.wShowWindow;

			// suspended until it is in the job.
			std::wstring        command_line = GetCommandLineW( );
			PROCESS_INFORMATION process{ };

			if( !CreateProcessW( os::to_wide( boot_path ).c_str( ), command_line.data( ), nullptr, nullptr, FALSE,
			                     CREATE_SUSPENDED, nullptr, nullptr, &startup, &process ) )
				return fail( "P2SR Client was updated, but the new p2sr.exe couldn't start: " +
				             os::system_error_text( GetLastError( ) ) + ".\n\nStart P2SR Client again." );

			const HANDLE job = make_job( );
			if( !job || !AssignProcessToJobObject( job, process.hProcess ) )
				write_log( "[p2sr] the updated p2sr.exe runs outside a job: %s",
				           os::system_error_text( GetLastError( ) ).c_str( ) );

			const DWORD code = run_to_end( process );
			write_log( "[p2sr] the updated p2sr.exe exited with %lu", static_cast< unsigned long >( code ) );

			if( job )
				CloseHandle( job );

			return static_cast< int >( code );
		}

		// each step of the start below gives what went wrong, for fail( ), or empty.

		// the game folder: from the command line when it names portal2.exe, else (the
		// shortcut, or a non-Steam game in Steam) from Steam's libraries.
		std::string find_game( const launch_t& launch, std::string& root ) {
			if( launch.m_game_executable.empty( ) ) {
				root = find_game_in_steam( );
				if( root.empty( ) )
					return "Portal 2 wasn't found.\n\nInstall Portal 2 in Steam, then start P2SR Client again.";

				write_log( "[p2sr] game folder from Steam's libraries: %s", root.c_str( ) );
				return { };
			}

			const std::string executable = full_path( launch.m_game_executable );
			root                         = folder_of( executable );

			if( !file_exists( executable ) )
				return "P2SR Client was asked to start " + executable +
				       ", but that file doesn't exist.\n\nCheck that Portal 2 is installed, then start it "
				       "from Steam again.";

			if( !game_root( root ) )
				return root + " has no bin\\launcher.dll.\n\nVerify the integrity of the game files in "
				              "Steam: Portal 2, Properties, Installed Files.";

			write_log( "[p2sr] game folder from the command line: %s", root.c_str( ) );
			return { };
		}

		// the process state portal2.exe would have; none of it touches the game folder.
		std::string prepare_process( const std::string& root ) {
			// <root>\bin and <root>, portal2.exe's own folder, are searched for modules.
			if( !prepend_path( root ) )
				return "P2SR Client couldn't set PATH: " + os::system_error_text( GetLastError( ) ) + ".";

			if( !SetDllDirectoryW( os::to_wide( root ).c_str( ) ) )
				return "P2SR Client couldn't add the game folder to the DLL search path: " +
				       os::system_error_text( GetLastError( ) ) + ".";

			// the one Steam gives the game.
			if( !SetCurrentDirectoryW( os::to_wide( root ).c_str( ) ) )
				return "P2SR Client couldn't switch to the game folder " + root + ": " +
				       os::system_error_text( GetLastError( ) ) + ".";

			// tells steam_api which game this is when Steam didn't start us.
			os::set_environment_default( "SteamAppId", game_app_id );
			os::set_environment_default( "SteamGameId", game_app_id );

			return { };
		}

		// loads the core and lets it install the client.
		std::string start_core( const std::string& client_folder, const std::string& core_path ) {
			const HMODULE core = LoadLibraryExW( os::to_wide( core_path ).c_str( ), nullptr,
			                                     LOAD_WITH_ALTERED_SEARCH_PATH );
			if( !core )
				return "p2sr_core.dll couldn't be loaded from " + client_folder + ": " +
				       os::system_error_text( GetLastError( ) ) + ".\n\nReinstall P2SR Client.";

			const auto core_version =
			    reinterpret_cast< core_version_fn_t >( os::library_symbol( core, "p2sr_core_version" ) );

			const char* version = core_version ? core_version( ) : nullptr;
			if( !version )
				return core_path + " isn't a P2SR Client core library.\n\nReinstall P2SR Client.";

			if( std::strcmp( version, P2SR_VERSION ) != 0 )
				return std::string{ "p2sr_core.dll is version " } + version + ", but p2sr.exe is version " +
				       P2SR_VERSION + ".\n\nReinstall P2SR Client so both come from the same build.";

			write_log( "[p2sr] core %s loaded", version );

			// install the client's features now, before any game module. the
			// core reads its own switches from the game's command line.
			using core_start_fn_t = int( WINAPIV* )( );

			const auto core_start =
			    reinterpret_cast< core_start_fn_t >( os::library_symbol( core, "p2sr_core_start" ) );
			if( !core_start || !core_start( ) )
				write_log( "[p2sr] the client didn't start; the game runs without it" );

			return { };
		}

		// stops the client while this process still has all its threads: the
		// core's workers write what is left to save.
		void stop_core( ) {
			using core_stop_fn_t = void( WINAPIV* )( );

			const auto core_stop = reinterpret_cast< core_stop_fn_t >(
			    os::module_export( os::find_module( "p2sr_core.dll" ), "p2sr_core_stop" ) );
			if( core_stop )
				core_stop( );
		}

		// runs the game: portal2.exe's last step. its exit code.
		int run_launcher( HINSTANCE instance, int show, const std::string& root, const std::string& game_arguments ) {
			const std::string launcher_path = root + "\\bin\\launcher.dll";

			const HMODULE launcher = LoadLibraryExW( os::to_wide( launcher_path ).c_str( ), nullptr,
			                                         LOAD_WITH_ALTERED_SEARCH_PATH );
			if( !launcher )
				return fail(
				    "The game's launcher.dll couldn't be loaded from " + root +
				    "\\bin: " + os::system_error_text( GetLastError( ) ) +
				    ".\n\nVerify the integrity of the game files in Steam: Portal 2, Properties, Installed Files." );

			const auto launcher_main =
			    reinterpret_cast< launcher_main_fn_t >( os::library_symbol( launcher, "LauncherMain" ) );
			if( !launcher_main )
				return fail( launcher_path + " has no LauncherMain. This version of Portal 2 isn't supported." );

			// launcher.dll ignores this and reads GetCommandLineA, which now
			// reports the same arguments.
			std::string launcher_arguments = os::to_ansi( os::to_wide( game_arguments ) );
			write_log( "[p2sr] starting the game" );
			const int result = launcher_main( instance, nullptr, launcher_arguments.data( ), show );
			write_log( "[p2sr] the game exited with %d", result );

			return result;
		}

		// what this start runs from.
		struct start_t {
			std::string      m_command_line;   // p2sr.exe's own
			std::string      m_client_folder;  // the one p2sr.exe is in
			std::string      m_data_folder;    // the user data folder of this run
			launch_options_t m_options;
		};

		// a staged update goes in before anything is loaded; true when it did, and the new
		// p2sr.exe has to run in place of this one.
		bool install_update( const std::string& client_folder ) {
			std::string version, problem;

			const apply_t update = apply_update( client_folder, P2SR_VERSION, "p2sr.exe", "p2sr_core.dll", version,
			                                     problem );
			if( update == apply_t::failed )
				write_log( "[p2sr] update %s couldn't be installed, the old files are back: %s", version.c_str( ),
				           problem.c_str( ) );

			if( update != apply_t::applied )
				return false;

			write_log( "[p2sr] update %s installed; starting it", version.c_str( ) );
			return true;
		}

		// the startup film covers the start, unless a restart brought one along. without a data folder the client doesn't
		// start, and nobody would end the film.
		void start_film( const start_t& start, const std::string& root ) {
			const bool test_mode = !start.m_options.m_test_script.empty( );
			if( start.m_data_folder.empty( ) || os::splash_plays( ) || !startup_film::plays( test_mode ) )
				return;

			// without the files the volume is at its default.
			std::string settings;
			std::string game_config;
			read_file( start.m_data_folder + "/" + settings_file_name, settings );
			read_file( root + "/portal2/cfg/config.cfg", game_config );

			const std::int32_t volume = startup_film::read_volume( settings, game_config );
			if( os::start_splash( start.m_client_folder, start.m_data_folder, volume, { } ) )
				write_log( "[p2sr] the startup film plays" );
		}

		// the game, in this process: the core first, so it is in place before any game
		// module, then the launcher.
		int run_game( HINSTANCE instance, int show, const start_t& start ) {
			const launch_t launch = parse_launch( start.m_command_line );
			std::string    root;

			std::string problem = find_game( launch, root );
			if( !problem.empty( ) )
				return fail( problem );

			const std::string core_path = start.m_client_folder + "\\p2sr_core.dll";
			if( !file_exists( core_path ) )
				return fail( "p2sr_core.dll is missing from " + start.m_client_folder +
				             ".\n\nReinstall P2SR Client; p2sr.exe and p2sr_core.dll belong in the same folder." );

			// what the game sees: its own executable and our arguments.
			const std::string game_executable = root + "\\" + game_executable_name;
			const std::string game_line       = game_command_line( game_executable, launch.m_game_arguments );
			write_log( "[p2sr] game command line: %s", game_line.c_str( ) );

			if( !install_game_identity( game_executable, game_line, problem ) )
				return fail( "P2SR Client couldn't prepare the game process: " + problem + "." );

			problem = prepare_process( root );
			if( !problem.empty( ) )
				return fail( problem );

			// after a game with instant savestates the player picks this
			// start's, before anything of the game is loaded.
			choose_instant_savestates( start.m_data_folder, !start.m_options.m_test_script.empty( ) );

			start_film( start, root );
			log_module_loads( );
			problem = start_core( start.m_client_folder, core_path );
			if( !problem.empty( ) )
				return fail( problem );

			const int result = run_launcher( instance, show, root, with_default_switches( launch.m_game_arguments ) );
			stop_core( );

			return result;
		}

		int boot( HINSTANCE instance, int show ) {
			// read before the hooks go in; afterwards these report the game.
			const std::string own_path = module_path( nullptr );
			start_t           start{ };
			start.m_command_line  = os::to_utf8( GetCommandLineW( ) );
			start.m_client_folder = folder_of( own_path );
			start.m_options       = own_options( start.m_command_line );

			// a test run's -p2sr_data, else the player's.
			start.m_data_folder = os::user_data_folder( start.m_options.m_data );
			open_log( start.m_data_folder );
			write_log( "[p2sr] p2sr.exe %s starting", P2SR_VERSION );
			write_log( "[p2sr] command line: %s", start.m_command_line.c_str( ) );

			if( start.m_client_folder.empty( ) )
				return fail( "p2sr.exe couldn't find its own folder." );

			// a restart from the game: its last frame covers its place until this game's
			// first is on screen, and it holds the core and its files until it has exited.
			if( os::open_restart_cover( ) )
				write_log( "[p2sr] restart: the cover window shows the last frame of the game before" );

			// or the startup film does, and goes on over this game.
			os::hand_over_splash( GetCurrentProcessId( ) );

			std::string waited;

			if( !os::wait_for_previous_game( os::previous_game_wait_ms, waited ) )
				return fail( "P2SR Client couldn't restart the game: " + waited +
				             ".\n\nClose Portal 2, then start P2SR Client again." );

			// the core's restart starts this again, as it was started.
			os::remember_boot( own_path, start.m_command_line );

			// the film holds its files open: under one, an update waits for the next plain start.
			if( !os::splash_plays( ) && install_update( start.m_client_folder ) ) {
				// the cover belongs to this process, which only waits now.
				os::close_restart_cover( );
				return run_updated( start.m_client_folder + "\\p2sr.exe" );
			}

			return run_game( instance, show, start );
		}
	}
}

int WINAPI wWinMain( HINSTANCE instance, HINSTANCE, PWSTR, int show ) {
	return p2sr::boot::boot( instance, show );
}
