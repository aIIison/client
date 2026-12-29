#include "boards/board_runs.h"
#include "boards/demo_rules.h"
#include "files.h"
#include "user_data.h"
#include "store.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "triggers/triggers.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace p2sr::tests {
	namespace {
		// a split set's entity and portal rules judged from what a
		// demo shows, through the map's outputs.
		constexpr char rules_map[]{
		    "{ \"classname\" \"worldspawn\" }\n"
		    "{ \"classname\" \"trigger_once\" \"model\" \"*1\" \"spawnflags\" \"1\" \"OnStartTouch\" "
		    "\"door_0-proxy\x1bOnProxyRelay2\x1b\x1b"
		    "0\x1b"
		    "1\" }\n"
		    "{ \"classname\" \"func_instance_io_proxy\" \"targetname\" \"door_0-proxy\" \"OnProxyRelay2\" "
		    "\"door_0-door\x1bOpen\x1b\x1b"
		    "0\x1b-1\" }\n"
		    "{ \"classname\" \"prop_testchamber_door\" \"targetname\" \"door_0-door\" \"OnOpen\" "
		    "\"door_0-opened\x1bTrigger\x1b\x1b"
		    "0.5\x1b-1\" }\n"
		    "{ \"classname\" \"logic_relay\" \"targetname\" \"door_0-opened\" }\n"
		    "{ \"classname\" \"prop_button\" \"targetname\" \"button_1\" \"OnPressed\" "
		    "\"button_relay\x1bTrigger\x1b\x1b"
		    "1\x1b-1\" }\n"
		    "{ \"classname\" \"logic_relay\" \"targetname\" \"button_relay\" \"OnTrigger\" \"panel\x1b"
		    "Enable\x1b\x1b"
		    "0\x1b-1\" \"OnTrigger\" \"late_trigger\x1b"
		    "Enable\x1b\x1b"
		    "0\x1b-1\" }\n"
		    "{ \"classname\" \"trigger_multiple\" \"model\" \"*2\" \"spawnflags\" \"8\" \"OnStartTouch\" "
		    "\"cube_relay\x1bTrigger\x1b\x1b"
		    "0\x1b-1\" }\n"
		    "{ \"classname\" \"logic_relay\" \"targetname\" \"cube_relay\" }\n"
		    "{ \"classname\" \"logic_script\" \"targetname\" \"@glados\" }\n"
		    "{ \"classname\" \"trigger_once\" \"targetname\" \"late_trigger\" \"model\" \"*3\" \"spawnflags\" \"1\" "
		    "\"StartDisabled\" \"1\" \"OnStartTouch\" \"late_relay\x1bTrigger\x1b\x1b"
		    "0\x1b-1\" }\n"
		    "{ \"classname\" \"logic_relay\" \"targetname\" \"late_relay\" }\n"
		    "{ \"classname\" \"prop_floor_button\" \"origin\" \"0 500 0\" \"OnPressed\" "
		    "\"unnamed_relay\x1bTrigger\x1b\x1b"
		    "0\x1b-1\" }\n"
		    "{ \"classname\" \"logic_relay\" \"targetname\" \"unnamed_relay\" }\n"
		    "{ \"classname\" \"math_counter\" \"targetname\" \"counter\" \"names\" \"a,b,c,d\" \"OutValue\" \"case\x1b"
		    "InValue\x1b\x1b"
		    "0\x1b-1\" }\n" };

		bool rules_set( const char* rules, triggers::trigger_set_t& set ) {
			const std::string text =
			    std::string{ R"({ "version": 1, "name": "Rules", "maps": [ "sp_a1_intro3" ], "rules": [ )" } + rules +
			    " ] }";
			std::string error;

			return triggers::read_set( text.data( ), text.size( ), set, error );
		}

		// an entity lump of a portal detector that runs a script, and a movie.
		// clang-format off: an entity lump as a map holds it.
		constexpr char moon_map[]{ "{ \"classname\" \"worldspawn\" }\n"
		                           "{ \"classname\" \"func_portal_detector\" \"model\" \"*1\" \"OnStartTouchPortal\" "
		                           "\"@glados\x1bRunScriptCode\x1b"
		                           "BBPortalPlaced()\x1b"
		                           "0\x1b-1\" }\n"
		                           "{ \"classname\" \"logic_script\" \"targetname\" \"@glados\" }\n"
		                           "{ \"classname\" \"logic_playmovie\" \"targetname\" \"movie_outro\" }\n" };
		// clang-format on

		// the demo's commands as the file has them.
		bool reads_the_demos_commands( ) {
			std::vector< std::uint8_t > bytes = demo_bytes( "mp_coop_paint_longjump_intro", 400 );
			add_frame( bytes, sdk::dem_consolecmd, 350 );
			const char line[]{ "playvideo_exitcommand_nointerrupt coop_outro end_movie movie_outro" };
			add_int( bytes, static_cast< std::int32_t >( sizeof( line ) ) );
			bytes.insert( bytes.end( ), line, line + sizeof( line ) );
			add_frame( bytes, sdk::dem_stop, 400 );
			std::vector< demos::console_command_t > read;

			const bool file = demos::read_console_commands( bytes.data( ), bytes.size( ), read ) && read.size( ) == 1 &&
			                  read[ 0 ].m_tick == 350 && read[ 0 ].m_text == line;

			if( !file )
				std::printf( "    portal and movie: file %d\n", file );

			return file;
		}

		// a portal placed in a portal detector's box (the moon shot)
		// and a movie the server had the player play (coop's outro, a
		// command the demo keeps) judge the inputs they send and get.
		bool test_demo_rules_portal_and_movie( ) {
			const std::vector< demos::map_model_t > models{ { { 0, 0, 0 }, { 0, 0, 0 } },
			                                                { { 900, -100, -100 }, { 1100, 100, 100 } } };
			demos::map_io_t                         map;
			triggers::trigger_set_t                 set;

			if( !demos::parse_map_io( moon_map, sizeof( moon_map ) - 1, models, map ) ||
			    !rules_set(
			        R"rules({ "name": "Moon", "kind": "entity", "target_name": "@glados", "input": "RunScriptCode", "parameter": "BBPortalPlaced()", "action": "start"
		},
			    { "name": "Outro", "kind": "entity", "target_name": "movie_outro", "input": "PlayMovieForAllPlayers" })rules",
			        set ) )
				return false;

			// a portal beside the box on server tick 1100, one in it on 1300; the outro's line on demo tick 350,
			// another movie's before it.
			std::vector< demos::demo_position_t > positions;
			std::vector< demos::server_tick_t >   ticks;

			for( std::int32_t tick = 0; tick <= 400; tick += 2 ) {
				positions.push_back( { tick, { 0.0f, 0.0f, 0.0f } } );
				ticks.push_back( { tick, tick + 1000 } );
			}

			std::vector< demos::gate_change_t > gates( 2 );

			for( std::size_t index = 0; index < gates.size( ); ++index ) {
				gates[ index ].m_kind     = demos::gate_kind_t::portal;
				gates[ index ].m_prop     = demos::gate_prop_t::activated;
				gates[ index ].m_value    = 1;
				gates[ index ].m_tick     = index == 0 ? 1100 : 1300;
				gates[ index ].m_position = { index == 0 ? 800.0f : 1000.0f, 0.0f, 0.0f };
			}

			const std::vector< demos::console_command_t > commands{
			    { 200, "playvideo_exitcommand_nointerrupt intro end_movie other_movie" },
			    { 350, "playvideo_exitcommand_nointerrupt coop_outro end_movie movie_outro\n" } };

			// both rules are judged, and each fires once, from what the demo shows.
			std::vector< boards::judgement_t > judged;
			boards::judge_rules( &map, set, false, judged );
			std::vector< triggers::replay_event_t > events;
			boards::rule_events( map, set, judged, { &positions, nullptr, &gates, &ticks, false, &commands }, events );
			const bool passed = judged.size( ) == 2 && judged[ 0 ] == boards::judgement_t::judged &&
			                    judged[ 1 ] == boards::judgement_t::judged && events.size( ) == 2 &&
			                    events[ 0 ].m_tick == 300 && events[ 0 ].m_rule == &set.m_rules[ 0 ] &&
			                    events[ 1 ].m_tick == 350 && events[ 1 ].m_rule == &set.m_rules[ 1 ];

			const bool file = reads_the_demos_commands( );

			if( !passed )
				std::printf( "    portal and movie: judged %zu events %zu\n", judged.size( ), events.size( ) );

			return passed && file;
		}

		// the rules of rules_map's entities, one of each way of judging.
		constexpr char every_rule[]{ R"({ "name": "Start", "kind": "load", "action": "force_start" },
		    { "name": "Door", "kind": "entity", "target_name": "door_0-proxy", "input": "OnProxyRelay2" },
		    { "name": "Opened", "kind": "entity", "target_name": "door_0-opened", "input": "Trigger" },
		    { "name": "Button", "kind": "entity", "target_name": "button_relay", "input": "Trigger" },
		    { "name": "Refire", "kind": "entity", "target_name": "button_relay", "input": "EnableRefire" },
		    { "name": "Portal", "kind": "portal", "center": [ 500, 0, 0 ], "size": [ 100, 100, 100 ], "angle": 0 },
		    { "name": "Script", "kind": "entity", "target_name": "@glados", "input": "RunScriptCode" },
		    { "name": "Cube", "kind": "entity", "target_name": "cube_relay", "input": "Trigger" },
		    { "name": "After", "kind": "entity", "target_name": "button_relay", "input": "Trigger", "after": "Script" },
		    { "name": "Late", "kind": "entity", "target_name": "late_relay", "input": "Trigger" },
		    { "name": "Unnamed", "kind": "entity", "target_name": "unnamed_relay", "input": "Trigger" },
		    { "name": "Flags", "kind": "flags", "action": "stop" })" };

		// what a demo shows: the player walks into the trigger on tick 185; on server ticks (demo + 1000) a button
		// opens a trigger reached on 335 (1250), an orange portal is placed (1300) and an unnamed button goes down
		// (1350).
		struct demo_scene_t {
			std::vector< demos::demo_position_t > m_positions;
			std::vector< demos::server_tick_t >   m_ticks;
			std::vector< demos::press_change_t >  m_presses{ 2 };
			std::vector< demos::gate_change_t >   m_gates{ 1 };

			demo_scene_t( ) {
				for( std::int32_t tick = 100; tick <= 400; tick += 2 ) {
					m_positions.push_back( { tick, { -100.5f + static_cast< float >( tick - 100 ), 0.0f, 0.0f } } );
					m_ticks.push_back( { tick, tick + 1000 } );
				}

				m_presses[ 0 ].m_tick = 1250;
				m_presses[ 0 ].m_down = true;
				copy_text( m_presses[ 0 ].m_name, "button_1" );
				m_presses[ 1 ].m_tick     = 1350;
				m_presses[ 1 ].m_down     = true;
				m_presses[ 1 ].m_position = { 0.0f, 500.0f, 0.0f };
				m_gates[ 0 ].m_tick       = 1300;
				m_gates[ 0 ].m_kind       = demos::gate_kind_t::portal;
				m_gates[ 0 ].m_prop       = demos::gate_prop_t::activated;
				m_gates[ 0 ].m_value      = 1;
				m_gates[ 0 ].m_owner      = 1;
				m_gates[ 0 ].m_portal     = 2;
				m_gates[ 0 ].m_position   = { 500.0f, 10.0f, 0.0f };
			}
		};

		// is the split at that place the one named, at its tick?
		bool split_is( const split_t ( &splits )[ 8 ], std::size_t count, std::size_t index, const char* name,
		               std::int32_t ticks ) {
			return index < count && std::strcmp( splits[ index ].m_name, name ) == 0 &&
			       splits[ index ].m_ticks == ticks;
		}

		// the door opens on the touch, the button's relay a second after the press and its refire a tick later; a
		// script's input, a cubes-only trigger and every rule after those can't be judged.
		bool rules_are_judged_from_the_demo( const demos::map_io_t& map, const triggers::trigger_set_t& set,
		                                     std::size_t& count ) {
			demo_scene_t                       scene;
			std::vector< boards::judgement_t > judged;
			boards::judge_rules( &map, set, false, judged );
			std::vector< triggers::replay_event_t > events;
			boards::rule_events( map, set, judged,
			                     { &scene.m_positions, &scene.m_presses, &scene.m_gates, &scene.m_ticks, false },
			                     events );
			std::vector< triggers::replay_point_t > points;

			for( const demos::demo_position_t& position : scene.m_positions )
				points.push_back( { position.m_tick, position.m_origin } );

			split_t splits[ 8 ]{ };
			count = boards::judged_enough( set, judged )
			            ? triggers::replay_splits( set, "cm", { points.data( ), points.size( ) },
			                                       { events.data( ), events.size( ) }, splits, 8 )
			            : 0;

			return count == 7 && split_is( splits, count, 0, "Door", 85 ) &&
			       split_is( splits, count, 1, "Opened", 115 ) && split_is( splits, count, 2, "Portal", 200 ) &&
			       split_is( splits, count, 3, "Button", 210 ) && split_is( splits, count, 4, "Refire", 211 ) &&
			       split_is( splits, count, 5, "Late", 235 ) && split_is( splits, count, 6, "Unnamed", 250 ) &&
			       boards::unjudged_names( set, judged ) == "Script, Cube, After" &&
			       judged.back( ) == boards::judgement_t::skipped;
		}

		bool test_demo_rules( ) {
			// the map's entities and their outputs are read from the lump.
			const std::vector< demos::map_model_t > models{ { { 0, 0, 0 }, { 0, 0, 0 } },
			                                                { { 0, -64, 0 }, { 64, 64, 64 } },
			                                                { { 900, 900, 0 }, { 964, 964, 64 } },
			                                                { { 150, -64, 0 }, { 250, 64, 64 } } };
			demos::map_io_t                         map;

			const bool parsed = demos::parse_map_io( rules_map, sizeof( rules_map ) - 1, models, map ) &&
			                    map.m_entities.size( ) == 15 && map.m_entities[ 1 ].m_box &&
			                    map.m_entities[ 1 ].m_maxs.m_x == 64.0f && map.m_outputs.size( ) == 10 &&
			                    map.m_entities[ 12 ].m_origin.m_y == 500.0f && map.m_outputs[ 2 ].m_delay == 0.5f &&
			                    map.m_outputs[ 0 ].m_times == 1 && map.m_outputs[ 9 ].m_input == "InValue";

			triggers::trigger_set_t set;
			const bool              read = rules_set( every_rule, set );

			std::size_t count{ };
			const bool  judging = rules_are_judged_from_the_demo( map, set, count );

			// in coop the partner may touch the trigger first: only the button is judged.
			std::vector< boards::judgement_t > judged;
			boards::judge_rules( &map, set, true, judged );
			const bool coop = judged[ 1 ] == boards::judgement_t::unjudged &&
			                  judged[ 3 ] == boards::judgement_t::judged && judged[ 5 ] == boards::judgement_t::judged;

			// a set that starts on a rule nothing judges gives no splits.
			triggers::trigger_set_t scripted;
			const bool              script_start = rules_set(
                R"({ "name": "Start", "kind": "entity", "target_name": "@glados", "input": "RunScriptCode", "action": "start" },
			    { "name": "Button", "kind": "entity", "target_name": "button_relay", "input": "Trigger" })",
                scripted );
			boards::judge_rules( &map, scripted, false, judged );
			const bool unstarted = script_start && !boards::judged_enough( scripted, judged );

			// without the map file, only positions judge.
			boards::judge_rules( nullptr, set, false, judged );
			const bool no_map = judged[ 1 ] == boards::judgement_t::unjudged &&
			                    judged[ 5 ] == boards::judgement_t::judged;

			const bool passed = parsed && read && judging && coop && unstarted && no_map;
			if( !passed )
				std::printf( "    demo rules: parsed %d read %d judging %d (%u splits, unjudged %s) coop %d unstarted "
				             "%d no map %d\n",
				             parsed, read, judging, static_cast< unsigned >( count ),
				             boards::unjudged_names( set, judged ).c_str( ), coop, unstarted, no_map );

			return passed;
		}

		// how many of the shipped sets can be judged how far.
		struct shipped_counts_t {
			std::size_t m_sets{ };
			std::size_t m_full{ };
			std::size_t m_replayable{ };
			std::size_t m_enough{ };
		};

		// judges one shipped set against the game's map of it, and counts what came out.
		void count_shipped_set( const std::filesystem::path& file, const std::string& game, shipped_counts_t& counts ) {
			const std::string       text = read_text( file.u8string( ) );
			triggers::trigger_set_t set;
			std::string             problem;

			if( !ends_with( file.filename( ).u8string( ), ".triggers.json" ) ||
			    !triggers::read_set( text.data( ), text.size( ), set, problem ) || set.m_maps.empty( ) )
				return;

			++counts.m_sets;
			counts.m_replayable += triggers::replayable( set ) ? 1u : 0u;
			demos::map_io_t map;
			const bool      read = demos::read_map_io( demos::map_file( game, set.m_maps[ 0 ].c_str( ) ), map );

			std::vector< boards::judgement_t > judged;
			boards::judge_rules( read ? &map : nullptr, set, starts_with( set.m_maps[ 0 ], "mp_" ), judged );
			const std::string unjudged = boards::unjudged_names( set, judged );
			counts.m_full += unjudged.empty( ) ? 1u : 0u;
			counts.m_enough += boards::judged_enough( set, judged ) ? 1u : 0u;

			if( !unjudged.empty( ) )
				std::printf( "    %s (%s): can't judge %s\n", set.m_maps[ 0 ].c_str( ), read ? "map read" : "no map",
				             unjudged.c_str( ) );
		}

		// replays Portal Gun's WR (22.43) and holds its splits against the board's segments: Door Trigger 5.10, Drop
		// Trigger 9.66, Orange Portal Trigger 20.20 and End Door Trigger 21.33.
		bool portal_gun_wr_matches( const std::string& game, const std::string& demo ) {
			namespace fs = std::filesystem;
			std::error_code   error;
			const TempFolder  folder{ "demo_rules" };
			const std::string user_data = folder.path( );
			const std::string path      = triggers::user_path( user_data.c_str( ), "sp_a1_intro3" );
			fs::create_directories( fs::u8path( path ).parent_path( ), error );
			split_t splits[ 8 ]{ };

			boards::demo_replay_t request{ };
			request.m_path        = demo.c_str( );
			request.m_user_data   = user_data.c_str( );
			request.m_map         = "sp_a1_intro3";
			request.m_game_root   = game.c_str( );
			request.m_final_ticks = 1346;
			request.m_splits      = splits;
			request.m_capacity    = 8;

			boards::replayed_run_t run;
			const bool             replayed =
			    write_file( path,
			                read_text( fixture_path( "../src/features/triggers/base/sp_a1_intro3.triggers.json" ) ) ) &&
			    boards::replay_demo( request, run ) == boards::run_status_t::ready;
			const std::int32_t board[]{ 306, 580, 838,
			                            898, 1212, 1280 };  // Portal Entry 13.96 and Passthrough 14.96 too
			bool               close = replayed && run.m_count == 6;

			for( std::size_t index = 0; index < run.m_count; ++index ) {
				std::printf( "    %s %d (board %d)\n", splits[ index ].m_name, splits[ index ].m_ticks,
				             index < 6 ? board[ index ] : 0 );
				close = close && index < 6 && std::abs( splits[ index ].m_ticks - board[ index ] ) <= 2;
			}

			if( !close )
				std::printf( "    Portal Gun WR: %u splits, can't judge %s\n", static_cast< unsigned >( run.m_count ),
				             run.m_unjudged.c_str( ) );

			return close;
		}

		// the shipped sets against the game's maps and a SAR WR demo
		// (P2SR_TEST_GAME, the game's folder, and P2SR_TEST_DEMOS with
		// board_166711.dem, Portal Gun's WR); skipped without them.
		bool test_demo_rules_shipped( ) {
			namespace fs            = std::filesystem;
			const std::string game  = os::environment_variable( "P2SR_TEST_GAME" );
			const std::string demos = os::environment_variable( "P2SR_TEST_DEMOS" );

			if( game.empty( ) ) {
				std::printf( "    shipped sets' entity rules: skipped (no P2SR_TEST_GAME)\n" );
				return true;
			}

			shipped_counts_t counts;
			std::error_code  error;
			const fs::path   base = fs::u8path( fixture_path( "../src/features/triggers/base" ) );

			for( const std::string& name : names_in( base ) )
				count_shipped_set( base / fs::u8path( name ), game, counts );

			const auto [ sets, full, replayable, enough ] = counts;

			std::printf( "    shipped sets: %u, full splits from positions alone %u, with entity data %u; the judged "
			             "splits of %u\n",
			             static_cast< unsigned >( sets ), static_cast< unsigned >( replayable ),
			             static_cast< unsigned >( full ), static_cast< unsigned >( enough ) );

			// the WR's demo is only checked where it is at hand.
			const std::string demo = demos + "/board_166711.dem";

			if( demos.empty( ) || !fs::exists( fs::u8path( demo ), error ) )
				return sets > 0 && full > replayable;

			const bool close = portal_gun_wr_matches( game, demo );

			return sets > 0 && full > replayable && close;
		}

		constexpr test_t tests[]{
		    { "boards demo rules judged", test_demo_rules },
		    { "boards demo rules portal detector and movie", test_demo_rules_portal_and_movie },
		    { "boards demo rules: shipped sets and a WR", test_demo_rules_shipped },
		};
	}

	test_table_t demo_rules_tests( ) noexcept {
		return make_table( tests );
	}
}
