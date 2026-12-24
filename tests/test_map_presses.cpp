#include "cm_maps.h"
#include "demo_files/map_presses.h"
#include "tests.h"
#include "user_data.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <string>
#include <vector>

// a coop map's press groups (demo_files/map_presses.h): the buttons and levers
// whose logic goes on only once all of them are down; and the boxes of its
// brush entities (demo_files/map_io.h).
namespace p2sr::tests {
	namespace {
		std::vector< demos::press_group_t > groups_of( const char* lump, demos::map_io_t& io ) {
			return demos::parse_map_io( lump, std::string{ lump }.size( ), { }, io )
			           ? demos::press_groups( io )
			           : std::vector< demos::press_group_t >{ };
		}

		bool is( const demos::map_press_t& press, const char* entity, const char* hears, float lasts ) {
			return press.m_entity == entity && press.m_hears == hears && std::fabs( press.m_lasts - lasts ) < 0.01f;
		}

		float shortest_of( const demos::press_group_t& group ) {
			float shortest = group.m_presses.front( ).m_lasts;

			for( const demos::map_press_t& press : group.m_presses )
				shortest = std::min( shortest, press.m_lasts );

			return shortest;
		}

		// two levers, two held plates, and two managers that aren't groups.
		constexpr char managers_lump[] = R"({
"classname" "func_door_rotating"
"targetname" "lever_1"
"speed" "300"
"distance" "150"
"wait" ".5"
"OnOpen" "levers,SetStateATrue,,0,-1"
"OnClose" "levers,SetStateAFalse,,0.1,-1"
}
{
"classname" "func_door_rotating"
"targetname" "lever_2"
"speed" "300"
"distance" "150"
"wait" "1.5"
"OnOpen" "relay_2,Trigger,,0.2,-1"
"OnClose" "levers,SetStateBFalse,,0,-1"
}
{
"classname" "logic_relay"
"targetname" "relay_2"
"OnTrigger" "levers,SetStateBTrue,,0.1,-1"
}
{
"classname" "logic_coop_manager"
"targetname" "levers"
"OnChangeToAllTrue" "door,Open,,0,-1"
}
{
"classname" "prop_floor_button"
"origin" "1 2 3"
"OnPressed" "plates,SetStateATrue,,0,-1"
"OnUnPressed" "plates,SetStateAFalse,,0,-1"
}
{
"classname" "prop_floor_button"
"origin" "4 5 6"
"OnPressed" "plates,SetStateBTrue,,0,-1"
"OnUnPressed" "plates,SetStateBFalse,,0,-1"
}
{
"classname" "logic_coop_manager"
"targetname" "plates"
"OnChangeToAllTrue" "door,Open,,0,-1"
}
{
"classname" "trigger_playerteam"
"targetname" "zone"
"OnStartTouch" "half,SetStateBTrue,,0,-1"
"OnEndTouch" "half,SetStateBFalse,,0,-1"
}
{
"classname" "prop_button"
"targetname" "one"
"Delay" "3"
"OnPressed" "half,SetStateATrue,,0,-1"
"OnPressed" "stays,SetStateATrue,,0,-1"
"OnButtonReset" "half,SetStateAFalse,,0,-1"
}
{
"classname" "prop_button"
"targetname" "two"
"OnPressed" "stays,SetStateBTrue,,0,-1"
}
{
"classname" "logic_coop_manager"
"targetname" "half"
"OnChangeToAllTrue" "door,Open,,0,-1"
}
{
"classname" "logic_coop_manager"
"targetname" "stays"
"OnChangeToAllTrue" "door,Open,,0,-1"
}
)";

		// a manager's two levers, one through a relay; two plates that are
		// held; a manager with a trigger's half and one whose press nothing
		// takes back aren't groups.
		bool test_managers( ) {
			// read the lump's press groups.
			demos::map_io_t                           io;
			const std::vector< demos::press_group_t > groups = groups_of( managers_lump, io );

			// down for 150 / 300 s, then the wait and the outputs' delays.
			const bool ok = groups.size( ) == 2 && groups[ 0 ].m_presses.size( ) == 2 &&
			                is( groups[ 0 ].m_presses[ 0 ], "lever_1", "levers", 1.1f ) &&
			                is( groups[ 0 ].m_presses[ 1 ], "lever_2", "levers", 1.7f ) &&
			                io.m_entities[ groups[ 1 ].m_entity ].m_target_name == "plates" &&
			                groups[ 1 ].m_presses.size( ) == 2 &&
			                is( groups[ 1 ].m_presses[ 0 ], "prop_floor_button", "plates", 0.0f ) &&
			                groups[ 1 ].m_presses[ 1 ].m_position.m_z == 6.0f;
			if( !ok )
				std::printf( "  managers: %zu groups\n", groups.size( ) );

			return ok;
		}

		// two buttons' branches, then both counters.
		constexpr char counters_lump[] = R"({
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
"classname" "logic_branch_listener"
"Branch01" "branch_1"
"Branch02" "branch_2"
"OnAllTrue" "race_buttons,Lock,,0,1"
}
{
"classname" "logic_branch_listener"
"Branch01" "branch_1"
"Branch02" "laser_branch"
"OnAllTrue" "door,Open,,0,1"
}
{
"classname" "prop_laser_catcher"
"targetname" "catcher"
"OnPowered" "laser_branch,SetValue,1,0,-1"
"OnUnpowered" "laser_branch,SetValue,0,0,-1"
}
{
"classname" "prop_floor_button"
"targetname" "button_1"
"OnPressed" "counter,Add,1,0,-1"
"OnPressed" "counter,Subtract,1,2,-1"
}
{
"classname" "prop_floor_button"
"targetname" "button_2"
"OnPressed" "counter,Add,1,0.5,-1"
"OnPressed" "counter,Subtract,1,2,-1"
}
{
"classname" "math_counter"
"targetname" "counter"
"max" "2"
"OnHitMax" "door,Open,,0,-1"
}
{
"classname" "prop_floor_button"
"targetname" "plate_1"
"OnPressed" "held,Add,1,0,-1"
"OnUnPressed" "held,Subtract,1,0,-1"
}
{
"classname" "prop_floor_button"
"targetname" "plate_2"
"OnPressed" "held,Add,1,0,-1"
"OnUnPressed" "held,Subtract,1,0,-1"
}
{
"classname" "math_counter"
"targetname" "held"
"max" "2"
"OnHitMax" "door,Open,,0,-1"
}
)";

		// a nameless listener's branches, set by two self-resetting buttons of one name, each heard by its own;
		// a counter two buttons add to for 2 s each, and one two plates add to while they are held.
		bool test_listener_and_counter( ) {
			// read the lump's press groups.
			demos::map_io_t                           io;
			const std::vector< demos::press_group_t > groups = groups_of( counters_lump, io );

			// three groups: the listener's branches, the counter and the held plates.
			const bool ok = groups.size( ) == 3 && groups[ 0 ].m_presses.size( ) == 2 &&
			                is( groups[ 0 ].m_presses[ 0 ], "race_buttons", "branch_1", 8.0f ) &&
			                is( groups[ 0 ].m_presses[ 1 ], "race_buttons", "branch_2", 8.0f ) &&
			                groups[ 1 ].m_presses.size( ) == 2 &&
			                is( groups[ 1 ].m_presses[ 0 ], "button_1", "counter", 2.0f ) &&
			                is( groups[ 1 ].m_presses[ 1 ], "button_2", "counter", 1.5f ) &&
			                groups[ 2 ].m_presses.size( ) == 2 &&
			                is( groups[ 2 ].m_presses[ 1 ], "plate_2", "held", 0.0f );
			if( !ok )
				std::printf( "  listener and counter: %zu groups\n", groups.size( ) );

			return ok;
		}

		// the one group each of these chambers has.
		const struct expected_group_t {
			const char* m_map;
			const char* m_logic;
			std::size_t m_presses;
			float       m_lasts;
		} expected_groups[]{
		    { "mp_coop_fan", "@door_manager", 2, 0.79f },
		    { "mp_coop_fling_1", "coopman_buttons_1", 2, 4.5f },
		    { "mp_coop_fling_3", "coop_man_buttons", 2, 0.0f },
		    { "mp_coop_fling_crushers", "counter_startdoor", 2, 2.0f },
		    { "mp_coop_paint_conversion", "coopman_turret_door1", 2, 0.79f },
		    { "mp_coop_paint_longjump_intro", "coopman_turret_door1", 2, 1.54f },
		    { "mp_coop_paint_speed_fling", "box_dropper_counter", 2, 0.0f },
		    { "mp_coop_race_2", "", 4, 8.0f },
		    { "mp_coop_separation_1", "split_counter", 2, 0.0f },
		    { "mp_coop_teambts", "coopman_turret_door1", 2, 0.89f },
		    { "mp_coop_wall_5", "coopman_turret_door1", 2, 0.79f },
		};

		// is this one of the expected groups?
		bool expected_group( const char* map, const std::string& logic, const demos::press_group_t& group,
		                     float lasts ) {
			for( const expected_group_t& one : expected_groups ) {
				if( std::string{ map } == one.m_map && logic == one.m_logic &&
				    group.m_presses.size( ) == one.m_presses && std::fabs( lasts - one.m_lasts ) < 0.01f )
					return true;
			}

			return false;
		}

		// every press group of the installed coop chambers (P2SR_TEST_GAME, the
		// game's folder; skipped without it): the logic, its presses, and how
		// long the shortest counts.
		bool test_installed_maps( ) {
			// the game's folder, when there is one.
			const std::string game = os::environment_variable( "P2SR_TEST_GAME" );
			if( game.empty( ) ) {
				std::printf( "    installed maps: skipped (no P2SR_TEST_GAME)\n" );
				return true;
			}

			// every group of every coop chamber must be one of those.
			std::size_t found{ }, read{ };
			bool        ok = true;

			for( const cm_map_t& map : cm_maps ) {
				demos::map_io_t io;

				if( map.m_mode != cm_mode_t::coop || !demos::read_map_io( demos::map_file( game, map.m_file ), io ) )
					continue;

				++read;

				for( const demos::press_group_t& group : demos::press_groups( io ) ) {
					const std::string& logic = io.m_entities[ group.m_entity ].m_target_name;
					const float        lasts = shortest_of( group );
					const bool         known = expected_group( map.m_file, logic, group, lasts );

					if( !known )
						std::printf( "  %s: %s, %zu presses, %.2f s\n", map.m_file, logic.c_str( ),
						             group.m_presses.size( ), lasts );

					ok = ok && known;
					++found;
				}
			}

			// all chambers were read and every expected group was found.
			std::printf( "    installed maps: %zu press groups in %zu coop chambers\n", found, read );
			return ok && found == std::size( expected_groups ) && read == 48;
		}

		// the same model twice, the first turned a quarter.
		constexpr char turned_lump[] = R"({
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

		bool close_to( float value, float expected ) {
			return std::fabs( value - expected ) < 0.01f;
		}

		// does the entity have this box?
		bool is( const demos::map_io_entity_t& entity, vector_t mins, vector_t maxs ) {
			return entity.m_box && close_to( entity.m_mins.m_x, mins.m_x ) && close_to( entity.m_mins.m_y, mins.m_y ) &&
			       close_to( entity.m_mins.m_z, mins.m_z ) && close_to( entity.m_maxs.m_x, maxs.m_x ) &&
			       close_to( entity.m_maxs.m_y, maxs.m_y ) && close_to( entity.m_maxs.m_z, maxs.m_z );
		}

		// a brush entity's box is its model turned by its angles, as the game
		// turns its collision: Flings' airlock_2 trigger, a quarter
		// turn in its instance, fills the airlock between its walls.
		bool test_turned_box( ) {
			// parse it with the model's box.
			const std::vector< demos::map_model_t > models{ { { }, {} }, { { -184, -224, -64 }, { 184, 224, 64 } } };
			demos::map_io_t                         io;

			const bool parsed = demos::parse_map_io( turned_lump, sizeof( turned_lump ) - 1, models, io ) &&
			                    io.m_entities.size( ) == 2;

			// the turned one has its sides swapped around the origin.
			const bool ok = parsed && is( io.m_entities[ 0 ], { -96, 112, 128 }, { 352, 480, 256 } ) &&
			                is( io.m_entities[ 1 ], { -56, 72, 128 }, { 312, 520, 256 } );
			if( !ok && parsed )
				std::printf( "  turned %g %g %g .. %g %g %g\n", io.m_entities[ 0 ].m_mins.m_x,
				             io.m_entities[ 0 ].m_mins.m_y, io.m_entities[ 0 ].m_mins.m_z,
				             io.m_entities[ 0 ].m_maxs.m_x, io.m_entities[ 0 ].m_maxs.m_y,
				             io.m_entities[ 0 ].m_maxs.m_z );

			return ok;
		}

		constexpr test_t tests[]{
		    { "map presses of managers", test_managers },
		    { "map presses of a listener and a counter", test_listener_and_counter },
		    { "map presses of the installed maps", test_installed_maps },
		    { "map boxes of turned brush entities", test_turned_box },
		};
	}

	test_table_t map_presses_tests( ) noexcept {
		return make_table( tests );
	}
}
