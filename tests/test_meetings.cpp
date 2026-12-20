#include "cm_maps.h"
#include "demos/map_io.h"
#include "meetings/meetings.h"
#include "test_support.h"
#include "text.h"
#include "tests.h"
#include "user_data.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		using namespace meetings;

		// the shipped files (tools/meetings_import writes them).
		std::string base_folder( ) {
			return fixture_path( "../src/features/meetings/base" );
		}

		const meeting_t* find( const meetings_t& found, const char* name ) {
			for( const meeting_t& meeting : found.m_meetings ) {
				if( meeting.m_name == name )
					return &meeting;
			}
			return nullptr;
		}

		bool near( float value, float expected ) {
			return std::fabs( value - expected ) < 0.01f;
		}

		// an airlock as the airlock instance builds it: one team trigger,
		// relays per robot, a proxy, and the manager; brush models 1 and 2.
		constexpr char airlock_lump[] = R"({
"classname" "worldspawn"
}
{
"classname" "trigger_playerteam"
"targetname" "airlock_1-trigger_team_airlock"
"model" "*1"
"origin" "0 0 0"
"OnStartTouchBluePlayer" "airlock_1-relay_blue_in,Trigger,,0,-1"
"OnStartTouchOrangePlayer" "airlock_1-proxy,OnProxyRelay3,,0,-1"
}
{
"classname" "func_instance_io_proxy"
"targetname" "airlock_1-proxy"
"OnProxyRelay3" "airlock_1-relay_orange_in,Trigger,,0.5,-1"
}
{
"classname" "logic_relay"
"targetname" "airlock_1-relay_blue_in"
"OnTrigger" "airlock_1-coopman_airlock_success,SetStateBTrue,,0,-1"
}
{
"classname" "logic_relay"
"targetname" "airlock_1-relay_orange_in"
"OnTrigger" "airlock_1-coopman_airlock_success,SetStateATrue,,0,-1"
}
{
"classname" "logic_coop_manager"
"targetname" "airlock_1-coopman_airlock_success"
"OnChangeToAllTrue" "airlock_1-trigger_team_airlock,Kill,,0,1"
"OnChangeToAllTrue" "airlock_1-door_open,Trigger,,1,1"
"OnChangeToAllTrue" "airlock_1-missing,Trigger,,0,1"
"OnChangeToAllTrue" "airlock_1-proxy,OnProxyRelay2,,0.2,1"
}
{
"classname" "logic_relay"
"targetname" "airlock_1-door_open"
}
{
"classname" "trigger_playerteam"
"targetname" "orange-trigger_exit_lift"
"model" "*2"
"OnStartTouchOrangePlayer" "coopman_exit_level,SetStateATrue,,0,-1"
}
{
"classname" "trigger_playerteam"
"targetname" "blue-trigger_exit_lift"
"model" "*3"
"OnStartTouchBluePlayer" "coopman_exit_level,SetStateBTrue,,0,-1"
}
{
"classname" "logic_coop_manager"
"targetname" "coopman_exit_level"
"OnChangeToAllTrue" "timer_try_exit,Enable,,0,-1"
}
{
"classname" "logic_timer"
"targetname" "timer_try_exit"
}
{
"classname" "func_door_rotating"
"targetname" "lever_1-knob"
"speed" "300"
"distance" "150"
"wait" ".5"
"OnOpen" "levers,SetStateATrue,,0,-1"
"OnClose" "levers,SetStateAFalse,,0.1,-1"
}
{
"classname" "func_door_rotating"
"targetname" "lever_2-knob"
"speed" "300"
"distance" "150"
"wait" ".5"
"OnOpen" "levers,SetStateBTrue,,0,-1"
"OnClose" "levers,SetStateBFalse,,0.1,-1"
}
{
"classname" "logic_coop_manager"
"targetname" "levers"
"OnChangeToAllTrue" "door_open,Trigger,,0,-1"
}
{
"classname" "logic_relay"
"targetname" "door_open"
}
{
"classname" "prop_floor_button"
"targetname" "button_1"
"origin" "10 20 30"
"OnPressed" "counter,Add,1,0,-1"
"OnPressed" "counter,Subtract,1,2,-1"
}
{
"classname" "prop_floor_button"
"targetname" "button_2"
"origin" "40 50 60"
"OnPressed" "counter,Add,1,0,-1"
"OnPressed" "counter,Subtract,1,2,-1"
}
{
"classname" "math_counter"
"targetname" "counter"
"max" "2"
"OnHitMax" "door_open,Trigger,,0,-1"
}
{
"classname" "trigger_playerteam"
"model" "*1"
"OnStartTouchBluePlayer" "collide,SetStateATrue,,0,-1"
"OnStartTouchOrangePlayer" "collide,SetStateBTrue,,0,-1"
}
{
"classname" "logic_coop_manager"
"targetname" "collide"
"OnChangeToAllTrue" "door_open,Trigger,,0,-1"
}
{
"classname" "logic_coop_manager"
"targetname" "board-coopmanage_return_hub"
"OnChangeToAllTrue" "door_open,Trigger,,0,-1"
}
)";

		demos::map_io_t airlock_map( ) {
			const std::vector< demos::map_model_t > models{ { { }, {} }, { { -10, -20, 0 }, { 10, 20, 100 } }, { { 100, 0, 0 }, { 150, 40, 80 } }, { { 200, 0, 0 }, { 250, 40, 80 } } };
			demos::map_io_t                         io;
			demos::parse_map_io( airlock_lump, sizeof( airlock_lump ) - 1, models, io );
			return io;
		}

		// the reader on an entity-lump fixture: an airlock through relays and
		// a proxy, an exit with a box per robot, a lever both-press, a counter
		// both-press, logic it can't classify and logic a script sets.
		bool test_fixture( ) {
			meetings_t found;
			derive_meetings( airlock_map( ), "fixture", nullptr, found );
			const meeting_t* airlock = find( found, "airlock_1" );
			const meeting_t* exit    = find( found, "exit" );
			const meeting_t* levers  = find( found, "levers" );
			const meeting_t* counter = find( found, "counter" );

			// the earliest output to an entity that exists, not a Kill.
			const bool airlock_ok = airlock && airlock->m_kind == kind_t::airlock && airlock->m_boxes.size( ) == 1 && airlock->m_boxes[ 0 ].m_robot == robot_t::any &&
			                        near( airlock->m_boxes[ 0 ].m_maxs.m_y, 20.0f ) && airlock->m_target == "airlock_1-proxy" && airlock->m_input == "OnProxyRelay2" &&
			                        near( airlock->m_delay, 0.2f );
			const bool exit_ok = exit && exit->m_kind == kind_t::exit && exit->m_boxes.size( ) == 2 && exit->m_boxes[ 0 ].m_robot == robot_t::orange &&
			                     exit->m_boxes[ 1 ].m_robot == robot_t::blue && exit->m_target == "timer_try_exit" && &found.m_meetings.back( ) == exit;
			// a lever is down for 150 / 300 s, stays .5 s, and its release takes .1 s more.
			const bool levers_ok  = levers && levers->m_kind == kind_t::both_press && levers->m_presses.size( ) == 2 && near( levers->m_window, 1.1f );
			const bool counter_ok = counter && counter->m_kind == kind_t::both_press && near( counter->m_window, 2.0f ) && counter->m_presses.size( ) == 2 &&
			                        near( counter->m_presses[ 1 ].m_position.m_z, 60.0f ) && counter->m_target == "door_open";
			const bool others_ok = found.m_unclassified.size( ) == 1 && found.m_unclassified[ 0 ].m_logic == "collide" && found.m_not_meetings.size( ) == 1 &&
			                       found.m_not_meetings[ 0 ].m_logic == "board-coopmanage_return_hub";

			// a hand verdict and a hand kind; a hand entry the map doesn't give stays.
			meetings_t hand;
			hand.m_meetings.push_back( { "together", kind_t::sequence_end, true, "collide", { }, { }, 0.0f, "", "", 0.0f, "the robots meet here" } );
			hand.m_meetings.push_back( { "flags", kind_t::exit, true, "", { { robot_t::any, { 1, 2, 3 }, { 4, 5, 6 } } }, { }, 0.0f, "x", "Trigger", 0.0f, "" } );
			hand.m_not_meetings.push_back( { "levers", "a test says so", true } );
			meetings_t handled;
			derive_meetings( airlock_map( ), "fixture", &hand, handled );
			const meeting_t* together = find( handled, "together" );
			const bool       hand_ok  = together && together->m_hand && together->m_kind == kind_t::sequence_end && together->m_boxes.size( ) == 1 && together->m_target == "door_open" &&
			                     !find( handled, "levers" ) && handled.m_unclassified.empty( ) && handled.m_not_meetings.size( ) == 2 && find( handled, "flags" ) &&
			                     handled.m_meetings.back( ).m_kind == kind_t::exit;

			// and the file round-trips.
			meetings_t        read;
			std::string       error;
			const std::string text     = write_meetings( handled );
			const bool        round_ok = read_meetings( text.data( ), text.size( ), read, error ) && write_meetings( read ) == text;
			meetings_t        broken;
			const bool        refused = !read_meetings( "{ \"version\": 1, \"map\": \"x\", \"meetings\": [ { \"name\": \"a\", \"kind\": \"door\" } ] }", 70, broken, error );

			const bool ok = airlock_ok && exit_ok && levers_ok && counter_ok && others_ok && hand_ok && round_ok && refused;
			if( !ok )
				std::printf( "  airlock=%d exit=%d levers=%d (%g) counter=%d others=%d (%zu %zu) hand=%d round=%d (%s) refused=%d\n%s", airlock_ok, exit_ok, levers_ok,
				             levers ? levers->m_window : -1.0f, counter_ok, others_ok, found.m_unclassified.size( ), found.m_not_meetings.size( ), hand_ok, round_ok, error.c_str( ),
				             refused, text.c_str( ) );
			return ok;
		}

		// a brush entity's box is its model turned by its angles, as the game
		// turns its collision (#1458): Flings' airlock_2 trigger, a quarter
		// turn in its instance, fills the airlock between its walls.
		bool test_turned_box( ) {
			constexpr char                          lump[] = R"({
"classname" "trigger_playerteam"
"model" "*1"
"origin" "128 296 192"
"angles" "-0 -90 0"
}
{
"classname" "trigger_playerteam"
"model" "*1"
"origin" "128 296 192"
}
)";
			const std::vector< demos::map_model_t > models{ { { }, {} }, { { -184, -224, -64 }, { 184, 224, 64 } } };
			demos::map_io_t                         io;
			const bool                              parsed = demos::parse_map_io( lump, sizeof( lump ) - 1, models, io ) && io.m_entities.size( ) == 2;
			const auto                              is     = []( const demos::map_io_entity_t& entity, vector_t mins, vector_t maxs ) {
                return entity.m_box && near( entity.m_mins.m_x, mins.m_x ) && near( entity.m_mins.m_y, mins.m_y ) && near( entity.m_mins.m_z, mins.m_z ) &&
                       near( entity.m_maxs.m_x, maxs.m_x ) && near( entity.m_maxs.m_y, maxs.m_y ) && near( entity.m_maxs.m_z, maxs.m_z );
			};
			const bool ok = parsed && is( io.m_entities[ 0 ], { -96, 112, 128 }, { 352, 480, 256 } ) && is( io.m_entities[ 1 ], { -56, 72, 128 }, { 312, 520, 256 } );
			if( !ok && parsed )
				std::printf( "  turned %g %g %g .. %g %g %g\n", io.m_entities[ 0 ].m_mins.m_x, io.m_entities[ 0 ].m_mins.m_y, io.m_entities[ 0 ].m_mins.m_z,
				             io.m_entities[ 0 ].m_maxs.m_x, io.m_entities[ 0 ].m_maxs.m_y, io.m_entities[ 0 ].m_maxs.m_z );
			return ok;
		}

		// a nameless logic_branch_listener whose branches two self-resetting buttons set and
		// clear is a both-press named by its first OnAllTrue target, with no window, met by the
		// relay the map starts its response with (Buttons' race_buttons).
		bool test_press_group( ) {
			constexpr char    lump[] = R"({
"classname" "prop_button"
"targetname" "race_buttons"
"origin" "1 2 3"
"Delay" "8"
"OnPressed" "branch_1,SetValue,1,0,-1"
"OnButtonReset" "branch_1,SetValue,0,0,-1"
}
{
"classname" "prop_button"
"targetname" "race_buttons"
"origin" "4 5 6"
"Delay" "8"
"OnPressed" "branch_2,SetValue,1,0,-1"
"OnButtonReset" "branch_2,SetValue,0,0,-1"
}
{
"classname" "logic_branch"
"targetname" "branch_1"
}
{
"classname" "logic_branch"
"targetname" "branch_2"
}
{
"classname" "logic_branch_listener"
"Branch01" "branch_1"
"Branch02" "branch_2"
"OnAllTrue" "race_buttons,Lock,,0,1"
"OnAllTrue" "dropper-proxy,OnProxyRelay1,,0,1"
}
{
"classname" "func_instance_io_proxy"
"targetname" "dropper-proxy"
}
)";
			demos::map_io_t   io;
			meetings_t        found, round;
			std::string       error;
			const std::string text  = ( demos::parse_map_io( lump, sizeof( lump ) - 1, { }, io ), derive_meetings( io, "press_group", nullptr, found ), write_meetings( found ) );
			const meeting_t*  group = find( found, "race_buttons" );
			const bool        ok    = group && group->m_kind == kind_t::both_press && group->m_presses.size( ) == 2 && group->m_window < 0.0f && group->m_target == "dropper-proxy" &&
			                group->m_input == "OnProxyRelay1" && found.m_unclassified.empty( ) && text.find( "\"window\"" ) == std::string::npos &&
			                read_meetings( text.data( ), text.size( ), round, error ) && write_meetings( round ) == text;
			if( !ok )
				std::printf( "  press group %d, %s\n", group != nullptr, error.c_str( ) );
			return ok;
		}

		// every shipped file reads, is a coop map's and covers every coop
		// challenge mode chamber with nothing left unclassified.
		bool test_shipped( ) {
			namespace fs = std::filesystem;
			std::size_t     files{ };
			bool            ok = true;
			std::error_code error_code;
			for( const auto& entry : fs::directory_iterator( fs::u8path( base_folder( ) ), error_code ) ) {
				const std::string name = entry.path( ).filename( ).u8string( );
				if( !ends_with( name, extension ) )
					continue;
				++files;
				meetings_t        found;
				std::string       error;
				const std::string text = read_text( entry.path( ).u8string( ) );
				if( !read_meetings( text.data( ), text.size( ), found, error ) || found.m_map + extension != name ) {
					std::printf( "  %s: %s\n", name.c_str( ), error.c_str( ) );
					ok = false;
				}
			}

			for( const cm_map_t& map : cm_maps ) {
				if( map.m_mode != cm_mode_t::coop )
					continue;
				meetings_t  found;
				std::string error;
				if( !read_meetings( base_folder( ), map.m_file, found, error ) || !found.m_unclassified.empty( ) ||
				    std::none_of( found.m_meetings.begin( ), found.m_meetings.end( ), []( const meeting_t& meeting ) {
					    return meeting.m_kind == kind_t::start;
				    } ) ) {
					std::printf( "  %s: %s, %zu unclassified\n", map.m_file, error.empty( ) ? "no start" : error.c_str( ), found.m_unclassified.size( ) );
					ok = false;
				}
			}
			return ok && files > 0;
		}

		// the shipped files are what the reader makes of the installed maps
		// with the files' own hand entries (P2SR_TEST_GAME, the game's
		// folder; skipped without it). the maps are read where the game keeps
		// them and never copied.
		bool test_installed_maps( ) {
			const std::string game = os::environment_variable( "P2SR_TEST_GAME" );
			if( game.empty( ) ) {
				std::printf( "    installed maps: skipped (no P2SR_TEST_GAME)\n" );
				return true;
			}

			bool        ok = true;
			std::size_t read{ };
			for( const cm_map_t& map : cm_maps ) {
				if( map.m_mode != cm_mode_t::coop )
					continue;
				demos::map_io_t io;
				meetings_t      shipped, derived;
				std::string     error;
				if( !demos::read_map_io( demos::map_file( game, map.m_file ), io ) || !read_meetings( base_folder( ), map.m_file, shipped, error ) ) {
					std::printf( "  %s: %s\n", map.m_file, error.empty( ) ? "map not read" : error.c_str( ) );
					ok = false;
					continue;
				}
				++read;
				derive_meetings( io, map.m_file, &shipped, derived );
				if( write_meetings( derived ) != write_meetings( shipped ) ) {
					std::printf( "  %s: the shipped file isn't what the map gives; run scripts/meetings_base.ps1\n", map.m_file );
					ok = false;
				}
			}

			// Lasers: airlock 1 and the exit; Fling Crushers: its first door, both presses within 2 s.
			meetings_t      lasers, crushers;
			std::string     error;
			demos::map_io_t io;
			const bool      lasers_ok = demos::read_map_io( demos::map_file( game, "mp_coop_laser_2" ), io ) && ( derive_meetings( io, "mp_coop_laser_2", nullptr, lasers ), true ) &&
			                       find( lasers, "airlock_1" ) && find( lasers, "airlock_1" )->m_kind == kind_t::airlock && find( lasers, "exit" ) &&
			                       find( lasers, "exit" )->m_boxes.size( ) == 2;
			const bool crushers_ok = demos::read_map_io( demos::map_file( game, "mp_coop_fling_crushers" ), io ) &&
			                         ( derive_meetings( io, "mp_coop_fling_crushers", nullptr, crushers ), true ) && find( crushers, "counter_startdoor" ) &&
			                         find( crushers, "counter_startdoor" )->m_kind == kind_t::both_press && near( find( crushers, "counter_startdoor" )->m_window, 2.0f ) &&
			                         find( crushers, "counter_startdoor" )->m_target == "transition_exit_doorway_1";
			if( !lasers_ok || !crushers_ok )
				std::printf( "  lasers=%d crushers=%d\n", lasers_ok, crushers_ok );
			std::printf( "    installed maps: %zu coop chambers read\n", read );
			return ok && lasers_ok && crushers_ok && read == 48;
		}

		constexpr test_t tests[]{
		    { "meetings read from an entity lump", test_fixture },
		    { "meetings boxes of turned brush entities", test_turned_box },
		    { "meetings press group of a branch listener", test_press_group },
		    { "meetings shipped files", test_shipped },
		    { "meetings shipped files match the installed maps", test_installed_maps },
		};
	}

	// meetings tests go here, in this file only.
	test_table_t meetings_tests( ) noexcept {
		return make_table( tests );
	}
}
