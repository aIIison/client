#include "config.h"
#include "config_file.h"
#include "events.h"
#include "practice/practice.h"
#include "practice/practice_logic.h"
#include "recorded_partner/recorded_partner.h"
#include "recorded_partner/test_drive.h"
#include "recorded_partner/view_check.h"
#include "settings/settings_layout.h"
#include "settings/settings_model.h"
#include "tests.h"
#include "text.h"

#include <cmath>
#include <vector>

namespace p2sr::tests {
	namespace {
		using namespace practice;
		using namespace recorded_partner;

		// the path at a tick, given back in path, is at x on the ground, through no portal.
		bool path_is_at( const std::vector< demos::demo_moment_t >& moments, std::int32_t tick, float x,
		                 recorded_partner::path_t& path ) {
			return recorded_partner::path_at( moments, tick, path ) && std::fabs( path.m_position.m_x - x ) < 0.001f &&
			       !path.m_portal;
		}

		// where a runner going from one height to another is at tick 11, through these gates.
		float placed_through( float from, float to, const std::vector< demos::gate_t >& gates ) {
			demos::robot_track_t track;
			track.m_moments = { { 7, { 0.0f, 0.0f, from }, { }, false },
			                    { 10, { 0.0f, 0.0f, from }, { }, false },
			                    { 13, { 0.0f, 0.0f, to }, { }, false },
			                    { 16, { 0.0f, 0.0f, to + 1.0f }, { }, false } };
			track.m_trips   = { 14 };
			mark_trips( track, gates );
			vector_t place{ };

			// how far along they are is known at the packets, a tick before their moments.
			if( known_at( track.m_moments, 11 ) != 9 || known_at( track.m_moments, 12 ) != 12 ||
			    track.m_moments[ 1 ].m_trip || track.m_moments[ 3 ].m_trip ||
			    !runner_place( track.m_moments, 11, place ) )
				return -1.0f;

			return place.m_z;
		}

		bool placed_at( float place, float wanted ) {
			return std::fabs( place - wanted ) < 0.01f;
		}

		// z of a jump at a tick: 300 t - 300 t², t in seconds.
		float jump_height( std::int32_t tick ) {
			const float t = static_cast< float >( tick ) / 60.0f;

			return 300.0f * t - 300.0f * t * t;
		}

		demos::demo_usercmd_t made_command( std::int32_t demo_tick, std::uint8_t slot, std::int32_t tick_count,
		                                    float yaw ) {
			demos::demo_usercmd_t made{ };
			made.m_tick                 = demo_tick;
			made.m_slot                 = slot;
			made.m_command.m_tick       = tick_count;
			made.m_command.m_angles.m_y = yaw;

			return made;
		}

		// the run's start from its last packet's server tick.
		bool counts_run_ticks( const std::vector< demos::server_tick_t >& server_ticks ) {
			if( !( run_start_tick( server_ticks, 60, true ) == 124 && run_start_tick( server_ticks, 0, true ) == 110 &&
			       run_start_tick( server_ticks, 500, true ) == 110 &&
			       run_start_tick( server_ticks, 10, true ) == 110 &&
			       run_start_tick( server_ticks, 10, false ) == 174 && run_start_tick( { }, 60, true ) == -1 ) )
				return false;

			if( !( run_tick_for( 1005, 1000, 40 ) == 45 && run_tick_for( 990, 1000, 40 ) == 30 ) )
				return false;

			return true;
		}

		// a guest's demo without the timer takes the start of the host's demo of the same run (Laser
		// Crusher's WR), never one of another run, never over its own timer that it had later.
		bool shares_host_timer( ) {
			// // the guest's demo, and ones with a timer of their own.
			replay_demo_t coop_guest{ };
			coop_guest.m_run_start   = 412;
			coop_guest.m_last_server = 969;
			replay_demo_t timed      = coop_guest;
			timed.m_timer_start      = 400;
			timed.m_run_start        = 400;
			timed.m_timer_seen       = 960;
			replay_demo_t restarted  = coop_guest;
			restarted.m_timer_start = restarted.m_run_start = 339;
			restarted.m_timer_seen                          = 345;
			replay_demo_t stranger                          = coop_guest;

			// // only the same run's start is taken.
			if( !( take_timer( 384, 960, 965, coop_guest ) && coop_guest.m_run_start == 384 &&
			       coop_guest.m_timer_start == 384 && coop_guest.m_shared_timer &&
			       !take_timer( 384, 959, 965, timed ) && timed.m_run_start == 400 &&
			       !take_timer( 384, 960, 1100, stranger ) && !take_timer( -1, -1, 965, stranger ) &&
			       take_timer( 349, 960, 965, restarted ) && restarted.m_run_start == 349 &&
			       restarted.m_timer_seen == 960 && stranger.m_run_start == 412 && !stranger.m_shared_timer ) )
				return false;

			return true;
		}

		// the path in between moments, before and after them.
		bool follows_path( const std::vector< demos::demo_moment_t >& moments ) {
			path_t path{ };

			if( !( path_is_at( moments, 51, 51.0f, path ) && std::fabs( path.m_velocity.m_x - 60.0f ) < 0.001f &&
			       path_is_at( moments, 50, 50.0f, path ) && path_is_at( moments, 3, 10.0f, path ) &&
			       path_is_at( moments, 900, 100.0f, path ) ) )
				return false;

			return true;
		}

		// across a portal each side goes on with its own velocity, the near one up to half the step.
		bool crosses_portals( ) {
			path_t path{ };

			std::vector< demos::demo_moment_t > portal;
			portal.push_back( { 10, { 0.0f, 0.0f, 0.0f }, { 120.0f, 0.0f, 0.0f }, { 0.0f, 90.0f, 0.0f }, 0, 0, 0 } );
			portal.push_back( { 13, { 900.0f, 0.0f, 0.0f }, { 120.0f, 0.0f, 0.0f }, { }, 0, 0, 0 } );
			if( !( path_at( portal, 10, path ) && path.m_portal && path.m_position.m_x == 0.0f &&
			       path_at( portal, 11, path ) && path.m_portal && std::fabs( path.m_position.m_x - 2.0f ) < 0.001f &&
			       path.m_velocity.m_x == 120.0f && path.m_angles.m_y == 90.0f && path_at( portal, 12, path ) &&
			       path.m_portal && std::fabs( path.m_position.m_x - 898.0f ) < 0.001f && path_at( portal, 13, path ) &&
			       !path.m_portal && path.m_position.m_x == 900.0f ) )
				return false;

			return true;
		}

		// a trip between near portals is no faster than a player can move; the robot's own trip count
		// marks it.
		bool marks_near_trips( ) {
			path_t path{ };

			std::vector< demos::demo_moment_t > near_trip;
			near_trip.push_back( { 10, { 0.0f, 0.0f, 0.0f }, { }, { }, 0, 0, 0 } );
			near_trip.push_back( { 13, { 0.0f, 0.0f, 255.0f }, { }, { }, 0, 0, 0 } );
			if( !( path_at( near_trip, 11, path ) && !path.m_portal ) )
				return false;

			std::vector< demos::demo_moment_t > walked = near_trip;
			walked[ 1 ].m_position.m_z                 = 15.0f;
			mark_trips( walked, { 14 }, { } );
			mark_trips( near_trip, { 14 }, { } );
			if( !( !walked[ 1 ].m_portal && near_trip[ 1 ].m_portal && path_at( near_trip, 11, path ) &&
			       path.m_portal && path.m_position.m_z == 0.0f ) )
				return false;

			// packets lost: the count comes with the packet after the one that shows the trip (Propulsion Crushers).
			std::vector< demos::demo_moment_t > lost;

			for( const std::int32_t tick : { 10, 33, 56, 57 } )
				lost.push_back( { tick, { tick < 33 ? 0.0f : 5000.0f, 0.0f, 0.0f }, { }, { }, 0, 0, 0 } );

			mark_trips( lost, { 53 }, { } );

			return lost[ 1 ].m_portal && !lost[ 2 ].m_portal && !lost[ 3 ].m_portal;
		}

		// slower than that (135 units in 3 ticks) it is a trip when it is shorter through a pair, and
		// who is in it is on the way into the one portal and on from the other.
		bool places_through_portals( ) {
			std::vector< demos::gate_t > pair( 2 );

			for( std::size_t index = 0; index < 2; ++index ) {
				pair[ index ].m_kind     = demos::gate_kind_t::portal;
				pair[ index ].m_owner    = 1;
				pair[ index ].m_portal   = static_cast< std::int32_t >( index ) + 1;
				pair[ index ].m_open     = 12;
				pair[ index ].m_close    = -1;
				pair[ index ].m_position = { 0.0f, 0.0f, middle_height + ( index == 0 ? -30.0f : 165.0f ) };
			}

			if( !( placed_at( placed_through( 0.0f, 135.0f, pair ), 155.0f ) &&
			       placed_at( placed_through( 0.0f, 135.0f, { } ), 90.0f ) &&
			       placed_at( placed_through( 60.0f, 75.0f, pair ), 70.0f ) ) )
				return false;

			return true;
		}

		// a guest's moments every 3 ticks of a jump: the curve through them with each one's velocity is
		// the jump itself.
		bool curves_jumps( ) {
			path_t path{ };

			std::vector< demos::demo_moment_t > jump;
			for( std::int32_t tick = 0; tick <= 12; tick += 3 )
				jump.push_back( { tick, { 0.0f, 0.0f, jump_height( tick ) }, { }, { }, 0, 0, 0 } );

			if( !( path_at( jump, 4, path ) && std::fabs( path.m_position.m_z - jump_height( 4 ) ) < 0.01f &&
			       path_at( jump, 5, path ) && std::fabs( path.m_position.m_z - jump_height( 5 ) ) < 0.01f &&
			       std::fabs( path.m_velocity.m_z - 250.0f ) < 0.1f ) )
				return false;

			return true;
		}

		// Gel Maze's orange walks into a wall at y 896: the curve doesn't go on into it.
		bool stops_at_walls( ) {
			path_t path{ };

			std::vector< demos::demo_moment_t > wall;

			for( const auto& [ tick, y ] : { std::pair{ 1080, 874.119f }, std::pair{ 1082, 879.861f },
			                                 std::pair{ 1086, 879.969f }, std::pair{ 1089, 878.644f } } )
				wall.push_back( { tick, { 608.0f, y, 446.0f }, { }, { }, 0, 0, 0 } );

			for( std::int32_t tick = 1080; tick <= 1089; ++tick ) {
				if( !( path_at( wall, tick, path ) && path.m_position.m_y <= 879.969f ) )
					return false;
			}

			return true;
		}

		// moments further apart than max_moment_gap: none made up between.
		bool holds_over_gaps( ) {
			path_t path{ };

			std::vector< demos::demo_moment_t > gap;
			gap.push_back( { 10, { 0.0f, 0.0f, 0.0f }, { }, { }, 0, 0, 0 } );
			gap.push_back( { 10 + max_moment_gap + 1, { 100.0f, 0.0f, 0.0f }, { }, { }, 0, 0, 0 } );
			if( !( path_at( gap, 20, path ) && path.m_position.m_x == 0.0f && !path.m_portal ) )
				return false;

			if( !( !path_at( { }, 5, path ) ) )
				return false;

			return true;
		}

		// leaving the ground the rise it makes is taken when faster, not over a portal or faster than
		// jump_reach a tick.
		bool takes_the_rise( ) {
			path_t       up{ { 0.0f, 0.0f, 2.0f }, { 0.0f, 0.0f, 10.0f }, { }, false };
			const path_t below{ { 0.0f, 0.0f, 0.0f }, { }, { }, false };
			give_rise( up, below );
			path_t portal_up{ { 0.0f, 0.0f, 2.0f }, { 0.0f, 0.0f, 10.0f }, { }, true },
			    far_up{ { 0.0f, 0.0f, 80.0f }, { 0.0f, 0.0f, 10.0f }, { }, false };
			path_t falling{ { 0.0f, 0.0f, -2.0f }, { 0.0f, 0.0f, -100.0f }, { }, false };
			give_rise( portal_up, below );
			give_rise( far_up, below );
			give_rise( falling, below );
			if( !( up.m_velocity.m_z == 120.0f && portal_up.m_velocity.m_z == 10.0f && far_up.m_velocity.m_z == 10.0f &&
			       falling.m_velocity.m_z == -100.0f ) )
				return false;

			return true;
		}

		// placed in the other player, it gives way the shortest way; a crouched player is shorter.
		bool gives_way( ) {
			player_state_t other{ };
			other.m_known          = true;
			const vector_t aside   = clear_of( { 10.0f, 0.0f, 0.0f }, false, other );
			const vector_t on_top  = clear_of( { 0.0f, 0.0f, 60.0f }, false, other );
			const vector_t under   = clear_of( { -2.0f, 3.0f, -60.0f }, false, other );
			const vector_t apart_x = clear_of( { 40.0f, 0.0f, 0.0f }, false, other );
			const vector_t low     = clear_of( { 0.0f, 0.0f, -40.0f }, true, other );
			player_state_t ducked  = other;
			ducked.m_ducked        = true;
			const vector_t over    = clear_of( { 0.0f, 0.0f, 40.0f }, false, ducked );
			const vector_t unknown = clear_of( { 10.0f, 0.0f, 0.0f }, false, player_state_t{ } );
			if( !( std::fabs( aside.m_x - 32.05f ) < 0.001f && aside.m_y == 0.0f &&
			       std::fabs( on_top.m_z - 72.05f ) < 0.001f && on_top.m_x == 0.0f &&
			       std::fabs( under.m_z + 72.05f ) < 0.001f && apart_x.m_x == 40.0f && over.m_z == 40.0f &&
			       low.m_z == -40.0f && unknown.m_x == 10.0f ) )
				return false;

			return true;
		}

		// with a body, only the rest of its width off them, sideways.
		bool steps_beside( ) {
			player_state_t other{ };
			other.m_known = true;

			const vector_t graze  = beside( { 29.5f, 3.0f, 0.0f }, false, other );
			const vector_t pushed = beside( { 5.0f, -20.0f, 0.0f }, false, other );
			const vector_t head   = beside( { 10.0f, 0.0f, 69.0f }, false, other );
			const vector_t off    = beside( { 33.0f, 0.0f, 0.0f }, false, other );
			if( !( std::fabs( graze.m_x - 32.05f ) < 0.001f && graze.m_y == 3.0f &&
			       std::fabs( pushed.m_y + 23.05f ) < 0.001f && pushed.m_x == 5.0f && head.m_x == 10.0f &&
			       head.m_z == 69.0f && off.m_x == 33.0f ) )
				return false;

			return true;
		}

		// a press of attack, attack2 or use, not a hold or another button.
		bool fires_on_presses( ) {
			demos::usercmd_t pressed{ }, held_down{ }, jumping{ };
			pressed.m_buttons   = sdk::IN_ATTACK;
			held_down.m_buttons = sdk::IN_ATTACK | sdk::IN_JUMP;
			jumping.m_buttons   = sdk::IN_JUMP | sdk::IN_DUCK;
			demos::usercmd_t use{ }, attack2{ };
			use.m_buttons     = sdk::IN_USE | sdk::IN_ATTACK;
			attack2.m_buttons = sdk::IN_ATTACK2;
			if( !( fires( pressed, nullptr ) && fires( pressed, &jumping ) && !fires( held_down, &pressed ) &&
			       fires( use, &held_down ) && fires( attack2, &held_down ) && !fires( jumping, nullptr ) &&
			       !fires( jumping, &jumping ) && !fires( { }, nullptr ) ) )
				return false;

			return true;
		}

		// a guest's tick_counts out of the demo's order, and commands that ran late on the run's server.
		bool keeps_guest_clock( ) {
			std::vector< demos::demo_usercmd_t > commands;
			commands.push_back( made_command( 5, 0, 300, 1.0f ) );
			commands.push_back( made_command( 6, 0, 302, 2.0f ) );
			commands.push_back( made_command( 6, 1, 301, 3.0f ) );
			commands.push_back( made_command( 7, 0, 301, 4.0f ) );
			commands.push_back( made_command( 8, 0, 0, 5.0f ) );
			commands.push_back( made_command( 9, 0, 302, 6.0f ) );
			std::vector< demos::demo_moment_t > guest;
			guest.push_back( { 4, { 4.0f, 0.0f, 0.0f }, { }, { }, 0, 0, 0 } );
			guest.push_back( { 7, { 7.0f, 0.0f, 0.0f }, { }, { }, 0, 0, 302 } );
			guest.push_back( { 8, { 8.0f, 0.0f, 0.0f }, { }, { }, 0, 0, 301 } );

			// a guest's commands ran 4 ticks late on the run's server; its moments stay on their ticks.
			auto late_commands = commands;
			auto late_moments  = guest;
			to_run_clock( late_commands, late_moments, 4 );
			if( !( late_commands.size( ) == 4 && late_commands[ 0 ].m_tick == 304 &&
			       late_commands[ 0 ].m_command.m_tick == 300 &&
			       demos::usercmd_at( late_commands, 306 )->m_command.m_angles.m_y == 6.0f &&
			       !demos::usercmd_at( late_commands, 303 ) && late_moments.size( ) == 2 &&
			       late_moments[ 0 ].m_tick == 301 ) )
				return false;

			to_run_clock( commands, guest );
			if( !( commands.size( ) == 4 && commands[ 0 ].m_tick == 300 && commands[ 1 ].m_tick == 301 &&
			       commands[ 1 ].m_command.m_angles.m_y == 4.0f && commands[ 2 ].m_command.m_angles.m_y == 2.0f &&
			       demos::usercmd_at( commands, 302 )->m_command.m_angles.m_y == 6.0f &&
			       !demos::usercmd_at( commands, 299 ) && guest.size( ) == 2 && guest[ 0 ].m_tick == 301 &&
			       guest[ 0 ].m_position.m_x == 8.0f && guest[ 1 ].m_tick == 302 ) )
				return false;

			return true;
		}

		// a recorded command as the player's.
		bool copies_command( ) {
			demos::usercmd_t recorded{ };
			recorded.m_angles  = { 1.0f, 2.0f, 3.0f };
			recorded.m_forward = 175.0f;
			recorded.m_buttons = sdk::IN_JUMP;
			recorded.m_weapon  = 9;
			player_command_t command{ };
			command_from( recorded, command );

			if( !( command.m_angles.m_y == 2.0f && command.m_forward == 175.0f && command.m_buttons == sdk::IN_JUMP &&
			       robot_slot( robot_t::blue ) == 0 && robot_slot( robot_t::orange ) == 1 ) )
				return false;

			return true;
		}

		// the recorded partner's timeline on the run's server clock, and its path between the moments.
		bool test_partner_logic( ) {
			std::vector< demos::demo_moment_t > moments;
			std::vector< demos::server_tick_t > server_ticks;

			for( std::int32_t tick = 10; tick <= 100; tick += 2 ) {
				moments.push_back( { tick, { static_cast< float >( tick ), 0.0f, 0.0f }, { }, { }, 0, 0, 0 } );
				server_ticks.push_back( { tick, 100 + tick } );
			}

			return counts_run_ticks( server_ticks ) && shares_host_timer( ) && follows_path( moments ) &&
			       crosses_portals( ) && marks_near_trips( ) && places_through_portals( ) && curves_jumps( ) &&
			       stops_at_walls( ) && holds_over_gaps( ) && takes_the_rise( ) && gives_way( ) && steps_beside( ) &&
			       fires_on_presses( ) && keeps_guest_clock( ) && copies_command( );
		}

		// what the partner dropped, as drops on the run's clock, and which of our entities is the run's.
		struct drop_world_t {
			std::vector< server_entity_t > m_entities;  // by index; a null class is none
		};

		demos::demo_moment_t dropped_at( std::int32_t tick, float x, float z ) {
			return demos::demo_moment_t{ tick, { x, 0.0f, z }, { }, { 0.0f, 90.0f, 0.0f }, 0, 0, tick };
		}

		bool drop_entity( void* context, std::int32_t index, server_entity_t& entity ) {
			const auto& found = *static_cast< drop_world_t* >( context );
			if( index < 0 || static_cast< std::size_t >( index ) >= found.m_entities.size( ) ||
			    !found.m_entities[ static_cast< std::size_t >( index ) ].m_class )
				return false;

			entity = found.m_entities[ static_cast< std::size_t >( index ) ];

			return true;
		}

		// on the path from the drop: between packets, falling (on the curve through them), and still
		// at the end.
		bool falls_and_rests( const std::vector< recorded_partner::partner_drop_t >& drops ) {
			path_t path{ };
			if( !( path_at( drops[ 0 ].m_path, 134, path ) && path.m_position.m_x == 60.0f &&
			       path.m_position.m_z < 27.0f && path.m_position.m_z > 18.0f && path.m_velocity.m_z < 0.0f &&
			       path.m_velocity.m_x == 0.0f && path.m_angles.m_y == 90.0f ) )
				return false;

			if( !( path_at( drops[ 0 ].m_path, 145, path ) && path.m_position.m_z == 18.0f &&
			       path.m_velocity.m_x == 0.0f && path.m_velocity.m_z == 0.0f ) )
				return false;

			if( !( first_drop( drops, 100 ) == 0 && first_drop( drops, 192 ) == 0 && first_drop( drops, 193 ) == 1 &&
			       first_drop( drops, 300 ) == 1 && first_drop( drops, 301 ) == 2 ) )
				return false;

			return true;
		}

		// our entities: the run's index holds a cube near its place; else the nearest cube within
		// reach, never a button or one too far.
		bool matches_entities( ) {
			drop_world_t world;
			world.m_entities.resize( 200 );
			world.m_entities[ 104 ] = { "prop_weighted_cube", { 70.0f, 0.0f, 30.0f }, { }, {} };
			world.m_entities[ 50 ]  = { "prop_weighted_cube", { 400.0f, 0.0f, 0.0f }, { }, {} };
			world.m_entities[ 51 ]  = { "prop_floor_button", { 0.0f, 0.0f, 0.0f }, { }, {} };
			world.m_entities[ 52 ]  = { "prop_physics_override", { 10.0f, 0.0f, 0.0f }, { }, {} };
			if( !( match_entity( 104, { 60.0f, 0.0f, 30.0f }, drop_entity, &world ) == 104 ) )
				return false;

			if( !( match_entity( 7, { 0.0f, 0.0f, 0.0f }, drop_entity, &world ) == 52 &&
			       match_entity( 7, { 390.0f, 0.0f, 0.0f }, drop_entity, &world ) == 50 ) )
				return false;

			if( !( match_entity( 104, { 0.0f, 0.0f, 700.0f }, drop_entity, &world ) == -1 &&
			       match_entity( 104, { }, nullptr, nullptr ) == -1 &&
			       match_entity( 104, { 0.0f, 0.0f, 400.0f }, drop_entity, &world ) == 104 ) )
				return false;

			// its own index farther.
			if( !( carriable( "prop_weighted_cube" ) && carriable( "prop_physics" ) &&
			       carriable( "npc_portal_turret_floor" ) && carriable( "prop_monster_box" ) &&
			       !carriable( "prop_floor_button" ) && !carriable( "player" ) && !carriable( nullptr ) ) )
				return false;

			return true;
		}

		bool test_partner_drops( ) {
			// held from 100 to 130, let go by 133, at rest at 145; picked up
			// again at 200 and let go at 230, then taken by the other player
			// at 240 (its rest); a third held to the demo's end.
			std::vector< demos::carried_t > carried( 3 );
			carried[ 0 ] = { 104,
			                 "CPropWeightedCube",
			                 100,
			                 130,
			                 133,
			                 145,
			                 -1,
			                 { dropped_at( 100, 0.0f, 0.0f ), dropped_at( 127, 50.0f, 30.0f ),
			                   dropped_at( 130, 60.0f, 30.0f ), dropped_at( 133, 60.0f, 27.0f ),
			                   dropped_at( 136, 60.0f, 18.0f ), dropped_at( 145, 60.0f, 18.0f ) } };
			carried[ 1 ] = {
			    104,
			    "CPropWeightedCube",
			    200,
			    230,
			    233,
			    240,
			    -1,
			    { dropped_at( 200, 60.0f, 18.0f ), dropped_at( 230, 90.0f, 30.0f ), dropped_at( 233, 90.0f, 28.0f ) } };
			carried[ 2 ] = { 67, "CPropWeightedCube", 300, 400, -1, 400, -1, { dropped_at( 300, 0.0f, 0.0f ), dropped_at( 400, 9.0f, 0.0f ) } };
			std::vector< partner_drop_t > drops;
			drops_from( carried, drops );

			// the first is checked before its next pickup's packet, less the margin.
			if( !( drops.size( ) == 2 && drops[ 0 ].m_entity == 104 && drops[ 0 ].m_from == 131 &&
			       drops[ 0 ].m_to == 145 && drops[ 0 ].m_check == 200 - pickup_margin &&
			       drops[ 0 ].m_path.size( ) == 4 && drops[ 0 ].m_path.front( ).m_tick == 130 &&
			       drops[ 1 ].m_from == 231 && drops[ 1 ].m_to == 240 && drops[ 1 ].m_check == 240 + rest_check_ticks &&
			       drops[ 0 ].m_ours == -2 && !drops[ 0 ].m_checked ) )
				return false;

			return falls_and_rests( drops ) && matches_entities( );
		}

		constexpr test_t tests[]{
		    { "practice recorded partner logic", test_partner_logic },
		    { "practice recorded partner drops", test_partner_drops },
		};
	}

	// partner logic tests go here, in this file only.
	test_table_t partner_logic_tests( ) noexcept {
		return make_table( tests );
	}
}
