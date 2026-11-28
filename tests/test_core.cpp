#include "boot_launch.h"
#include "client.h"
#include "events.h"
#include "feature_table.h"
#include "tests.h"
#include "version.h"

#include <cstring>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <iterator>
#include <string>
#include <type_traits>
#include <vector>

namespace p2sr::tests {
	namespace {
		// the version string comes from CMake and is never empty.
		bool test_version( ) {
			const char* value = version( );
			if( !value || !value[ 0 ] )
				return false;

			return std::strchr( value, '.' ) != nullptr;
		}

		// every row has a unique name, help text, and a default within range.
		bool test_feature_table( ) {
			static_assert( std::size( feature_table ) == feature_count );
			for( std::size_t index = 0; index < feature_count; ++index ) {
				const feature_info_t& info = feature_table[ index ];
				if( !info.m_name || !info.m_name[ 0 ] || !info.m_help || !info.m_help[ 0 ] )
					return false;
				if( info.m_default < 0 || info.m_default > info.m_maximum || info.m_maximum < 1 )
					return false;
				for( std::size_t other = 0; other < index; ++other )
					if( std::strcmp( feature_table[ other ].m_name, info.m_name ) == 0 )
						return false;
				// the plan's rule: every performance fix waits for verifiers.
				if( info.m_group == feature_group_t::performance && info.m_run_status != run_status_t::pending_approval )
					return false;
				if( info.m_group == feature_group_t::practice && info.m_run_status != run_status_t::practice_only )
					return false;
			}

			return default_features( )[ static_cast< std::size_t >( feature_t::partner_view_fps ) ] == 120;
		}

		// practice-only features never act in run mode, and the badge shows the
		// strictest active status.
		bool test_run_status( ) {
			feature_values_t values{ };
			feature_flags_t  available{ };
			values.fill( 0 );
			available.fill( true );
			if( strictest_run_status( values, available, run_mode_t::run ) != run_status_t::allowed )
				return false;

			values[ static_cast< std::size_t >( feature_t::noclip ) ] = 1;
			if( feature_active( feature_t::noclip, 1, true, run_mode_t::run ) || !feature_active( feature_t::noclip, 1, true, run_mode_t::practice ) )
				return false;
			if( strictest_run_status( values, available, run_mode_t::run ) != run_status_t::allowed ||
			    strictest_run_status( values, available, run_mode_t::practice ) != run_status_t::practice_only )
				return false;

			values[ static_cast< std::size_t >( feature_t::frame_limiter ) ] = 1;
			if( strictest_run_status( values, available, run_mode_t::run ) != run_status_t::pending_approval )
				return false;

			// a fix that failed to install doesn't count.
			available[ static_cast< std::size_t >( feature_t::frame_limiter ) ] = false;
			return strictest_run_status( values, available, run_mode_t::run ) == run_status_t::allowed;
		}

		struct counter_t {
			int          m_calls{ };
			std::int32_t m_last_tick{ };
		};

		void count_level_start( void* context, const level_start_event_t& event ) {
			auto* counter = static_cast< counter_t* >( context );
			++counter->m_calls;
			counter->m_last_tick = event.m_tick;
		}

		struct self_removing_t {
			Events* m_events{ };
			int     m_calls{ };
		};

		void remove_self( void* context, const level_start_event_t& ) {
			auto* listener = static_cast< self_removing_t* >( context );
			++listener->m_calls;
			listener->m_events->remove_listener< level_start_event_t >( &remove_self, context );
		}

		// listeners get typed payloads, duplicates and overflow are refused, and
		// a listener may remove itself during dispatch.
		bool test_event_dispatch( ) {
			static_assert( std::is_trivially_copyable_v< entity_input_event_t > );
			static_assert( std::is_trivially_copyable_v< frame_event_t > );
			static_assert( std::size( event_names ) == event_count );

			Events    events;
			counter_t first;
			counter_t second;
			if( !events.add_listener< level_start_event_t >( &count_level_start, &first ) ||
			    !events.add_listener< level_start_event_t >( &count_level_start, &second ) ||
			    events.add_listener< level_start_event_t >( &count_level_start, &first ) )
				return false;

			self_removing_t once{ &events, 0 };
			if( !events.add_listener< level_start_event_t >( &remove_self, &once ) )
				return false;

			events.dispatch( level_start_event_t{ "sp_a1_intro1", 42 } );
			events.dispatch( level_start_event_t{ "sp_a1_intro1", 43 } );
			if( first.m_calls != 2 || second.m_calls != 2 || second.m_last_tick != 43 || once.m_calls != 1 )
				return false;

			// other event types don't reach these listeners.
			events.dispatch( level_end_event_t{ "sp_a1_intro1", 44 } );
			if( first.m_calls != 2 || events.listener_count( event_t::level_start ) != 2 )
				return false;

			events.remove_listeners( &first );
			events.dispatch( level_start_event_t{ "sp_a1_intro1", 45 } );
			if( first.m_calls != 2 || second.m_calls != 3 )
				return false;

			// the table is fixed: it fills up instead of growing.
			counter_t   many[ Events::max_listeners ];
			std::size_t added = 0;
			for( counter_t& counter : many )
				added += events.add_listener< level_start_event_t >( &count_level_start, &counter );
			if( added != Events::max_listeners - 1 )
				return false;

			if( events.available( event_t::entity_input ) )
				return false;

			events.set_available( event_t::entity_input, true );
			return events.available( event_t::entity_input ) && std::strcmp( event_name( event_t::cm_flags ), "cm_flags" ) == 0;
		}

		void collect_line( void* context, const char* line ) {
			auto* text = static_cast< std::string* >( context );
			*text += line;
			*text += '\n';
		}

		void count_mode_change( void* context, const mode_changed_event_t& event ) {
			auto* counter = static_cast< counter_t* >( context );
			++counter->m_calls;
			counter->m_last_tick = static_cast< std::int32_t >( event.m_mode );
		}

		// a client starts only with a user data folder, creates it, lists
		// failed installs in p2sr_status, refuses to enable what didn't
		// install, and fires mode_changed.
		bool test_client_lifecycle( ) {
			namespace fs = std::filesystem;
			std::error_code error;
			const fs::path  root = fs::temp_directory_path( error ) / "p2sr_test_client";
			fs::remove_all( root, error );

			{
				Client            fresh;
				const std::string folder = ( root / "data" ).u8string( );
				const bool        ok     = fresh.startup( { folder.c_str( ), false } ) && fresh.errors( ).empty( ) && fs::is_directory( root / "data" );
				fresh.shutdown( );
				if( !ok )
					return false;
			}

			// a user data path that is a file can't hold anything, so the
			// failure must be listed.
			fs::create_directories( root, error );
			const fs::path blocker = root / "not_a_folder";
			std::ofstream( blocker ).put( 0 );
			const std::string blocked = blocker.u8string( );

			Client client;
			if( client.startup( { nullptr, false } ) || client.started( ) )
				return false;
			if( !client.startup( { blocked.c_str( ), false } ) || !client.started( ) )
				return false;
			if( client.errors( ).empty( ) )
				return false;

			std::string status;
			client.print_status( &collect_line, &status );
			if( status.find( "run history unavailable" ) == std::string::npos || status.find( "frame_limiter" ) == std::string::npos )
				return false;

			if( client.set_feature( feature_t::frame_limiter, 1 ) || !client.set_feature( feature_t::frame_limiter, 0 ) ||
			    client.set_feature( feature_t::partner_view_fps, 1001 ) )
				return false;
			if( client.feature_active( feature_t::cm_timer ) || client.run_status( ) != run_status_t::allowed )
				return false;

			counter_t modes;
			client.events( ).add_listener< mode_changed_event_t >( &count_mode_change, &modes );
			client.set_mode( run_mode_t::practice );
			client.set_mode( run_mode_t::practice );
			if( modes.m_calls != 1 || modes.m_last_tick != static_cast< std::int32_t >( run_mode_t::practice ) )
				return false;

			client.shutdown( );
			client.shutdown( );
			const bool stopped = !client.started( );
			fs::remove_all( root, error );
			return stopped;
		}

		bool same_values( const std::vector< boot::argument_t >& arguments, const std::vector< std::string >& expected ) {
			if( arguments.size( ) != expected.size( ) )
				return false;

			for( std::size_t index = 0; index < expected.size( ); ++index )
				if( arguments[ index ].m_value != expected[ index ] )
					return false;

			return true;
		}

		// the boot step splits its command line the way the MSVC runtime does,
		// including the backslash and quote rules.
		bool test_boot_split( ) {
			if( !same_values( boot::split_command_line( R"("C:\Client Folder\p2sr.exe" "D:\Steam Library\steamapps\common\Portal 2\portal2.exe" -game portal2 +map "sp a")" ),
			                  { R"(C:\Client Folder\p2sr.exe)", R"(D:\Steam Library\steamapps\common\Portal 2\portal2.exe)", "-game", "portal2", "+map", "sp a" } ) )
				return false;

			// 2n + 1 backslashes give a literal quote, 2n toggle quoting, and ""
			// inside quotes is a literal quote.
			if( !same_values( boot::split_command_line( R"(p2sr a\\\"b "c\\" d""e "f""g" h\i)" ), { "p2sr", R"(a\"b)", R"(c\)", "de", R"(f"g)", R"(h\i)" } ) )
				return false;

			// the program name ends at its closing quote and keeps its backslashes.
			if( !same_values( boot::split_command_line( R"(  "C:\a\"   x)" ), { R"(C:\a\)", "x" } ) )
				return false;

			const std::vector< boot::argument_t > arguments = boot::split_arguments( R"(-w  640 "-h")" );
			return same_values( arguments, { "-w", "640", "-h" } ) && arguments[ 1 ].m_begin == 4 && arguments[ 2 ].m_end == 12;
		}

		// the game comes from Steam's %command%; without it every argument is
		// the game's and nothing else is dropped or reordered.
		bool test_boot_parse_launch( ) {
			boot::launch_t launch = boot::parse_launch( R"("C:\Client\p2sr.exe" "D:\Steam Library\steamapps\common\Portal 2\portal2.exe" -game portal2 -steam)" );
			if( launch.m_game_executable != R"(D:\Steam Library\steamapps\common\Portal 2\portal2.exe)" || launch.m_game_arguments != "-game portal2 -steam" )
				return false;

			launch = boot::parse_launch( R"(C:\c\p2sr.exe D:\P2\PORTAL2.EXE -novid)" );
			if( launch.m_game_executable != R"(D:\P2\PORTAL2.EXE)" || launch.m_game_arguments != "-novid" )
				return false;

			// started directly: arguments pass through exactly as written.
			launch = boot::parse_launch( "\"C:\\c\\p2sr.exe\"   -windowed  +map \"sp_a1 intro\" \t" );
			if( !launch.m_game_executable.empty( ) || launch.m_game_arguments != "-windowed  +map \"sp_a1 intro\"" )
				return false;

			launch = boot::parse_launch( R"("C:\c\p2sr.exe" "C:\other\portal2.exe.bak" -x)" );
			if( !launch.m_game_executable.empty( ) || launch.m_game_arguments != R"("C:\other\portal2.exe.bak" -x)" )
				return false;

			launch = boot::parse_launch( "C:\\c\\p2sr.exe   " );
			if( !launch.m_game_executable.empty( ) || !launch.m_game_arguments.empty( ) )
				return false;

			launch = boot::parse_launch( R"("C:\c\p2sr.exe" "D:\P2\portal2.exe")" );
			if( launch.m_game_executable != R"(D:\P2\portal2.exe)" || !launch.m_game_arguments.empty( ) )
				return false;

			return boot::is_game_executable( "D:/P2/Portal2.exe" ) && !boot::is_game_executable( "portal2.exe.old" ) && !boot::is_game_executable( "xportal2.exe" ) &&
			       boot::folder_of( R"(D:\P 2\portal2.exe)" ) == R"(D:\P 2)" && boot::folder_of( "portal2.exe" ).empty( );
		}

		// -novid and -vulkan are added once, in front of the user's arguments,
		// unless already set in any case.
		bool test_boot_game_command_line( ) {
			const std::string executable = R"(D:\P 2\portal2.exe)";
			if( boot::game_command_line( executable, "-game portal2" ) != R"("D:\P 2\portal2.exe" -novid -vulkan -game portal2)" )
				return false;
			if( boot::game_command_line( executable, "-VULKAN -w 640" ) != R"("D:\P 2\portal2.exe" -novid -VULKAN -w 640)" )
				return false;
			if( boot::game_command_line( executable, "-vulkan -NoVid" ) != R"("D:\P 2\portal2.exe" -vulkan -NoVid)" )
				return false;
			if( boot::game_command_line( executable, "" ) != R"("D:\P 2\portal2.exe" -novid -vulkan)" )
				return false;
			// a quoted value that merely contains a switch doesn't count.
			if( boot::with_default_switches( R"(+echo "-vulkan x")" ) != R"(-novid -vulkan +echo "-vulkan x")" )
				return false;
			if( !boot::has_switch( "-w 640 -NOVID", "-novid" ) || boot::has_switch( "-novidx", "-novid" ) )
				return false;

			// the game splits its new command line back into its own path and the arguments.
			return same_values( boot::split_command_line( boot::game_command_line( executable, "+map \"sp a\"" ) ), { executable, "-novid", "-vulkan", "+map", "sp a" } );
		}

		// Steam's library list in the current format (path keys) and the old one
		// (numbered keys), and the game's folder from its app manifest.
		bool test_boot_steam_files( ) {
			const char*                      current = R"("libraryfolders"
{
	"0"
	{
		"path"		"C:\\Program Files (x86)\\Steam"
		"label"		""
		"apps"
		{
			"228980"		"1"
		}
	}
	// a comment
	"1"
	{
		"path"		"D:\\SteamLibrary"
		"apps"
		{
			"620"		"12345"
		}
	}
	"2"
	{
		"path"		"D:\\SteamLibrary"
	}
}
)";
			const std::vector< std::string > folders = boot::steam_library_folders( current );
			if( folders.size( ) != 2 || folders[ 0 ] != R"(C:\Program Files (x86)\Steam)" || folders[ 1 ] != R"(D:\SteamLibrary)" )
				return false;

			const char*                      old         = R"("LibraryFolders"
{
	"TimeNextStatsReport"		"1234"
	"ContentStatsID"		"-1"
	"1"		"E:\\Games\\Steam"
}
)";
			const std::vector< std::string > old_folders = boot::steam_library_folders( old );
			if( old_folders.size( ) != 1 || old_folders[ 0 ] != R"(E:\Games\Steam)" || !boot::steam_library_folders( "" ).empty( ) )
				return false;

			const char* manifest = R"("AppState"
{
	"appid"		"620"
	"name"		"Portal 2"
	"UserConfig"
	{
		"installdir"		"wrong"
	}
	"installdir"		"Portal 2"
}
)";

			return boot::steam_install_dir( manifest ) == "Portal 2" && boot::steam_install_dir( R"("AppState" { "appid" "620" })" ).empty( );
		}

		// the GetModuleFileName replacement truncates and terminates like the API.
		bool test_boot_module_path( ) {
			char       buffer[ 8 ]{ };
			bool       truncated{ };
			const char path[] = "abcdef";
			if( boot::copy_module_path( path, 6, buffer, 8, truncated ) != 6 || truncated || std::strcmp( buffer, "abcdef" ) != 0 )
				return false;
			if( boot::copy_module_path( path, 6, buffer, 6, truncated ) != 6 || !truncated || std::strcmp( buffer, "abcde" ) != 0 )
				return false;
			if( boot::copy_module_path( path, 6, buffer, 0, truncated ) != 0 || !truncated )
				return false;

			wchar_t wide[ 4 ]{ };
			return boot::copy_module_path( L"wxyz", 4, wide, 4, truncated ) == 4 && truncated && std::wcscmp( wide, L"wxy" ) == 0 &&
			       boot::copy_module_path( L"wx", 2, wide, 4, truncated ) == 2 && !truncated && std::wcscmp( wide, L"wx" ) == 0;
		}

		constexpr test_t tests[]{
		    { "version", test_version },
		    { "feature_table", test_feature_table },
		    { "run_status", test_run_status },
		    { "event_dispatch", test_event_dispatch },
		    { "client_lifecycle", test_client_lifecycle },
		    { "boot_split", test_boot_split },
		    { "boot_parse_launch", test_boot_parse_launch },
		    { "boot_game_command_line", test_boot_game_command_line },
		    { "boot_steam_files", test_boot_steam_files },
		    { "boot_module_path", test_boot_module_path },
		};
	}

	test_table_t core_tests( ) noexcept {
		return make_table( tests );
	}
}
