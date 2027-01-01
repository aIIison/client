// the boot binary's launch options, and the test scripts a game run is started with.

#include "boot_launch.h"
#include "client.h"
#include "events.h"
#include "files.h"
#include "in_game/test_mode.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ticks.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace p2sr::tests {
	namespace {
		bool same_values( const std::vector< boot::argument_t >& arguments,
		                  const std::vector< std::string >&      expected ) {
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
			// quoted paths and arguments.
			if( !same_values(
			        boot::split_command_line(
			            R"("C:\Client Folder\p2sr.exe" "D:\Steam Library\steamapps\common\Portal 2\portal2.exe" -game portal2 +map "sp a")" ),
			        { R"(C:\Client Folder\p2sr.exe)", R"(D:\Steam Library\steamapps\common\Portal 2\portal2.exe)",
			          "-game", "portal2", "+map", "sp a" } ) )
				return false;

			// 2n + 1 backslashes give a literal quote, 2n toggle quoting, and ""
			// inside quotes is a literal quote.
			if( !same_values( boot::split_command_line( R"(p2sr a\\\"b "c\\" d""e "f""g" h\i)" ),
			                  { "p2sr", R"(a\"b)", R"(c\)", "de", R"(f"g)", R"(h\i)" } ) )
				return false;

			// the program name ends at its closing quote and keeps its backslashes.
			if( !same_values( boot::split_command_line( R"(  "C:\a\"   x)" ), { R"(C:\a\)", "x" } ) )
				return false;

			// each argument knows where it sits in the line.
			const std::vector< boot::argument_t > arguments = boot::split_arguments( R"(-w  640 "-h")" );
			return same_values( arguments, { "-w", "640", "-h" } ) && arguments[ 1 ].m_begin == 4 &&
			       arguments[ 2 ].m_end == 12;
		}

		// the game comes from Steam's %command%; without it every argument is
		// the game's and nothing else is dropped or reordered.
		bool test_boot_parse_launch( ) {
			// Steam's command line: the game, then its arguments.
			boot::launch_t launch = boot::parse_launch(
			    R"("C:\Client\p2sr.exe" "D:\Steam Library\steamapps\common\Portal 2\portal2.exe" -game portal2 -steam)" );
			if( launch.m_game_executable != R"(D:\Steam Library\steamapps\common\Portal 2\portal2.exe)" ||
			    launch.m_game_arguments != "-game portal2 -steam" )
				return false;

			launch = boot::parse_launch( R"(C:\c\p2sr.exe D:\P2\PORTAL2.EXE -novid)" );
			if( launch.m_game_executable != R"(D:\P2\PORTAL2.EXE)" || launch.m_game_arguments != "-novid" )
				return false;

			// started directly: arguments pass through exactly as written.
			launch = boot::parse_launch( "\"C:\\c\\p2sr.exe\"   -windowed  +map \"sp_a1 intro\" \t" );
			if( !launch.m_game_executable.empty( ) || launch.m_game_arguments != "-windowed  +map \"sp_a1 intro\"" )
				return false;

			// only portal2.exe counts as the game, and a line may have no arguments.
			launch = boot::parse_launch( R"("C:\c\p2sr.exe" "C:\other\portal2.exe.bak" -x)" );
			if( !launch.m_game_executable.empty( ) || launch.m_game_arguments != R"("C:\other\portal2.exe.bak" -x)" )
				return false;

			launch = boot::parse_launch( "C:\\c\\p2sr.exe   " );
			if( !launch.m_game_executable.empty( ) || !launch.m_game_arguments.empty( ) )
				return false;

			launch = boot::parse_launch( R"("C:\c\p2sr.exe" "D:\P2\portal2.exe")" );
			if( launch.m_game_executable != R"(D:\P2\portal2.exe)" || !launch.m_game_arguments.empty( ) )
				return false;

			return boot::game_executable( "D:/P2/Portal2.exe" ) && !boot::game_executable( "portal2.exe.old" ) &&
			       !boot::game_executable( "xportal2.exe" ) && folder_of( R"(D:\P 2\portal2.exe)" ) == R"(D:\P 2)" &&
			       folder_of( "portal2.exe" ).empty( );
		}

		// the client's switches in the game's argv, in any case; a value is
		// the next argument unless that is missing or another switch.
		bool test_boot_launch_options( ) {
			// every switch, some with a value.
			boot::launch_options_t options = boot::parse_launch_options(
			    { "portal2.exe", "-game", "portal2", "-p2sr_data", "D:/p2sr data", "-P2SR_Safe", "-p2sr_test",
			      "C:/tests/smoke.cfg", "-p2sr_ui_test", "-P2SR_No_Focus_Sleep", "+map", "sp_a1_intro1" } );
			if( !options.m_safe || !options.m_ui_test || !options.m_no_focus_sleep ||
			    options.m_data != "D:/p2sr data" || options.m_test_script != "C:/tests/smoke.cfg" )
				return false;

			options = boot::parse_launch_options(
			    { "portal2.exe", "-p2sr_data", "-novid", "-p2sr_test", "", "-p2sr_safety" } );
			if( !options.m_data.empty( ) || !options.m_test_script.empty( ) || options.m_safe || options.m_ui_test ||
			    options.m_no_focus_sleep )
				return false;

			options = boot::parse_launch_options( { "portal2.exe", "-p2sr_test" } );
			return options.m_test_script.empty( ) && boot::parse_launch_options( { } ).m_data.empty( );
		}

		// -novid, -nomenuvid and -vulkan are added once, in front of the user's arguments,
		// unless already set in any case.
		bool test_boot_game_command_line( ) {
			// the switches go in front, unless they are there already.
			const std::string executable = R"(D:\P 2\portal2.exe)";
			if( boot::game_command_line( executable, "-game portal2" ) !=
			    R"("D:\P 2\portal2.exe" -novid -nomenuvid -vulkan -game portal2)" )
				return false;

			if( boot::game_command_line( executable, "-VULKAN -w 640" ) !=
			    R"("D:\P 2\portal2.exe" -novid -nomenuvid -VULKAN -w 640)" )
				return false;

			if( boot::game_command_line( executable, "-vulkan -NoVid -NOMENUVID" ) !=
			    R"("D:\P 2\portal2.exe" -vulkan -NoVid -NOMENUVID)" )
				return false;

			if( boot::game_command_line( executable, "" ) != R"("D:\P 2\portal2.exe" -novid -nomenuvid -vulkan)" )
				return false;

			// a quoted value that merely contains a switch doesn't count.
			if( boot::with_default_switches( R"(+echo "-vulkan x")" ) !=
			    R"(-novid -nomenuvid -vulkan +echo "-vulkan x")" )
				return false;

			if( !boot::switch_given( "-w 640 -NOVID", "-novid" ) || boot::switch_given( "-novidx", "-novid" ) )
				return false;

			// the game splits its new command line back into its own path and the arguments.
			return same_values( boot::split_command_line( boot::game_command_line( executable, "+map \"sp a\"" ) ),
			                    { executable, "-novid", "-nomenuvid", "-vulkan", "+map", "sp a" } );
		}

		// the shortcuts start p2sr.exe without portal2.exe (the safe mode one
		// with -p2sr_safe): the game is found through Steam and still gets -vulkan.
		bool test_boot_direct_start( ) {
			// started with no arguments.
			const std::string executable = R"(D:\P 2\portal2.exe)";
			boot::launch_t    launch     = boot::parse_launch( R"("C:\Users\a\AppData\Local\Programs\P2SR Client\p2sr.exe")" );
			if( !launch.m_game_executable.empty( ) || !launch.m_game_arguments.empty( ) )
				return false;

			if( boot::game_command_line( executable, launch.m_game_arguments ) !=
			    R"("D:\P 2\portal2.exe" -novid -nomenuvid -vulkan)" )
				return false;

			// started in safe mode.
			launch = boot::parse_launch( R"("C:\P2SR Client\p2sr.exe" -p2sr_safe)" );
			if( !launch.m_game_executable.empty( ) || launch.m_game_arguments != "-p2sr_safe" )
				return false;

			return boot::game_command_line( executable, launch.m_game_arguments ) ==
			       R"("D:\P 2\portal2.exe" -novid -nomenuvid -vulkan -p2sr_safe)";
		}

		// Linux: the desktop entries run p2sr with no game, so the start script
		// goes in front; %command% keeps its tools, and the switches follow the game.
		bool test_boot_linux_command( ) {
			// with no game, the script goes before the client's switches.
			std::vector< std::string > command{ };
			if( boot::linux_game_index( command ) != 0 )
				return false;

			command = { "-p2sr_safe" };
			if( boot::linux_game_index( command ) != 1 )
				return false;

			boot::add_linux_game( command, "/s/Portal 2" );
			boot::add_default_switches( command, 0 );

			if( command != std::vector< std::string >{ "/s/Portal 2/portal2.sh", "-novid", "-nomenuvid", "-vulkan", "-game",
			                                           "portal2", "-p2sr_safe" } )
				return false;

			// a game of the player's own choice stays the only one.
			command = { "-GAME", "a_mod" };
			boot::add_linux_game( command, "/s/Portal 2" );

			if( command != std::vector< std::string >{ "/s/Portal 2/portal2.sh", "-GAME", "a_mod" } )
				return false;

			// with Steam's runtime in front, the game is third.
			command = { "/steam/runtime/run", "--", "/s/Portal 2/portal2.sh", "-game", "portal2", "-VULKAN" };
			if( boot::linux_game_index( command ) != 2 )
				return false;

			boot::add_default_switches( command, 2 );

			if( command != std::vector< std::string >{ "/steam/runtime/run", "--", "/s/Portal 2/portal2.sh", "-novid",
			                                           "-nomenuvid", "-game", "portal2", "-VULKAN" } )
				return false;

			// a command without the game: the switches go after its last argument.
			command = { "/tools/wrapper", "x" };
			return boot::linux_game_index( command ) == 1;
		}

		// Linux: a restart inside Steam's container runs only what starts the game. what has no such part stays whole.
		bool test_boot_linux_game_part( ) {
			const std::vector< std::string > game{ "/s/common/Portal 2/portal2.sh", "-game", "portal2", "-steam", "+map", "x" };

			// Steam's whole launch line in front of the start script.
			std::vector< std::string > command{ "/steam/steam-launch-wrapper",
			                                    "--",
			                                    "/steam/reaper",
			                                    "SteamLaunch",
			                                    "AppId=620",
			                                    "--",
			                                    "/s/common/SteamLinuxRuntime_soldier/_v2-entry-point",
			                                    "--verb=waitforexitandrun",
			                                    "--",
			                                    "/s/common/SteamLinuxRuntime/scout-on-soldier-entry-point-v2",
			                                    "--" };
			command.insert( command.end( ), game.begin( ), game.end( ) );
			if( boot::linux_game_part( command ) != game )
				return false;

			// the start script comes first already, and the game's binary counts as well.
			if( boot::linux_game_part( game ) != game )
				return false;

			command = { "/tools/wrapper", "--", "/s/common/Portal 2/portal2_linux", "-vulkan" };
			if( boot::linux_game_part( command ) != std::vector< std::string >{ "/s/common/Portal 2/portal2_linux", "-vulkan" } )
				return false;

			// no game in the command: only switches, a tool of the player's own, nothing at all.
			for( const std::vector< std::string >& whole : { std::vector< std::string >{ "-p2sr_safe" },
			                                                 std::vector< std::string >{ "/tools/start_portal", "x" },
			                                                 std::vector< std::string >{} } ) {
				if( boot::linux_game_part( whole ) != whole )
					return false;
			}

			return true;
		}

		// Linux: Steam's runtime goes right in front of the game, unless the command has one already.
		bool test_boot_linux_runtime( ) {
			const std::string script = "/s/common/SteamLinuxRuntime/steam-runtime/run.sh";
			const std::string game   = "/s/common/Portal 2/portal2.sh";

			// from the applications menu, and in Steam with its container turned off.
			std::vector< std::string > command{ game, "-game", "portal2" };
			if( !boot::lacks_steam_runtime( command ) )
				return false;

			boot::add_steam_runtime( command, script );
			if( command != std::vector< std::string >{ script, game, "-game", "portal2" } )
				return false;

			command = { "/steam/reaper", "SteamLaunch", "--", game, "-steam" };
			if( !boot::lacks_steam_runtime( command ) )
				return false;

			boot::add_steam_runtime( command, script );
			if( command != std::vector< std::string >{ "/steam/reaper", "SteamLaunch", "--", script, game, "-steam" } )
				return false;

			// the script is there already, Steam's container is, and a command that never names the game.
			for( const std::vector< std::string >& whole :
			     { std::vector< std::string >{ script, game },
			       std::vector< std::string >{ "/s/common/SteamLinuxRuntime_soldier/_v2-entry-point", "--", game },
			       std::vector< std::string >{ "/tools/start_portal", "x" } } ) {
				if( boot::lacks_steam_runtime( whole ) )
					return false;
			}

			return true;
		}

		// Linux: Steam's container gets the client's two folders after those the player listed, each once.
		bool test_boot_writable_folders( ) {
			const std::string client = "/home/player/p2sr-client";
			const std::string data   = "/mnt/games/p2sr-data";
			const std::string own    = "/mnt/music";

			// two folders, with and without one of the player's own in front.
			if( boot::writable_folders( "", client, data ) != client + ":" + data ||
			    boot::writable_folders( own, client, data ) != own + ":" + client + ":" + data )
				return false;

			// one folder for both, as by default, and a restart, which finds it listed.
			if( boot::writable_folders( "", client, client ) != client ||
			    boot::writable_folders( own + ":" + client, client, client ) != own + ":" + client )
				return false;

			// no user data folder, and one whose name would count as two.
			return boot::writable_folders( "", client, "" ) == client &&
			       boot::writable_folders( own, client, "/mnt/a:b" ) == own + ":" + client;
		}

		// Steam's library list in the current format (path keys) and the old one
		// (numbered keys), and the game's folder from its app manifest.
		bool test_boot_steam_files( ) {
			// the current format, with a repeated library.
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
			if( folders.size( ) != 2 || folders[ 0 ] != R"(C:\Program Files (x86)\Steam)" ||
			    folders[ 1 ] != R"(D:\SteamLibrary)" )
				return false;

			// the old numbered format.
			const char*                      old         = R"("LibraryFolders"
{
	"TimeNextStatsReport"		"1234"
	"ContentStatsID"		"-1"
	"1"		"E:\\Games\\Steam"
}
)";
			const std::vector< std::string > old_folders = boot::steam_library_folders( old );
			if( old_folders.size( ) != 1 || old_folders[ 0 ] != R"(E:\Games\Steam)" ||
			    !boot::steam_library_folders( "" ).empty( ) )
				return false;

			// the manifest: the folder name outside any inner block.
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

			return boot::steam_install_dir( manifest ) == "Portal 2" &&
			       boot::steam_install_dir( R"("AppState" { "appid" "620" })" ).empty( );
		}

		// the GetModuleFileName replacement truncates and terminates like the API.
		bool test_boot_module_path( ) {
			// a path that fits.
			char       buffer[ 8 ]{ };
			bool       truncated{ };
			const char path[] = "abcdef";

			if( boot::copy_module_path( path, 6, buffer, 8, truncated ) != 6 || truncated ||
			    std::strcmp( buffer, "abcdef" ) != 0 )
				return false;

			// one byte short, and no room at all.
			if( boot::copy_module_path( path, 6, buffer, 6, truncated ) != 6 || !truncated ||
			    std::strcmp( buffer, "abcde" ) != 0 )
				return false;

			if( boot::copy_module_path( path, 6, buffer, 0, truncated ) != 0 || !truncated )
				return false;

			// wide text behaves the same.
			wchar_t wide[ 4 ]{ };
			return boot::copy_module_path( L"wxyz", 4, wide, 4, truncated ) == 4 && truncated &&
			       std::wcscmp( wide, L"wxy" ) == 0 && boot::copy_module_path( L"wx", 2, wide, 4, truncated ) == 2 &&
			       !truncated && std::wcscmp( wide, L"wx" ) == 0;
		}

		bool test_test_script( ) {
			// a script with each kind of step and some comments.
			std::vector< test_step_t > steps;
			std::string                error;
			const std::string          script = "// a comment\n"
			                                    "sv_cheats 1   // trailing comment\n"
			                                    "\n"
			                                    "map sp_a1_intro1\n"
			                                    "p2sr_wait_event level_start 30\n"
			                                    "p2sr_wait 10\n"
			                                    "p2sr_expect_state map sp_a1_intro1\n"
			                                    "p2sr_status\n"
			                                    "p2sr_pass\n";
			const bool                 parsed = parse_test_script( script, steps, error ) && steps.size( ) == 7 &&
			                    steps[ 0 ].m_kind == test_step_kind_t::command && steps[ 0 ].m_text == "sv_cheats 1" &&
			                    steps[ 2 ].m_kind == test_step_kind_t::wait_event &&
			                    steps[ 2 ].m_text == "level_start" && steps[ 2 ].m_seconds == 30.0f &&
			                    steps[ 2 ].m_line == 5 && steps[ 3 ].m_number == 10 &&
			                    steps[ 4 ].m_value == "sp_a1_intro1" &&
			                    steps[ 5 ].m_kind == test_step_kind_t::command &&
			                    steps[ 6 ].m_kind == test_step_kind_t::pass;

			// bad lines are refused with a reason.
			const auto refused = [ & ]( const char* text, const char* expected ) {
				return !parse_test_script( text, steps, error ) && error.find( expected ) != std::string::npos;
			};

			return parsed && refused( "p2sr_wait_event no_such_event", "unknown event" ) &&
			       refused( "p2sr_wait ten", "frames" ) && refused( "p2sr_waitt 10", "unknown test command" ) &&
			       refused( "x\np2sr_expect_state health 100", "line 2" ) &&
			       refused( "p2sr_wait_event frame -1", "positive" ) && refused( "p2sr_wait_seconds 0", "positive" ) &&
			       refused( "p2sr_time_limit 0", "positive" ) &&
			       parse_test_script( "p2sr_wait_seconds 1.5", steps, error ) && steps.size( ) == 1 &&
			       steps[ 0 ].m_kind == test_step_kind_t::wait_seconds && steps[ 0 ].m_seconds == 1.5f;
		}

		std::vector< std::string > g_test_commands;
		std::vector< std::string > g_test_log;

		bool record_command( const char* command ) {
			g_test_commands.emplace_back( command );
			return true;
		}

		void record_log( const char* line ) {
			g_test_log.emplace_back( line );
		}

		bool test_test_mode_run( ) {
			g_test_commands.clear( );
			g_test_log.clear( );

			// a script that loads a map, waits and checks it.
			Events       events;
			TestMode     test;
			game_state_t state{ };

			if( !test.install_text(
			        events,
			        "map sp_a1_intro1\np2sr_wait_event level_start\np2sr_wait 2\np2sr_expect_state map sp_a1_intro1\n",
			        &record_log, &record_command ) )
				return false;

			// it stops at the wait.
			const frame_event_t frame{ 1, 0.0f, &state };
			events.dispatch( frame );  // cl_mouseenable 0
			events.dispatch( frame );  // map
			events.dispatch( frame );  // waits for level_start
			events.dispatch( frame );
			const bool waiting = !test.finished( ) && g_test_commands.size( ) == 2;

			// the level starts, and the script runs to its end.
			std::snprintf( state.m_map, sizeof( state.m_map ), "sp_a1_intro1" );
			events.dispatch( level_start_event_t{ "sp_a1_intro1", 5 } );

			for( int index = 0; index < 5; ++index )
				events.dispatch( frame );

			const bool passed = test.finished( ) && test.passed( ) &&
			                    g_test_commands ==
			                        std::vector< std::string >{ "cl_mouseenable 0", "map sp_a1_intro1", "quit" } &&
			                    !g_test_log.empty( ) && g_test_log.back( ) == "[p2sr] test PASS";
			test.remove( );

			return waiting && passed && events.listener_count( event_t::frame ) == 0;
		}

		// events that come together in one frame each satisfy their wait, and a
		// wait takes one firing: a second wait for the same event waits again.
		bool test_test_mode_same_frame( ) {
			g_test_commands.clear( );
			g_test_log.clear( );

			// two waits, then a third for an event already taken.
			Events       events;
			TestMode     test;
			game_state_t state{ };

			if( !test.install_text( events,
			                        "map sp_a1_intro1\np2sr_wait_event map_loaded\np2sr_wait_event "
			                        "level_start\np2sr_wait_event level_start 0.05\n",
			                        &record_log, &record_command ) )
				return false;

			// both events arrive before the next frame.
			const frame_event_t frame{ 1, 0.0f, &state };
			events.dispatch( frame );  // cl_mouseenable 0
			events.dispatch( frame );  // map
			events.dispatch( map_loaded_event_t{ "sp_a1_intro1" } );
			events.dispatch( level_start_event_t{ "sp_a1_intro1", 5 } );
			events.dispatch( frame );  // both waits pass, the third starts
			const bool both = !test.finished( ) && g_test_log.size( ) >= 2 &&
			                  g_test_log[ g_test_log.size( ) - 1 ] == "[p2sr] test: saw level_start" &&
			                  g_test_log[ g_test_log.size( ) - 2 ] == "[p2sr] test: saw map_loaded";

			// the third wait times out.
			std::this_thread::sleep_for( std::chrono::milliseconds{ 80 } );
			events.dispatch( frame );
			const bool consumed = test.finished( ) && !test.passed( ) &&
			                      g_test_log.back( ).find( "didn't fire" ) != std::string::npos;
			test.remove( );

			return both && consumed;
		}

		// a script can wait for each thing the client's own timers do.
		bool test_test_mode_timers( ) {
			g_test_commands.clear( );
			g_test_log.clear( );

			Events       events;
			TestMode     test;
			game_state_t state{ };

			if( !test.install_text( events,
			                        "p2sr_wait_event timer_start 5\np2sr_wait_event timer_split 5\n"
			                        "p2sr_wait_event timer_reset 5\np2sr_wait_event timer_finish 5\n",
			                        &record_log, &record_command ) )
				return false;

			// one of each comes.
			const frame_event_t frame{ 1, 0.0f, &state };
			events.dispatch( frame );  // cl_mouseenable 0
			events.dispatch( timer_start_event_t{ timer_kind_t::fullgame, "sp_a1_intro1", "fullgame:sp", 100 } );
			events.dispatch( timer_split_event_t{ timer_kind_t::fullgame, "Portal Carousel", 0, 200, 200, false } );
			events.dispatch( timer_reset_event_t{ timer_kind_t::fullgame, 300 } );
			events.dispatch( timer_finish_event_t{ timer_kind_t::challenge_mode, 60, default_interval_per_tick, 1.0 } );
			events.dispatch( frame );
			const bool passed = test.finished( ) && test.passed( );
			test.remove( );

			return passed;
		}

		// a state that doesn't match.
		bool fails_wrong_map( Events& events ) {
			game_state_t        state{ };
			const frame_event_t frame{ 1, 0.0f, &state };

			g_test_log.clear( );
			TestMode wrong_map;
			wrong_map.install_text( events, "p2sr_expect_state map sp_a2_bts1\n", &record_log, &record_command );

			for( int index = 0; index < 3; ++index )
				events.dispatch( frame );

			const bool mismatch = wrong_map.finished( ) && !wrong_map.passed( ) &&
			                      g_test_log.back( ).find( "expected \"sp_a2_bts1\"" ) != std::string::npos;
			wrong_map.remove( );

			return mismatch;
		}

		std::string session_answer( const std::string& field ) {
			return field == "match_session" ? "1" : "0";
		}

		// a match session stops the script before the command after it, and so does one nobody can tell of.
		bool stops_at_session( Events& events, TestMode::state_fn_t source, const char* reading ) {
			game_state_t        state{ };
			const frame_event_t frame{ 1, 0.0f, &state };
			g_test_commands.clear( );

			TestMode session;
			session.set_state_source( source );
			session.install_text( events, "p2sr_expect_state match_session 0\nss_map mp_coop_lobby_3\n", &record_log,
			                      &record_command );

			for( int index = 0; index < 4; ++index )
				events.dispatch( frame );

			const bool stopped = session.finished( ) && !session.passed( ) &&
			                     g_test_log.back( ).find( reading ) != std::string::npos;
			session.remove( );

			for( const std::string& command : g_test_commands ) {
				if( command == "ss_map mp_coop_lobby_3" )
					return false;
			}

			return stopped;
		}

		// demo playback, off in this state.
		bool fails_demo_playback( Events& events ) {
			game_state_t        state{ };
			const frame_event_t frame{ 1, 0.0f, &state };

			TestMode playback;
			playback.install_text( events, "p2sr_expect_state demo_playback 0\np2sr_expect_state demo_playback 1\n",
			                       &record_log, &record_command );

			for( int index = 0; index < 3; ++index )
				events.dispatch( frame );

			const bool playback_checked = playback.finished( ) && !playback.passed( ) &&
			                              g_test_log.back( ).find( "demo_playback is \"0\"" ) != std::string::npos;
			playback.remove( );

			return playback_checked;
		}

		// a coop guest whose partner isn't seen yet.
		bool fails_unseen_partner( Events& events ) {
			game_state_t guest_state{ };
			guest_state.m_coop_role = coop_role_t::guest;
			const frame_event_t guest_frame{ 1, 0.0f, &guest_state };
			TestMode            coop;
			coop.install_text(
			    events, "p2sr_expect_state coop_role guest\np2sr_expect_state partner 0\np2sr_expect_state partner 1\n",
			    &record_log, &record_command );

			for( int index = 0; index < 4; ++index )
				events.dispatch( guest_frame );

			const bool coop_checked = coop.finished( ) && !coop.passed( ) &&
			                          g_test_log.back( ).find( "partner is \"0\"" ) != std::string::npos;
			coop.remove( );

			return coop_checked;
		}

		// an event that never comes, with a short limit.
		bool fails_on_timeout( Events& events ) {
			game_state_t        state{ };
			const frame_event_t frame{ 1, 0.0f, &state };

			TestMode never;
			never.install_text( events, "p2sr_wait_event cm_flags 0.05\n", &record_log, &record_command );
			events.dispatch( frame );
			events.dispatch( frame );
			std::this_thread::sleep_for( std::chrono::milliseconds{ 80 } );
			events.dispatch( frame );
			const bool timeout = never.finished( ) && !never.passed( ) &&
			                     g_test_log.back( ).find( "didn't fire" ) != std::string::npos;
			never.remove( );

			return timeout;
		}

		// a script's own limit for the whole test.
		bool fails_past_its_limit( Events& events ) {
			game_state_t        state{ };
			const frame_event_t frame{ 1, 0.0f, &state };

			TestMode endless;
			endless.install_text( events, "p2sr_time_limit 0.05\np2sr_wait_seconds 60\n", &record_log, &record_command );
			events.dispatch( frame );
			events.dispatch( frame );
			const bool waiting = !endless.finished( );

			std::this_thread::sleep_for( std::chrono::milliseconds{ 80 } );
			events.dispatch( frame );
			const bool stopped = endless.finished( ) && !endless.passed( ) &&
			                     g_test_log.back( ).find( "the whole test took longer" ) != std::string::npos;
			endless.remove( );

			return waiting && stopped;
		}

		// a script's own failure.
		bool fails_on_request( Events& events ) {
			game_state_t        state{ };
			const frame_event_t frame{ 1, 0.0f, &state };

			TestMode failing;
			failing.install_text( events, "p2sr_fail checked by hand\n", &record_log, &record_command );
			events.dispatch( frame );
			events.dispatch( frame );
			const bool explicit_fail = failing.finished( ) &&
			                           g_test_log.back( ).find( "checked by hand" ) != std::string::npos;
			failing.remove( );

			return explicit_fail;
		}

		// an engine that refuses commands.
		bool fails_without_engine( Events& events ) {
			game_state_t        state{ };
			const frame_event_t frame{ 1, 0.0f, &state };

			TestMode no_engine;
			no_engine.install_text( events, "map x\n", &record_log, []( const char* ) { return false; } );
			events.dispatch( frame );
			const bool engine = no_engine.finished( ) && !no_engine.passed( );
			no_engine.remove( );

			return engine;
		}

		// a script that can't be read.
		bool fails_missing_script( Events& events ) {
			TestMode   bad;
			const bool unreadable = !bad.install( events, "no/such/script.cfg", &record_log, &record_command ) &&
			                        g_test_log.back( ).find( "can't read" ) != std::string::npos;

			return unreadable;
		}

		// a full frame listener table: the test fails at once instead of waiting for frames it never sees.
		bool fails_without_listener_room( ) {
			Events full;
			int    contexts[ Events::max_listeners ]{ };

			for( int& context : contexts )
				full.add_listener< frame_event_t >( []( void*, const frame_event_t& ) {}, &context );

			TestMode   crowded;
			const bool no_room = !crowded.install_text( full, "p2sr_wait 1\n", &record_log, &record_command ) &&
			                     g_test_log.back( ) == "[p2sr] test FAIL: no room for the test's event listeners" &&
			                     full.listener_count( event_t::frame ) == Events::max_listeners &&
			                     full.listener_count( event_t::map_loaded ) == 0;

			return no_room;
		}

		bool test_test_mode_failures( ) {
			Events events;

			// each way a script fails, one after the other on the same events.
			if( !stops_at_session( events, &session_answer, "match_session is \"1\"" ) ||
			    !stops_at_session( events, nullptr, "match_session is \"unknown\"" ) )
				return false;

			if( !fails_wrong_map( events ) || !fails_demo_playback( events ) || !fails_unseen_partner( events ) )
				return false;

			if( !fails_on_timeout( events ) || !fails_past_its_limit( events ) || !fails_on_request( events ) )
				return false;

			if( !fails_without_engine( events ) )
				return false;

			return fails_missing_script( events ) && fails_without_listener_room( );
		}

		// a whole client runs the script it was started with.
		bool test_scripted_test( ) {
			const TempFolder folder{ "scripted_test" };
			const auto       client = std::make_unique< Client >( );

			if( !client->startup( { folder.path( ), false, "no/such/script.cfg" } ) )
				return false;

			// nothing else is wrong with this one.
			const std::vector< std::string >& errors = client->errors( );

			const bool told = client->test_mode( ) && errors.size( ) == 1 &&
			                  starts_with( errors.front( ), "scripted_test: " );
			client->shutdown( );

			// start_core looks for it by this name.
			const std::vector< std::string >& names = component_names( );

			return told && std::count( names.begin( ), names.end( ), "scripted_test" ) == 1;
		}

		bool holds_client( const std::string& program ) {
			return program.find( ", which couldn't start" ) != std::string::npos;
		}

		// a header with a class that adds itself (component.h) brings the whole client into whatever includes it. the two
		// small programs have nothing of it.
		bool test_programs_without_client( ) {
			// with its symbols, as Linux builds it, the core is larger than what read_file takes by itself.
			constexpr std::size_t largest{ 256 * 1024 * 1024 };

			std::string core;
			std::string boot;
			std::string splash;
			if( !read_file( P2SR_CORE_LIBRARY, core, largest ) || !read_file( P2SR_BOOT_PROGRAM, boot, largest ) ||
			    !read_file( P2SR_SPLASH_PROGRAM, splash, largest ) )
				return false;

			return holds_client( core ) && !holds_client( boot ) && !holds_client( splash );
		}

		constexpr test_t tests[]{
		    { "test script", test_test_script },
		    { "test mode run", test_test_mode_run },
		    { "test mode same frame", test_test_mode_same_frame },
		    { "test mode timers", test_test_mode_timers },
		    { "test mode failures", test_test_mode_failures },
		    { "scripted test", test_scripted_test },
		    { "boot_split", test_boot_split },
		    { "boot_parse_launch", test_boot_parse_launch },
		    { "boot_launch_options", test_boot_launch_options },
		    { "boot_game_command_line", test_boot_game_command_line },
		    { "boot_direct_start", test_boot_direct_start },
		    { "boot_linux_command", test_boot_linux_command },
		    { "boot_linux_game_part", test_boot_linux_game_part },
		    { "boot_linux_runtime", test_boot_linux_runtime },
		    { "boot_writable_folders", test_boot_writable_folders },
		    { "boot_steam_files", test_boot_steam_files },
		    { "boot_module_path", test_boot_module_path },
		    { "boot_programs_without_client", test_programs_without_client },
		};
	}

	const add_tests_t add{ tests };
}
