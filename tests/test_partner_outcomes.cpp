#include "demo_files/demo_entities.h"
#include "demo_files/demo_gates.h"
#include "demo_files/demo_presses.h"
#include "partner_gates_support.h"
#include "recorded_partner/falls.h"
#include "recorded_partner/press_ticks.h"
#include "recorded_partner/replay.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "user_data.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		using recorded_partner::clock_save_t;
		using recorded_partner::close_portal_command;
		using recorded_partner::deliver_command;
		using recorded_partner::follow_t;
		using recorded_partner::linked_portal;
		using recorded_partner::match_reach;
		using recorded_partner::misplaced;
		using recorded_partner::outcome_early;
		using recorded_partner::outcome_kind_t;
		using recorded_partner::outcome_late;
		using recorded_partner::outcomes_from;
		using recorded_partner::own_portal_t;
		using recorded_partner::partner_held_t;
		using recorded_partner::partner_outcome_t;
		using recorded_partner::path_at;
		using recorded_partner::path_t;
		using recorded_partner::place_portal_command;
		using recorded_partner::player_script;
		using recorded_partner::portal_fallback;
		using recorded_partner::portal_fallback_t;
		using recorded_partner::portal_lands;
		using recorded_partner::portal_owner;
		using recorded_partner::relay_command;
		using recorded_partner::relay_heard;
		using recorded_partner::use_distance;

		// our game's button 20, a cube at 33 by the run's, and our player's portal
		// gun with its pair of portals at 11 and 12.
		void add_used_things( hold_rig_t& rig ) {
			rig.m_entities[ 20 ].m_class    = "prop_button";
			rig.m_entities[ 33 ].m_class    = "prop_weighted_cube";
			rig.m_entities[ 33 ].m_position = { 62.0f, 0.0f, 40.0f };
			rig.m_entities[ 1 ].m_class     = "player";
			rig.m_entities[ 1 ].m_weapon    = 10;
			rig.m_entities[ 10 ].m_class    = "weapon_portalgun";
			rig.m_entities[ 10 ].m_linkage  = 1;

			for( const std::int32_t index : { 11, 12 } ) {
				rig.m_entities[ index ].m_class   = "prop_portal";
				rig.m_entities[ index ].m_linkage = 1;
				rig.m_entities[ index ].m_second  = index == 12;
			}
		}

		// the command played at a use of the run's: of the entity it used, through
		// its portal there; ours: our game has those things; swap: our colors swapped.
		player_command_t played_use( std::int16_t used, std::int16_t through, bool ours, bool swap ) {
			// the run: a use at its 650, its portal 124, and its cube 32 carried.
			replay_demo_t demo = walking_run( );
			demo.m_commands[ 50 ].m_command.m_buttons |= sdk::IN_USE;
			demo.m_commands[ 50 ].m_command.m_used         = used;
			demo.m_commands[ 50 ].m_command.m_used_through = through;

			gate_t portal{ };
			portal.m_kind   = gate_kind_t::portal;
			portal.m_entity = 124;
			portal.m_owner  = 1;
			portal.m_portal = 1;
			portal.m_open   = 610;
			portal.m_close  = -1;
			demo.m_gates.push_back( portal );

			partner_held_t cube{ };
			cube.m_entity = 32;
			cube.m_from   = 652;
			cube.m_to     = 690;
			cube.m_path.push_back( { 652, { 60.0f, 0.0f, 40.0f }, { }, { }, 0, 0, 652 } );
			demo.m_held.push_back( cube );

			hold_rig_t rig( std::move( demo ) );
			rig.m_replay.set_swap_portals( swap );

			if( ours )
				add_used_things( rig );

			rig.m_replay.start( 1000 );
			return rig.command( 1050 );
		}

		// does the command press use on this entity, through this portal?
		bool uses_entity( const player_command_t& command, std::int32_t used, std::int32_t through ) {
			return ( command.m_buttons & sdk::IN_USE ) != 0 && command.m_used == used &&
			       command.m_used_through == through;
		}

		// what the run's client used goes to our server as ours: a map's
		// button by the run's index, a carried object as a pickup finds it,
		// through our portal for the run's; none when ours isn't there.
		bool test_uses_ours( ) {
			// a button, a carried cube found where it is, and both colors' portals;
			// none for a portal we don't know, things we haven't or no use at all.
			const bool good = uses_entity( played_use( 20, 0, true, false ), 20, 0 ) &&
			                  uses_entity( played_use( 32, 0, true, false ), 33, 0 ) &&
			                  uses_entity( played_use( 20, 124, true, false ), 20, 11 ) &&
			                  uses_entity( played_use( 20, 124, true, true ), 20, 12 ) &&
			                  uses_entity( played_use( 20, 125, true, false ), 0, 0 ) &&
			                  uses_entity( played_use( 20, 0, false, false ), 0, 0 ) &&
			                  uses_entity( played_use( 32, 0, false, false ), 0, 0 ) &&
			                  uses_entity( played_use( 0, 0, true, false ), 0, 0 );
			if( !good )
				std::printf(
				    "    uses ours: %d %d, cube %d, through %d, swapped %d, unknown portal %d, none of ours %d\n",
				    played_use( 20, 0, true, false ).m_used, played_use( 20, 0, true, false ).m_buttons,
				    played_use( 32, 0, true, false ).m_used, played_use( 20, 124, true, false ).m_used_through,
				    played_use( 20, 124, true, true ).m_used_through, played_use( 20, 125, true, false ).m_used,
				    played_use( 20, 0, false, false ).m_used );

			return good;
		}

		// one tick followed, the partner found at x.
		follow_t follow_at( Replay& replay, std::int32_t tick, float x ) {
			player_state_t player{ };
			player.m_known    = true;
			player.m_position = { x, 0.0f, 0.0f };

			return replay.follow( tick, player );
		}

		// placed on its run, a step through a portal is a teleport to its far side,
		// once; every other step is a placement.
		bool test_through_portal( ) {
			// a run that jumps 950 units after its 650.
			replay_demo_t demo = walking_run( );

			for( demos::demo_moment_t& moment : demo.m_moments ) {
				if( moment.m_tick > 650 )
					moment.m_position.m_x += 950.0f;
			}

			hold_rig_t rig( demo );
			Replay&    replay  = rig.m_replay;
			const bool started = replay.start( 1000 );

			// up to the jump it is only placed.
			bool walked = true;

			for( std::int32_t tick = 1000; tick <= 1050; ++tick )
				walked = walked && follow_at( replay, tick, static_cast< float >( tick - 1000 ) ) == follow_t::none &&
				         !rig.m_moved;

			// at the jump it is teleported.
			const bool through = follow_at( replay, 1051, 50.0f ) == follow_t::none && rig.m_moved &&
			                     std::fabs( rig.m_moved_to.m_x - 1001.0f ) < 0.001f && replay.jumps( ) == 1;

			// and placed again after it.
			const bool on = follow_at( replay, 1052, 1001.0f ) == follow_t::none && !rig.m_moved &&
			                std::fabs( rig.m_moved_to.m_x - 1002.0f ) < 0.001f && replay.jumps( ) == 1;
			if( !( started && walked && through && on ) )
				std::printf( "    through a portal: started %d walked %d through %d (%.1f) on %d\n", started, walked,
				             through, static_cast< double >( rig.m_moved_to.m_x ), on );

			return started && walked && through && on;
		}

		// the run's press of a button, as an outcome.
		partner_outcome_t button_press( ) {
			partner_outcome_t press{ };
			press.m_tick     = 682;
			press.m_kind     = outcome_kind_t::press;
			press.m_entity   = 110;
			press.m_position = { 4040.0f, -470.5f, 160.0f };
			copy_text( press.m_name, sizeof( press.m_name ), "button_fling_1" );

			return press;
		}

		// the run's pickup of the unnamed entity 49.
		partner_outcome_t ball_pickup( ) {
			partner_outcome_t pickup = button_press( );
			pickup.m_kind            = outcome_kind_t::pickup;
			pickup.m_entity          = 49;
			pickup.m_name[ 0 ]       = '\0';

			return pickup;
		}

		bool has( const std::string& text, const char* part ) {
			return text.find( part ) != std::string::npos;
		}

		// does doing an outcome of this kind for the orange player run part?
		bool delivers( outcome_kind_t kind, const char* part, std::string& line ) {
			const bool carried = kind == outcome_kind_t::pickup || kind == outcome_kind_t::drop;

			partner_outcome_t one = carried ? ball_pickup( ) : button_press( );
			one.m_kind            = kind;

			return deliver_command( one, 1, "prop_weighted_cube", { 1.0f, 2.0f, 3.0f }, line ) && has( line, part ) &&
			       has( line, player_script( 1 ) );
		}

		// the relay's parameter read back, and only from our own relay.
		bool relay_is_heard( ) {
			std::int32_t slot{ -1 }, entity{ -1 };
			bool         down{ };

			return relay_heard( "p2sr_outcome", "FireUser4", "p2sr 1 110 1", slot, entity, down ) && slot == 1 &&
			       entity == 110 && down &&
			       relay_heard( "P2SR_OUTCOME", "fireuser4", "p2sr 0 49 0", slot, entity, down ) && slot == 0 &&
			       entity == 49 && !down && !relay_heard( "other", "FireUser4", "p2sr 1 110 1", slot, entity, down ) &&
			       !relay_heard( "p2sr_outcome", "FireUser1", "p2sr 1 110 1", slot, entity, down ) &&
			       !relay_heard( "p2sr_outcome", "FireUser4", "p2sr 2 110 1", slot, entity, down ) &&
			       !relay_heard( "p2sr_outcome", "FireUser4", "p2sr 1 110 1 2", slot, entity, down ) &&
			       !relay_heard( "p2sr_outcome", "FireUser4", "p2sr 1 110", slot, entity, down ) &&
			       !relay_heard( "p2sr_outcome", "FireUser4", nullptr, slot, entity, down );
		}

		// the console lines that set up an outcome's relay and do it for the
		// player, and the relay's parameter read back.
		bool test_outcome_commands( ) {
			const partner_outcome_t press  = button_press( );
			const partner_outcome_t pickup = ball_pickup( );
			partner_outcome_t       portal = press;
			portal.m_kind                  = outcome_kind_t::portal;
			portal.m_entity                = -1;
			const vector_t at{ 1.0f, 2.0f, 3.0f };

			// a named button and an unnamed cube get a relay; a portal, a third
			// player and an entity without name or class don't.
			std::string relay, ball, none, quoted, line;
			const bool  relays =
			    relay_command( press, 1, nullptr, at, relay ) &&
			    has( relay, R"(FindByNameNearest("button_fling_1",Vector(4040.00,-470.50,160.00),64))" ) &&
			    has( relay, "OnPressed p2sr_outcome:FireUser4:p2sr 1 110 1:0:-1" ) &&
			    has( relay, "OnUnPressed p2sr_outcome:FireUser4:p2sr 1 110 0:0:-1" ) &&
			    relay_command( pickup, 0, "prop_weighted_cube", at, ball ) &&
			    has( ball, R"(FindByClassnameNearest("prop_weighted_cube",Vector(1.00,2.00,3.00),32))" ) &&
			    has( ball, "OnPhysGunPickup p2sr_outcome:FireUser4:p2sr 0 49 1:0:-1" ) &&
			    has( ball, "OnPhysGunDrop" ) && !relay_command( portal, 1, nullptr, at, none ) &&
			    !relay_command( press, 2, nullptr, at, none ) && !relay_command( pickup, 0, nullptr, at, none );

			// a name that would end the script's string or the console line is refused.
			bool refused = true;
			for( const char* name : { "a\"b", "a\nquit\n", "a\rquit", "a;quit", "a\\" } ) {
				partner_outcome_t bad = press;
				copy_text( bad.m_name, sizeof( bad.m_name ), name );
				refused = refused && !relay_command( bad, 1, nullptr, at, quoted ) &&
				          !deliver_command( bad, 1, nullptr, at, quoted );
			}

			// an unnamed button: the one of its class where the run's stood.
			partner_outcome_t unnamed = press;
			unnamed.m_name[ 0 ]       = '\0';
			std::string by_class;
			const bool  placed =
			    relay_command( unnamed, 1, "prop_button", unnamed.m_position, by_class ) && by_class.size( ) < 512 &&
			    has( by_class, R"(FindByClassnameNearest("prop_button",Vector(4040.00,-470.50,160.00),32))" ) &&
			    !relay_command( unnamed, 1, nullptr, at, none );

			// each kind of outcome has its own input; a portal has none.
			const bool delivered = delivers( outcome_kind_t::press, R"("PressIn","",0,)", line ) &&
			                       delivers( outcome_kind_t::release, R"("PressOut","",0,)", line ) &&
			                       delivers( outcome_kind_t::use, R"("Use","",0,)", line ) &&
			                       delivers( outcome_kind_t::pickup, R"("Use","",0,)", line ) &&
			                       delivers( outcome_kind_t::drop, R"("ForceDropPhysObjects")", line ) &&
			                       !deliver_command( portal, 1, nullptr, at, line );

			const bool heard = relay_is_heard( );
			if( !( relays && refused && placed && delivered && heard ) )
				std::printf(
				    "    outcome commands: relays %d (%s) refused %d placed %d (%s) delivered %d (%s) heard %d\n",
				    relays, relay.c_str( ), refused, placed, by_class.c_str( ), delivered, line.c_str( ), heard );

			return relays && refused && placed && delivered && heard;
		}

		// each press's release follows it: none of a button the other robot pressed.
		// every outcome is after the run's start and in tick order.
		bool outcomes_in_order( const replay_demo_t& demo ) {
			bool                        ordered = !demo.m_outcomes.empty( );
			std::int32_t                last{ demo.m_run_start };
			std::vector< std::int32_t > down;

			for( const partner_outcome_t& outcome : demo.m_outcomes ) {
				ordered = ordered && outcome.m_tick > demo.m_run_start && outcome.m_tick >= last;
				last    = outcome.m_tick;

				if( outcome.m_kind == outcome_kind_t::press )
					down.push_back( outcome.m_entity );

				else if( outcome.m_kind == outcome_kind_t::release ) {
					const auto pressed = std::find( down.begin( ), down.end( ), outcome.m_entity );
					ordered            = ordered && pressed != down.end( );

					if( pressed != down.end( ) )
						down.erase( pressed );
				}
			}

			return ordered;
		}

		// the ten coop world records with board demos (P2SR_TEST_DEMOS): each
		// partner's outcomes read, in order.
		bool test_world_record_outcomes( ) {
			const std::string folder = os::environment_variable( "P2SR_TEST_DEMOS" );
			std::string       probe;

			if( folder.empty( ) || !read_board_demo( folder, "184544", probe ) ) {
				std::printf( "    world record outcomes: skipped (P2SR_TEST_DEMOS has no board demos)\n" );
				return true;
			}

			struct pair_t {
				const char* m_map;
				const char* m_partner;  // orange's
				const char* m_other;
			};

			constexpr pair_t pairs[]{
			    { "Doors", "184544", "184545" },
			    { "Buttons", "111780", "111781" },
			    { "Lasers", "67591", "67590" },
			    { "Laser Crusher", "156179", "156180" },
			    { "Flings", "131850", "131849" },
			    { "Infinifling", "160257", "160256" },
			    { "Vertical Flings", "95164", "95163" },
			    { "Fling Crushers", "124194", "124195" },
			    { "Bridge Testing", "129453", "129454" },
			    { "Wall Repulsion", "85067", "85066" },
			};
			bool all = true;

			for( const pair_t& pair : pairs ) {
				replay_demo_t demo;
				const bool    read = replay_of( folder, pair.m_partner, pair.m_other, 1, demo );

				if( read && outcomes_in_order( demo ) )
					continue;

				std::printf( "    world record outcomes: %s read %d, %zu outcomes\n", pair.m_map, read,
				             demo.m_outcomes.size( ) );
				all = false;
			}

			return all;
		}

		// a portal open from the run's tick open, at x.
		gate_t open_portal( std::int32_t owner, std::int32_t number, float x, std::int32_t open ) {
			gate_t gate     = named( "portal", gate_kind_t::portal );
			gate.m_owner    = owner;
			gate.m_portal   = number;
			gate.m_position = { x, 0.0f, 0.0f };
			gate.m_open     = open;

			return gate;
		}

		// is a use at the run's tick from the eye to x this far?
		bool use_is_far( const std::vector< gate_t >& gates, std::int32_t tick, float x, float wanted ) {
			const float distance = use_distance( gates, tick, { 30.0f, 0.0f, 0.0f }, { x, 0.0f, 0.0f } );

			return std::fabs( distance - wanted ) < 0.01f;
		}

		bool uses_entity_of( const replay_demo_t& demo, std::int32_t entity ) {
			for( const partner_outcome_t& outcome : demo.m_outcomes ) {
				if( outcome.m_kind == outcome_kind_t::use && outcome.m_entity == entity )
					return true;
			}

			return false;
		}

		// a use reaches through a pair of portals open then; Buttons' lower
		// race_buttons are used through the floor portals beside them.
		bool test_use_through_portals( ) {
			const std::vector< gate_t > gates{ open_portal( 1, 1, 0.0f, 10 ), open_portal( 1, 2, 1000.0f, 10 ),
			                                   open_portal( 2, 1, 2000.0f, 10 ) };

			// through blue's pair; straight before it is placed, past blue's 1 and
			// orange's 1 (no pair), and when that is shorter.
			bool good = use_is_far( gates, 20, 1060.0f, 90.0f ) && use_is_far( gates, 5, 1060.0f, 1030.0f ) &&
			            use_is_far( gates, 20, 2050.0f, 1080.0f ) && use_is_far( gates, 20, 40.0f, 10.0f );
			if( !good )
				std::printf( "    use through portals: distances\n" );

			const std::string folder = os::environment_variable( "P2SR_TEST_DEMOS" );
			std::string       probe;

			if( folder.empty( ) || !read_board_demo( folder, "111780", probe ) ) {
				std::printf( "    use through portals: Buttons skipped (P2SR_TEST_DEMOS has no board demos)\n" );
				return good;
			}

			// the WR's orange uses race_buttons 44 and 43 through its floor portal,
			// blue 50 and 59; neither the other's.
			replay_demo_t orange, blue;

			const bool read = replay_of( folder, "111780", "111781", 1, orange ) &&
			                  replay_of( folder, "111781", "111780", 0, blue );
			if( !read || !uses_entity_of( orange, 44 ) || !uses_entity_of( orange, 43 ) ||
			    uses_entity_of( orange, 50 ) || !uses_entity_of( blue, 50 ) || !uses_entity_of( blue, 59 ) ||
			    uses_entity_of( blue, 44 ) ) {
				std::printf( "    use through portals: Buttons read %d, orange 44 %d 43 %d, blue 50 %d 59 %d\n", read,
				             uses_entity_of( orange, 44 ), uses_entity_of( orange, 43 ), uses_entity_of( blue, 50 ),
				             uses_entity_of( blue, 59 ) );
				good = false;
			}

			return good;
		}

		// a replay's world for its outcomes: the console lines it runs.
		struct outcome_world_t {
			std::vector< std::string > m_lines;
		};

		bool keep_line( void* context, const char* line ) {
			static_cast< outcome_world_t* >( context )->m_lines.emplace_back( line );
			return true;
		}

		replay_sources_t outcome_sources( outcome_world_t& world ) {
			replay_sources_t sources = idle_sources( &world );
			sources.m_run            = keep_line;

			return sources;
		}

		// is the nth of these presses of this kind on this tick?
		bool press_is( const std::vector< const partner_outcome_t* >& presses, std::size_t index, outcome_kind_t kind,
		               std::int32_t tick ) {
			return index < presses.size( ) && presses[ index ]->m_kind == kind && presses[ index ]->m_tick == tick;
		}

		// the demo's outcomes name both of orange's presses of button_fling_1, and
		// none of blue's button_fling_2; the door opens at 687.
		bool fling_presses_listed( bool read, const replay_demo_t& demo,
		                           std::vector< const partner_outcome_t* >& presses ) {
			const gate_t* door = find_gate( demo.m_gates, "transition_exit_doorway_1" );
			bool          blue{ };

			for( const partner_outcome_t& outcome : demo.m_outcomes ) {
				if( std::strcmp( outcome.m_name, "button_fling_1" ) == 0 && outcome.m_tick < 700 )
					presses.push_back( &outcome );

				blue = blue || std::strcmp( outcome.m_name, "button_fling_2" ) == 0;
			}

			const bool listed = read && door && door->m_open == 687 && presses.size( ) == 4 &&
			                    press_is( presses, 0, outcome_kind_t::press, 681 ) &&
			                    press_is( presses, 1, outcome_kind_t::release, 683 ) &&
			                    press_is( presses, 2, outcome_kind_t::press, 687 ) &&
			                    press_is( presses, 3, outcome_kind_t::release, 691 ) && !blue;
			if( listed )
				return true;

			std::printf( "    fling crushers outcomes: read %d door %d, %zu of button_fling_1, blue's %d:\n", read,
			             door ? door->m_open : -1, presses.size( ), blue );

			for( const partner_outcome_t& outcome : demo.m_outcomes )
				std::printf( "      %d %s %s %d\n", outcome.m_tick, outcome_kind_name( outcome.m_kind ), outcome.m_name,
				             outcome.m_entity );

			return false;
		}

		// what was done to button_fling_1 by these lines, in order: "in" and "out";
		// armed: its relay was set up.
		std::vector< std::string > fling_presses_done( const std::vector< std::string >& lines, bool& armed ) {
			std::vector< std::string > done;

			for( const std::string& line : lines ) {
				if( line.find( "button_fling_1" ) == std::string::npos )
					continue;

				if( line.find( "AddOutput" ) != std::string::npos )
					armed = true;

				else if( line.find( "PressIn" ) != std::string::npos )
					done.emplace_back( "in" );

				else if( line.find( "PressOut" ) != std::string::npos )
					done.emplace_back( "out" );
			}

			return done;
		}

		// Fling Crushers (P2SR_TEST_DEMOS): the start door opens on two presses of
		// button_fling_1 within 2 s. played back, the smoothed path touches the
		// button once, so the second press is done for the partner.
		bool test_fling_crushers_outcomes( ) {
			const std::string folder = os::environment_variable( "P2SR_TEST_DEMOS" );
			std::string       probe;

			if( folder.empty( ) || !read_board_demo( folder, "124194", probe ) ) {
				std::printf( "    fling crushers outcomes: skipped (P2SR_TEST_DEMOS has no board demos)\n" );
				return true;
			}

			// hero (orange, 124194) and Rex (blue, host, 124195); the partner plays orange.
			replay_demo_t                           demo;
			const bool                              read = replay_of( folder, "124194", "124195", 1, demo );
			std::vector< const partner_outcome_t* > presses;

			if( !fling_presses_listed( read, demo, presses ) )
				return false;

			// played: our game makes the first press and nothing more.
			outcome_world_t        world;
			Replay                 replay;
			constexpr std::int32_t start     = 1000;
			const std::int32_t     run_start = demo.m_run_start;
			replay.set_sources( outcome_sources( world ), "test" );
			replay.use( demo, 1 );
			replay.start( start );
			char first[ 48 ];
			std::snprintf( first, sizeof( first ), "p2sr 1 %d 1", presses[ 0 ]->m_entity );

			for( std::int32_t tick = start; tick <= start + 700 - run_start; ++tick ) {
				if( tick == start + 681 - run_start )
					replay.heard( "p2sr_outcome", "FireUser4", first, tick );

				// the partner is found on the run's path.
				player_state_t partner{ };
				partner.m_known = true;
				path_t at{ };
				path_at( replay.demo( ).m_moments, replay.player_tick( tick ), at );
				partner.m_position = at.m_position;
				replay.follow( tick, partner );
			}

			// the button is let go of, pressed again and let go of, on the run's ticks.
			bool                             armed{ };
			const std::vector< std::string > done = fling_presses_done( world.m_lines, armed );

			const bool played = armed && presses[ 0 ]->m_landed == start + 681 - run_start && done.size( ) == 3 &&
			                    done[ 0 ] == "out" && done[ 1 ] == "in" && done[ 2 ] == "out" &&
			                    presses[ 1 ]->m_delivered == start + 684 - run_start &&
			                    presses[ 2 ]->m_delivered == start + 688 - run_start &&
			                    presses[ 3 ]->m_delivered == start + 692 - run_start && replay.outcomes_landed( ) == 1;
			if( !played )
				std::printf( "    fling crushers outcomes: armed %d, first landed %d, %zu done, delivered %d %d (%u "
				             "landed %u delivered %u missed)\n",
				             armed, presses[ 0 ]->m_landed, done.size( ), presses[ 1 ]->m_delivered,
				             presses[ 2 ]->m_delivered, replay.outcomes_landed( ), replay.outcomes_delivered( ),
				             replay.outcomes_missed( ) );

			return played;
		}

		// the run's orange portal of this number, shot on tick.
		partner_outcome_t orange_portal( std::int32_t number, std::int32_t tick, const vector_t& at,
		                                 const vector_t& angles ) {
			partner_outcome_t portal{ };
			portal.m_tick     = tick;
			portal.m_kind     = outcome_kind_t::portal;
			portal.m_entity   = -1;
			portal.m_portal   = number;
			portal.m_position = at;
			portal.m_angles   = angles;
			copy_text( portal.m_name, sizeof( portal.m_name ), number == 1 ? "orange portal 1" : "orange portal 2" );

			return portal;
		}

		partner_outcome_t first_shot( ) {
			return orange_portal( 1, 620, { 100.0f, 0.0f, 0.0f }, { 0.0f, 90.0f, 0.0f } );
		}

		partner_outcome_t second_shot( ) {
			return orange_portal( 2, 640, { 200.0f, 0.0f, 64.0f }, { -90.0f, 0.0f, 0.0f } );
		}

		// whether a shot of ours counts, and what is done when none did.
		bool portal_decided( ) {
			const partner_outcome_t first  = first_shot( );
			const partner_outcome_t second = second_shot( );
			const own_portal_t      none{ };
			const own_portal_t      known{ { 260.0f, 0.0f, 64.0f }, true };
			partner_outcome_t       landed = first;
			landed.m_landed                = 1020;

			return portal_lands( first, 0, { 120.0f, 0.0f, 0.0f }, 620 ) &&
			       portal_lands( first, 0, { 100.0f, 0.0f, 0.0f }, 620 - outcome_early ) &&
			       !portal_lands( first, 1, { 100.0f, 0.0f, 0.0f }, 620 ) &&
			       !portal_lands( first, 0, { 100.0f, 51.0f, 0.0f }, 620 ) &&
			       !portal_lands( first, 0, { 100.0f, 0.0f, 0.0f }, 620 + outcome_late + 1 ) &&
			       portal_fallback( landed, known, 947 ) == portal_fallback_t::landed &&
			       portal_fallback( second, known, -1 ) == portal_fallback_t::place &&
			       portal_fallback( second, none, -1 ) == portal_fallback_t::no_portal &&
			       portal_fallback( second, known, 947 ) == portal_fallback_t::linked &&
			       portal_fallback( second, none, 947 ) == portal_fallback_t::linked;
		}

		// a portal we placed before is found where it was, and moved as player 1,
		// whichever robot has the controls.
		bool portal_commanded( std::string& line ) {
			const partner_outcome_t second = second_shot( );
			const own_portal_t      known{ { 260.0f, 0.0f, 64.0f }, true };
			std::string             refused;
			partner_outcome_t       press = first_shot( );
			press.m_kind                  = outcome_kind_t::press;

			return place_portal_command( second, portal_fallback_t::place, known, -1, line ) &&
			       line.rfind( "cmd1 script ", 0 ) == 0 &&
			       line.find( R"(FindByClassnameNearest("prop_portal",Vector(260.00,0.00,64.00),8))" ) !=
			           std::string::npos &&
			       line.find( R"("NewLocation","200.000 0.000 64.000 -90.000 0.000 0.000",0,null,null)" ) !=
			           std::string::npos &&
			       line.find( "p2sr_f" ) == std::string::npos &&
			       !place_portal_command( press, portal_fallback_t::place, known, -1, refused ) &&
			       !place_portal_command( second, portal_fallback_t::no_portal, known, -1, refused ) &&
			       !place_portal_command( second, portal_fallback_t::linked, known, -1, refused );
		}

		// a game where orange (player 2) holds the gun 60 of linkage 2, whose pair
		// is 124 and 947; blue's gun and pair are linkage 1.
		struct linked_world_t {
			outcome_world_t m_outcomes;
			bool            m_gun{ true };
			bool            m_placed{ };
		};

		bool linked_entity( void* context, std::int32_t index, server_entity_t& entity ) {
			entity            = { };
			const auto& world = *static_cast< linked_world_t* >( context );

			if( index == 2 ) {
				entity.m_class  = "player";
				entity.m_weapon = world.m_gun ? 60 : -1;
			}

			else if( index == 60 || index == 61 ) {
				entity.m_class   = "weapon_portalgun";
				entity.m_linkage = index == 60 ? 2 : 1;
			}

			else if( index == 124 || index == 936 || index == 939 || index == 947 ) {
				entity.m_class   = "prop_portal";
				entity.m_linkage = index == 936 || index == 939 ? 1 : 2;
				entity.m_second  = index == 939 || index == 947;
				entity.m_placed  = index != 947 && world.m_placed;
			}

			else
				return false;

			return true;
		}

		bool keep_linked_line( void* context, const char* line ) {
			static_cast< linked_world_t* >( context )->m_outcomes.m_lines.emplace_back( line );
			return true;
		}

		// a portal never placed yet, or one of the map's own, is found by its
		// portal gun's linkage group.
		bool portal_linked( std::string& line ) {
			linked_world_t world;

			return linked_portal( linked_entity, &world, 1, 1 ) == 124 &&
			       linked_portal( linked_entity, &world, 1, 2 ) == 947 &&
			       linked_portal( linked_entity, &world, 0, 2 ) == -1 && linked_portal( nullptr, &world, 1, 2 ) == -1 &&
			       place_portal_command( second_shot( ), portal_fallback_t::linked, { }, 947, line ) &&
			       line.rfind( "cmd1 script ", 0 ) == 0 &&
			       line.find( R"({::p2sr_o<-p2sr_f(Entities.FindByClassname(null,"prop_portal"),947)})" ) !=
			           std::string::npos &&
			       line.find( R"("NewLocation","200.000 0.000 64.000 -90.000 0.000 0.000",0,null,null)" ) !=
			           std::string::npos &&
			       line.find( "FindByClassnameNearest" ) == std::string::npos && line.size( ) < 512;
		}

		// our shot's portal far from the run's in its turn is misplaced.
		bool portal_misplaced( ) {
			const partner_outcome_t second = second_shot( );

			return misplaced( second, 1, { 260.0f, 0.0f, 64.0f }, 640 - outcome_early ) &&
			       misplaced( second, 1, { 260.0f, 0.0f, 64.0f }, 640 + outcome_late ) &&
			       !misplaced( second, 1, { 200.0f, 40.0f, 64.0f }, 640 ) &&
			       !misplaced( second, 0, { 260.0f, 0.0f, 64.0f }, 640 ) &&
			       !misplaced( second, 1, { 260.0f, 0.0f, 64.0f }, 640 + outcome_late + 1 ) &&
			       !misplaced( first_shot( ), 1, { 260.0f, 0.0f, 64.0f }, 620 );
		}

		// the ticks from to to, the partner found on the walking run.
		void follow_walking( Replay& replay, std::int32_t from, std::int32_t to ) {
			for( std::int32_t tick = from; tick <= to; ++tick ) {
				player_state_t partner{ };
				partner.m_known    = true;
				partner.m_position = { static_cast< float >( replay.player_tick( tick ) - 600 ), 0.0f, 0.0f };
				replay.follow( tick, partner );
			}
		}

		// the first lands by its own shot, the second lands 60 units off and is
		// placed for it at once.
		bool portal_off_placed( ) {
			constexpr std::int32_t start = 1000;
			replay_demo_t          demo  = walking_run( );
			demo.m_outcomes              = { first_shot( ), second_shot( ) };
			outcome_world_t world;
			Replay          replay;
			replay.set_sources( outcome_sources( world ), "test" );
			replay.use( demo, 1 );
			replay.start( start );

			follow_walking( replay, start, start + 20 );
			replay.portal( { 1, 0, { 101.0f, 0.0f, 0.0f }, start + 20 } );
			follow_walking( replay, start + 21, start + 41 );
			replay.portal( { 1, 1, { 260.0f, 0.0f, 64.0f }, start + 41 } );

			// the other player's portal is never taken for its own.
			replay.portal( { 0, 1, { 300.0f, 0.0f, 64.0f }, start + 42 } );
			follow_walking( replay, start + 42, start + 60 );

			const partner_outcome_t& one   = replay.demo( ).m_outcomes[ 0 ];
			const partner_outcome_t& two   = replay.demo( ).m_outcomes[ 1 ];
			std::size_t              moves = 0;
			std::string              moved;

			for( const std::string& made : world.m_lines ) {
				if( made.find( "NewLocation" ) == std::string::npos )
					continue;

				++moves;
				moved = made;
			}

			const bool played = one.m_landed == start + 20 && two.m_landed < 0 && two.m_misplaced &&
			                    two.m_delivered == start + 42 && moves == 1 &&
			                    moved.find( "Vector(260.00,0.00,64.00)" ) != std::string::npos &&
			                    replay.outcomes_landed( ) == 1 && replay.outcomes_delivered( ) == 1 &&
			                    replay.outcomes_missed( ) == 0;
			if( !played )
				std::printf( "    portal fallback: landed %d delivered %d, %zu moves\n", one.m_landed, two.m_delivered,
				             moves );

			return played;
		}

		// Rat Maze's blue: its shot at 543 lands right beside orange's portal in the run, 64 wide each. ours goes to at,
		// with orange's portal of the run at theirs from open to close. is it put at the run's place?
		bool portal_moved_over( const vector_t& theirs, std::int32_t open, std::int32_t close, const vector_t& at ) {
			constexpr std::int32_t start = 1000;
			constexpr vector_t     wall{ 0.0f, 180.0f, 0.0f };
			replay_demo_t          demo = walking_run( );
			demo.m_outcomes             = { orange_portal( 1, 620, { 32.0f, -191.0f, -584.0f }, wall ) };

			gate_t gate     = named( "their portal 1", gate_kind_t::portal );
			gate.m_position = theirs;
			gate.m_angles   = wall;
			gate.m_owner    = 3 - portal_owner( demo.m_robot );
			gate.m_portal   = 1;
			gate.m_open     = open;
			gate.m_close    = close;
			demo.m_gates.push_back( gate );

			outcome_world_t world;
			Replay          replay;
			replay.set_sources( outcome_sources( world ), "test" );
			replay.use( demo, 1 );
			replay.start( start );
			follow_walking( replay, start, start + 20 );
			replay.portal( { 1, 0, at, start + 20 } );
			follow_walking( replay, start + 21, start + 30 );

			const partner_outcome_t& shot = replay.demo( ).m_outcomes[ 0 ];

			return shot.m_landed < 0 && shot.m_delivered == start + 21;
		}

		// a late player's portal isn't up yet, so ours lands where theirs is to come: it goes to the run's place, which
		// leaves them room.
		bool portal_leaves_room( ) {
			constexpr vector_t theirs{ 32.0f, -256.0f, -584.0f };
			constexpr vector_t over{ 32.0f, -195.5f, -584.0f };
			constexpr vector_t clear{ 32.0f, -190.0f, -584.0f };

			const bool moved = portal_moved_over( theirs, 610, -1, over );

			// clear of theirs it stays. so it does when theirs came later in the run, was gone by then, or stood as near
			// the run's own place.
			const bool stays = !portal_moved_over( theirs, 610, -1, clear ) &&
			                   !portal_moved_over( theirs, 625, -1, over ) &&
			                   !portal_moved_over( theirs, 605, 615, over ) &&
			                   !portal_moved_over( { 32.0f, -240.0f, -584.0f }, 610, -1, over );
			if( !( moved && stays ) )
				std::printf( "    portal fallback: leaves room %d stays %d\n", moved, stays );

			return moved && stays;
		}

		// none of that pair in our game: missed, nothing run.
		bool portal_without_pair( ) {
			constexpr std::int32_t start = 1000;
			replay_demo_t          lone  = walking_run( );
			lone.m_outcomes              = { second_shot( ) };
			outcome_world_t empty;
			Replay          alone;
			alone.set_sources( outcome_sources( empty ), "test" );
			alone.use( lone, 1 );
			alone.start( start );
			follow_walking( alone, start, start + 60 );

			return alone.outcomes_missed( ) == 1 && alone.outcomes_delivered( ) == 0 && empty.m_lines.empty( );
		}

		// never placed in our game: its prop_portal is moved, by its gun's linkage
		// group. the run's death then takes down the one of ours still up, once,
		// and the other robot's stays.
		bool portal_linked_played( ) {
			constexpr std::int32_t start = 1000;
			linked_world_t         world;

			replay_sources_t sources = outcome_sources( world.m_outcomes );
			sources.m_entity         = linked_entity;
			sources.m_context        = &world;
			sources.m_run            = keep_linked_line;

			replay_demo_t second_only = walking_run( );
			second_only.m_outcomes    = { second_shot( ) };
			Replay pair;
			pair.set_sources( sources, "test" );
			pair.use( second_only, 1 );
			pair.start( start );
			follow_walking( pair, start, start + 60 );

			const std::vector< std::string >& lines = world.m_outcomes.m_lines;

			const bool found_linked = pair.outcomes_delivered( ) == 1 && pair.outcomes_missed( ) == 0 &&
			                          lines.size( ) == 1 &&
			                          lines[ 0 ].find( "prop_portal\"),947)" ) != std::string::npos;

			// the death at the run's 610.
			replay_demo_t dying = walking_run( );
			dying.m_outcomes    = { second_shot( ) };
			dying.m_deaths      = { 610 };
			world.m_outcomes.m_lines.clear( );
			world.m_placed = true;
			pair.use( dying, 1 );
			pair.start( start );
			follow_walking( pair, start, start + 9 );
			const bool kept = lines.empty( );
			follow_walking( pair, start + 10, start + 20 );
			const bool closed = kept && lines.size( ) == 1 && lines[ 0 ] == close_portal_command( 124 ) &&
			                    lines[ 0 ].find( "\"Fizzle\"" ) != std::string::npos;
			if( !( found_linked && closed ) )
				std::printf( "    portal fallback: linked played %d closed %d\n", found_linked, closed );

			return found_linked && closed;
		}

		// a portal of the run's that the player's own shot didn't land near is
		// placed for it: its own of that pair, moved with NewLocation, and counted
		// as done. without a portal of that pair it is missed.
		bool test_portal_fallback( ) {
			const bool  decided = portal_decided( );
			std::string line;
			const bool  commanded = portal_commanded( line );

			// found by its portal gun, but not without the gun.
			std::string    linked_line;
			const bool     linked = portal_linked( linked_line );
			linked_world_t gunless;
			gunless.m_gun          = false;
			const bool linked_none = linked_portal( linked_entity, &gunless, 1, 2 ) == -1;

			// judged, then played.
			const bool off          = portal_misplaced( );
			const bool played       = portal_off_placed( );
			const bool missed       = portal_without_pair( );
			const bool found_linked = portal_linked_played( );

			const bool room = portal_leaves_room( );

			const bool placed = off && played && missed && found_linked && room;
			const bool good   = decided && commanded && linked && linked_none && placed;
			if( !good )
				std::printf( "    portal fallback: decided %d commanded %d (%s) linked %d (%s) none %d off %d played "
				             "%d missed %d linked played %d\n",
				             decided, commanded, line.c_str( ), linked, linked_line.c_str( ), linked_none, off, played,
				             missed, found_linked );

			return good;
		}

		// is this the run's way with its ball: carried from about 1505, its last
		// packet in hand 1528, gone 1531, the door open 1535?
		bool ball_run_is( bool read, const gate_t* door, const replay_demo_t& demo,
		                  std::vector< partner_held_t >::const_iterator ball ) {
			const bool run = read && door && door->m_open == 1535 && ball != demo.m_held.end( ) && ball->m_to == 1531 &&
			                 !ball->m_path.empty( ) && ball->m_path.back( ).m_tick == 1528 &&
			                 door->m_open - ball->m_to <= 4;
			if( !run )
				std::printf( "    bridge testing ball: run %d (%d, %d)\n", run, door ? door->m_open : -1,
				             ball != demo.m_held.end( ) ? ball->m_to : -1 );

			return run;
		}

		// the game: our ball, entity 32, and our partner.
		struct ball_world_t {
			vector_t     m_ball{ };
			vector_t     m_partner{ };
			std::int32_t m_teleports{ };  // moved by a pull-back
			std::int32_t m_moves{ };      // the ball moved
		};

		bool ball_teleport( void* context, std::int32_t, const vector_t* position, const vector_t*, const vector_t* ) {
			auto& game = *static_cast< ball_world_t* >( context );

			if( position ) {
				game.m_partner = *position;
				++game.m_teleports;
			}

			return true;
		}

		bool ball_entity( void* context, std::int32_t index, server_entity_t& entity ) {
			if( index != 32 )
				return false;

			entity            = { };
			entity.m_class    = "prop_weighted_cube";
			entity.m_position = static_cast< ball_world_t* >( context )->m_ball;

			return true;
		}

		bool ball_move( void* context, std::int32_t index, const vector_t* position, const vector_t*,
		                const vector_t* ) {
			auto& game = *static_cast< ball_world_t* >( context );

			if( index != 32 || !position )
				return false;

			game.m_ball = *position;
			++game.m_moves;

			return true;
		}

		float distance_between( const vector_t& one, const vector_t& other ) {
			return std::hypot( one.m_x - other.m_x, one.m_y - other.m_y, one.m_z - other.m_z );
		}

		// the ball at the last place the run's was by then: rolling to the partner,
		// then in its hands.
		void ball_as_run( ball_world_t& world, const partner_held_t& held, std::int32_t tick ) {
			for( const std::vector< demos::demo_moment_t >* points : { &held.m_coming, &held.m_path } ) {
				for( const demos::demo_moment_t& point : *points ) {
					if( point.m_tick <= tick )
						world.m_ball = point.m_position;
				}
			}
		}

		// Bridge Testing (P2SR_TEST_DEMOS): the first door opens once the ball is at
		// the laser's socket. when our portal misses, the partner is pulled back
		// across the wall and the ball it held is put back in its hands.
		bool test_bridge_testing_ball( ) {
			const std::string folder = os::environment_variable( "P2SR_TEST_DEMOS" );
			std::string       probe;

			if( folder.empty( ) || !read_board_demo( folder, "129453", probe ) ) {
				std::printf( "    bridge testing ball: skipped (P2SR_TEST_DEMOS has no board demos)\n" );
				return true;
			}

			// RealCreative (orange, 129453) and Bexc (blue, host, 129454).
			replay_demo_t demo;
			const bool    read = replay_of( folder, "129453", "129454", 1, demo );
			const gate_t* door = find_gate( demo.m_gates, "camera_door_7-security_3_door_right" );
			const auto    ball =
			    std::find_if( demo.m_held.cbegin( ), demo.m_held.cend( ),
			                  []( const partner_held_t& one ) { return one.m_from >= 1500 && one.m_from <= 1510; } );

			if( !ball_run_is( read, door, demo, ball ) )
				return false;

			// our partner plays it, in a game of just the ball.
			ball_world_t     world;
			const vector_t   socket{ -1936.0f, -1481.0f, -224.0f };
			replay_sources_t sources = idle_sources( &world );
			sources.m_teleport       = ball_teleport;
			sources.m_entity         = ball_entity;
			sources.m_move           = ball_move;

			const partner_held_t held = *ball;
			demo.m_falls.clear( );  // only what the hold moves is counted
			Replay replay;
			replay.set_sources( sources, "test" );
			replay.use( demo, 1 );
			const std::vector< demos::demo_moment_t >& moments   = replay.demo( ).m_moments;
			const std::int32_t                         run_start = replay.demo( ).m_run_start;
			const std::int32_t                         start     = 1000;
			replay.start( start );

			// it follows its run up to its portal, the ball where the run's was; at
			// the run's jump it stays at the wall until pulled back, then walks on.
			float        before{ -1.0f };
			bool         door_open{ };
			std::int32_t went_on{ -1 };

			for( std::int32_t tick = start + 1500 - run_start; tick <= start + 1700 - run_start; ++tick ) {
				path_t at{ };
				path_at( moments, replay.player_tick( tick ), at );

				if( world.m_teleports > 0 )
					world.m_partner = at.m_position;

				else if( replay.player_tick( tick ) <= 1528 ) {
					world.m_partner = at.m_position;
					ball_as_run( world, held, replay.player_tick( tick ) );
					before = distance_between( world.m_ball, socket );
				}

				player_state_t partner{ };
				partner.m_known    = true;
				partner.m_position = world.m_partner;
				replay.follow( tick, partner );

				// the run's ball was in the socket by 1531: ours must be put there too.
				if( distance_between( world.m_ball, socket ) < 48.0f && replay.player_tick( tick ) <= 1531 )
					door_open = true;

				if( went_on < 0 && replay.player_tick( tick ) > 1565 )
					went_on = tick;
			}

			// left to the game's hold while it held it, and put back once,
			// at once after the teleport left it behind.
			const bool carried = before > 500.0f && world.m_teleports == 1 && world.m_moves == 1 && door_open &&
			                     went_on > 0 && went_on - ( start + 1565 - run_start ) < 120;
			if( !carried )
				std::printf( "    bridge testing ball: %.0f before, %d teleports, %d moves, the ball %.0f from the "
				             "socket, door %d, went on %d\n",
				             static_cast< double >( before ), world.m_teleports, world.m_moves,
				             static_cast< double >( distance_between( world.m_ball, socket ) ), door_open, went_on );

			return carried;
		}

		// how many of its press at 640 and release at 650 the outcomes have, the
		// ball let go of at let_go.
		std::ptrdiff_t held_presses( std::int32_t let_go ) {
			// the run: the button down from 640 to 650.
			replay_demo_t         demo = walking_run( );
			demos::press_change_t change{ };
			change.m_tick     = 640;
			change.m_entity   = 219;
			change.m_kind     = demos::press_kind_t::touch;
			change.m_down     = true;
			change.m_position = { 160.0f, 0.0f, 0.0f };
			demo.m_presses.push_back( change );
			change.m_tick = 650;
			change.m_down = false;
			demo.m_presses.push_back( change );

			// and the ball in the player's hands, moving a unit a tick.
			partner_held_t held{ };
			held.m_entity = 50;
			held.m_from   = 620;
			held.m_to     = let_go;
			held.m_path.push_back( { 620, { 90.0f, 0.0f, 40.0f }, { }, { }, 0, 0, 620 } );
			held.m_path.push_back(
			    { let_go, { 90.0f + static_cast< float >( let_go - 620 ), 0.0f, 40.0f }, { }, { }, 0, 0, let_go } );
			demo.m_held.push_back( held );

			std::vector< partner_outcome_t > outcomes;
			outcomes_from( demo, nullptr, outcomes );
			std::ptrdiff_t count{ };

			for( const partner_outcome_t& outcome : outcomes ) {
				const bool down = outcome.m_kind == outcome_kind_t::press && outcome.m_tick == 640;
				const bool up   = outcome.m_kind == outcome_kind_t::release && outcome.m_tick == 650;
				count += down || up ? 1 : 0;
			}

			return count;
		}

		// a floor button too far from the player goes down under the ball in its
		// hands (Separation's), and comes up again; out of its hands it isn't its press.
		bool test_held_object_presses( ) {
			return held_presses( 660 ) == 2 && held_presses( 630 ) == 0;
		}

		// a game with the run's cube 32, in the player's hands or not.
		struct pickup_world_t {
			outcome_world_t m_outcomes;
			vector_t        m_cube;
			bool            m_held;
			std::int32_t    m_moves{ };
		};

		bool pickup_entity( void* context, std::int32_t index, server_entity_t& entity ) {
			if( index != 32 )
				return false;

			entity            = { };
			entity.m_class    = "prop_weighted_cube";
			entity.m_position = static_cast< pickup_world_t* >( context )->m_cube;

			return true;
		}

		bool pickup_field( void* context, std::int32_t index, const char* name, std::int64_t& value ) {
			value = static_cast< pickup_world_t* >( context )->m_held ? 32 : -1;
			return index == 2 && std::strcmp( name, "m_hAttachedObject" ) == 0;
		}

		bool pickup_move( void* context, std::int32_t index, const vector_t* position, const vector_t*,
		                  const vector_t* ) {
			auto& game = *static_cast< pickup_world_t* >( context );

			if( index != 32 || !position )
				return false;

			game.m_cube = *position;
			++game.m_moves;

			return true;
		}

		bool pickup_line( void* context, const char* line ) {
			static_cast< pickup_world_t* >( context )->m_outcomes.m_lines.emplace_back( line );
			return true;
		}

		// the run's pickup at 630 played, our cube this far above where the run
		// took it, or held already.
		bool pickup_comes( float above, bool held ) {
			partner_outcome_t pickup{ };
			pickup.m_tick      = 630;
			pickup.m_kind      = outcome_kind_t::pickup;
			pickup.m_entity    = 32;
			pickup.m_position  = { 30.0f, 0.0f, 64.0f };
			pickup.m_landed    = -1;
			pickup.m_delivered = -1;

			pickup_world_t   world{ { }, { 30.0f, 0.0f, 64.0f + above }, held };
			replay_sources_t sources = outcome_sources( world.m_outcomes );
			sources.m_entity         = pickup_entity;
			sources.m_field          = pickup_field;
			sources.m_move           = pickup_move;
			sources.m_run            = pickup_line;
			sources.m_context        = &world;

			replay_demo_t demo = walking_run( );
			demo.m_outcomes    = { pickup };
			Replay replay;
			replay.set_sources( sources, "test" );
			replay.use( demo, 1 );
			constexpr std::int32_t start = 1000;
			replay.start( start );
			follow_walking( replay, start, start + 50 );

			// the pickup is done where the cube is taken: at its place, or put back.
			const char* at   = above > match_reach ? "Vector(30.00,0.00,64.00)" : "Vector(30.00,0.00,84.00)";
			bool        used = false;

			for( const std::string& line : world.m_outcomes.m_lines )
				used = used || ( has( line, R"("Use","",0,)" ) && has( line, at ) );

			const partner_outcome_t& done = replay.demo( ).m_outcomes[ 0 ];

			const bool good = ( world.m_moves >= 1 ) == ( above > match_reach ) && ( done.m_delivered >= 0 ) == !held &&
			                  ( done.m_landed >= 0 ) == held && !done.m_missed && used == !held;
			if( !good )
				std::printf( "    pickup comes later: %d moves, delivered %d, missed %d, used %d, %zu lines\n",
				             world.m_moves, done.m_delivered, done.m_missed, used, world.m_outcomes.m_lines.size( ) );

			return good;
		}

		// the run's cube comes some ticks later in our game than in the run: it is
		// put where the run took it and picked up for the partner. one near it but
		// not in its hands is too, and one in its hands is its own already.
		bool test_pickup_comes_later( ) {
			return pickup_comes( 226.0f, false ) && pickup_comes( 20.0f, false ) && pickup_comes( 20.0f, true );
		}

		// how often a floor button of the run's tick 620 is pressed when a savestate made on our tick saved loads.
		std::int32_t presses_after_load( std::int32_t saved ) {
			partner_outcome_t press{ };
			press.m_tick   = 620;
			press.m_kind   = outcome_kind_t::press;
			press.m_entity = 9;
			copy_text( press.m_name, sizeof( press.m_name ), "button" );

			replay_demo_t demo = walking_run( );
			demo.m_outcomes    = { press };

			outcome_world_t world;
			Replay          replay;
			replay.set_sources( outcome_sources( world ), "test" );
			replay.use( demo, 1 );

			// saved on the way, played on, and loaded.
			replay.start( 1000 );
			follow_walking( replay, 1000, saved );

			clock_save_t save{ };
			replay.save_clock( save );
			follow_walking( replay, saved + 1, 1040 );

			replay.load_clock( save );
			follow_walking( replay, saved + 1, 1040 );

			std::int32_t presses = 0;

			for( const std::string& line : world.m_lines )
				presses += has( line, "PressIn" ) ? 1 : 0;

			return presses;
		}

		// a savestate from after the press has the button down, one from before it needs it pressed again.
		bool test_press_and_savestate( ) {
			const std::int32_t after  = presses_after_load( 1023 );
			const std::int32_t before = presses_after_load( 1010 );

			if( after != 1 || before != 2 )
				std::printf( "    press and savestate: %d after it, %d before it\n", after, before );

			return after == 1 && before == 2;
		}

		constexpr test_t tests[]{
		    { "partner gates through a portal", test_through_portal },
		    { "partner gates outcome commands", test_outcome_commands },
		    { "partner gates world record outcomes", test_world_record_outcomes },
		    { "partner gates use through portals", test_use_through_portals },
		    { "partner gates fling crushers outcomes", test_fling_crushers_outcomes },
		    { "partner gates portal fallback", test_portal_fallback },
		    { "partner gates bridge testing ball", test_bridge_testing_ball },
		    { "partner gates pickup comes later", test_pickup_comes_later },
		    { "partner gates press and savestate", test_press_and_savestate },
		    { "partner gates held object presses", test_held_object_presses },
		    { "partner gates uses ours", test_uses_ours },
		};
	}

	// partner outcome tests go here, in this file only.
	test_table_t partner_outcomes_tests( ) noexcept {
		return make_table( tests );
	}
}
