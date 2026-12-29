#include "demo_files/demo_entities.h"
#include "demo_files/demo_gates.h"
#include "demo_files/demo_presses.h"
#include "partner_gates_support.h"
#include "recorded_partner/carried_objects.h"
#include "recorded_partner/falls.h"
#include "recorded_partner/press_ticks.h"
#include "recorded_partner/replay.h"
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
		using recorded_partner::apart;
		using recorded_partner::clock_save_t;
		using recorded_partner::fall_tick;
		using recorded_partner::falls_from;
		using recorded_partner::flight_start;
		using recorded_partner::going_into;
		using recorded_partner::outcome_kind_t;
		using recorded_partner::partner_fall_t;
		using recorded_partner::partner_held_t;
		using recorded_partner::partner_outcome_t;
		using recorded_partner::press_command;
		using recorded_partner::press_pair_t;
		using recorded_partner::press_pairs;
		using recorded_partner::serves;
		using recorded_partner::shot_wait_most;
		using recorded_partner::starts_later;
		using places_t = std::vector< demos::object_place_t >;

		demos::object_place_t placed_at( std::int32_t entity, std::int32_t tick, float x, float z ) {
			return { entity,
			         demos::object_event_t::moved,
			         { tick, { x, 0.0f, z }, { }, { 0.0f, 90.0f, 0.0f }, 0, 0, tick } };
		}

		demos::object_place_t object_event( std::int32_t entity, std::int32_t tick, demos::object_event_t what ) {
			return { entity, what, { tick, { }, { }, { }, 0, 0, tick } };
		}

		// the falling cube's height into ticks after it started to fall.
		float fall_height( std::int32_t into ) {
			return std::max( 500.0f - static_cast< float >( into * into ) / 6.0f, 350.0f );
		}

		// a cube seen where it lies, then falling from 650 on with its landing off
		// to the side, and still from 680 on: each demo has every other place.
		void dropped_cube( places_t& own, places_t& others ) {
			own = { placed_at( 20, 600, 0.0f, 500.0f ) };

			for( std::int32_t into = 0; into <= 30; ++into )
				( into % 2 == 0 ? own : others )
				    .push_back( placed_at( 20, 650 + into, static_cast< float >( into ), fall_height( into ) ) );

			own.push_back( placed_at( 20, 681, 30.0f, fall_height( 30 ) ) );

			// thrown by a player from 700 on; and fallen in one's hands, and too little.
			own.push_back( object_event( 20, 690, demos::object_event_t::held ) );
			own.push_back( object_event( 20, 700, demos::object_event_t::dropped ) );

			for( std::int32_t into = 1; into <= 30; ++into )
				own.push_back( placed_at( 20, 700 + into, 0.0f, fall_height( into ) ) );

			own.push_back( placed_at( 21, 731, 0.0f, 500.0f ) );
			own.push_back( placed_at( 21, 733, 0.0f, 450.0f ) );
		}

		// our game's cube 9 while the run's falls replay.
		struct fall_play_t {
			std::int32_t   m_first;  // the server tick ours starts to fall
			std::int32_t   m_taken;  // the tick it is picked up, -1 never
			player_state_t m_runner{ };
			bool           m_lay{ true };  // it is there before it falls
			std::int32_t   m_start{ 1000 };
		};

		// where ours was on each tick from the one it started to fall on.
		std::vector< vector_t > played_fall( const std::vector< partner_fall_t >& falls, const fall_play_t& play ) {
			replay_demo_t demo = walking_run( );
			demo.m_falls       = falls;

			if( play.m_start == starts_later )
				demo.m_run_start = 1080;

			for( partner_fall_t& fall : demo.m_falls ) {
				for( demos::demo_moment_t& place : fall.m_path )
					place.m_tick += play.m_start == starts_later ? 400 : 0;
			}

			hold_rig_t rig( demo, true );
			rig.m_runner = play.m_runner;
			const server_entity_t cube{ "prop_weighted_cube", { 9.0f, 0.0f, 500.0f }, { }, {} };

			if( play.m_lay )
				rig.m_entities[ 9 ] = cube;

			rig.m_replay.start( play.m_start );
			std::vector< vector_t > way;

			for( std::int32_t tick = 1001; tick <= play.m_first + 25; ++tick ) {
				if( tick == play.m_first && !play.m_lay )
					rig.m_entities[ 9 ] = cube;

				if( tick >= play.m_first && way.size( ) < ( play.m_lay ? 3U : 8U ) )
					rig.m_entities[ 9 ].m_position.m_z = fall_height( static_cast< std::int32_t >( way.size( ) ) );

				if( tick == play.m_taken )
					rig.set( 2, "m_hAttachedObject", 9 );

				rig.follow( tick, tick );

				if( tick >= play.m_first )
					way.push_back( rig.m_entities[ 9 ].m_position );
			}

			return way;
		}

		// from a tick on it is that many further along the run's way, never having jumped.
		bool runs_along( const std::vector< vector_t >& way, std::int32_t further, std::size_t eased = 17 ) {
			bool same{ true };

			for( std::size_t into = 3; into < way.size( ); ++into ) {
				const std::int32_t tick = std::min( static_cast< std::int32_t >( into ) + further, 30 );
				const vector_t     run{ static_cast< float >( tick ), 0.0f, fall_height( tick ) };
				same = same && way[ into ].m_x - way[ into - 1 ].m_x < 2.0f &&
				       way[ into - 1 ].m_z - way[ into ].m_z < 20.0f &&
				       ( into < eased || tick == 30 || apart( way[ into ], run ) < 0.1f );
			}

			return same;
		}

		// ours is on the run's way at its height, as fast, near it.
		bool falls_matched( const partner_fall_t& fall ) {
			const vector_t at{ 10.0f, 5.0f, fall_height( 12 ) };

			return fall_tick( fall, at, 4.0f ) == 662 && fall_tick( fall, at, 0.5f ) == -1 &&
			       fall_tick( fall, { 70.0f, 0.0f, at.m_z }, 4.0f ) == -1 &&
			       fall_tick( fall, { 0.0f, 0.0f, 510.0f }, 1.0f ) == -1 &&
			       fall_tick( fall, { 0.0f, 0.0f, 100.0f }, 1.0f ) == -1;
		}

		// ours lies 9 units off and falls straight down 20 ticks later than the
		// run's: it eases onto that one's way; 10 ticks later it is where the run's
		// was by then. one made in the air goes on from its height.
		bool falls_run_along( const std::vector< partner_fall_t >& falls ) {
			const bool same = runs_along( played_fall( falls, { 1070, -1 } ), 0 ) &&
			                  runs_along( played_fall( falls, { 1060, -1 } ), 10 ) &&
			                  runs_along( played_fall( falls, { 1070, -1, { }, false } ), 0, 22 ) &&
			                  runs_along( played_fall( falls, { 1050, -1, { }, true, starts_later } ),
			                              0 );  // over the run's start at 1080

			return same;
		}

		// in a hand it stays there, under the runner it stops, and before the run
		// starts it doesn't fall at the run's time.
		bool falls_left_alone( const std::vector< partner_fall_t >& falls ) {
			const std::vector< vector_t > way  = played_fall( falls, { 1070, -1 } );
			const std::vector< vector_t > held = played_fall( falls, { 1070, 1085 } );

			player_state_t under{ };
			under.m_known      = true;
			under.m_position   = { 15.0f, 0.0f, 340.0f };
			const vector_t met = played_fall( falls, { 1070, -1, under } ).back( );

			const fall_play_t before{ 1020, -1, { }, true, starts_later };
			const bool        early = played_fall( falls, before ).back( ).m_x == 9.0f;

			return early && apart( held.back( ), held[ 15 ] ) == 0.0f && apart( held[ 14 ], way[ 14 ] ) == 0.0f &&
			       met.m_z > 340.0f + player_height;
		}

		// two falls down one shaft: the run's, and one 2 places later and slower.
		replay_demo_t shaft_run( const partner_fall_t& fall ) {
			replay_demo_t  shaft    = walking_run( );
			partner_fall_t near_one = fall, far_one = fall;
			near_one.m_lay = far_one.m_lay = false;
			near_one.m_path.clear( );

			for( std::int32_t into = 0; into <= 20; ++into )
				near_one.m_path.push_back(
				    placed_at( 20, 659 + into, 8.0f, 489.0f - static_cast< float >( into * into ) / 6.0f ).m_place );

			far_one.m_path.erase( far_one.m_path.begin( ), far_one.m_path.begin( ) + 2 );

			for( demos::demo_moment_t& place : far_one.m_path )
				place.m_tick += 100;

			shaft.m_falls = { near_one, far_one };
			return shaft;
		}

		bool fall_is_ours( const hold_rig_t& rig, std::size_t which ) {
			return rig.m_replay.demo( ).m_falls[ which ].m_ours == 9;
		}

		// ours follows the nearer in time of two, though it was first seen further
		// down than the other and slower there; a savestate from before the fall
		// has ours where it lay.
		void play_shaft( const partner_fall_t& fall, bool& nearer, bool& loaded ) {
			hold_rig_t rig( shaft_run( fall ), true );
			rig.m_entities[ 9 ] = server_entity_t{ "prop_weighted_cube", { 0.0f, 0.0f, 500.0f }, { }, {} };
			clock_save_t before{ };
			rig.m_replay.start( 1000 );
			rig.follow( 1000, 1050 );
			rig.m_replay.save_clock( before );
			bool far_taken{ };

			for( std::int32_t into = 0; into <= 15; ++into ) {
				if( !fall_is_ours( rig, 0 ) && !far_taken )
					rig.m_entities[ 9 ].m_position.m_z = fall_height( into );

				rig.follow( 1050 + into, 1050 + into );
				far_taken = far_taken || fall_is_ours( rig, 1 );
			}

			nearer                         = fall_is_ours( rig, 0 ) && !far_taken;
			const vector_t rest            = { 0.0f, 0.0f, 500.0f };
			rig.m_entities[ 9 ].m_position = rest;
			rig.m_replay.load_clock( before );
			rig.follow( 1051, 1060 );

			loaded = !fall_is_ours( rig, 0 ) && !fall_is_ours( rig, 1 ) &&
			         apart( rig.m_entities[ 9 ].m_position, rest ) == 0.0f;
		}

		// ours is put elsewhere while it falls the run's way (Bridge Testing's ball, on the flight of a catch): the fall
		// leaves it there.
		bool fall_ends_elsewhere( const partner_fall_t& fall ) {
			hold_rig_t rig( shaft_run( fall ), true );
			rig.m_entities[ 9 ] = server_entity_t{ "prop_weighted_cube", { 0.0f, 0.0f, 500.0f }, { }, {} };
			rig.m_replay.start( 1000 );
			rig.follow( 1000, 1050 );
			std::int32_t into{ };

			while( ++into <= 15 && !fall_is_ours( rig, 0 ) ) {
				rig.m_entities[ 9 ].m_position.m_z = fall_height( into );
				rig.follow( 1050 + into, 1050 + into );
			}

			const bool     falls           = fall_is_ours( rig, 0 );
			const vector_t elsewhere       = { 400.0f, 0.0f, 400.0f };
			rig.m_entities[ 9 ].m_position = elsewhere;
			rig.follow( 1050 + into, 1052 + into );

			return falls && !fall_is_ours( rig, 0 ) && apart( rig.m_entities[ 9 ].m_position, elsewhere ) == 0.0f;
		}

		// what a dropper lets fall: which of the run's objects fell by themselves,
		// and ours on the same way from the tick it starts to fall.
		bool test_falls( ) {
			places_t own, others;
			dropped_cube( own, others );
			std::vector< partner_fall_t > falls;
			falls_from( own, others, falls );

			// one fall is found: the cube's own.
			const bool found = falls.size( ) == 1 && falls[ 0 ].m_entity == 20 && falls[ 0 ].m_lay &&
			                   falls[ 0 ].m_path.size( ) == 30 && falls[ 0 ].m_path.front( ).m_tick == 651 &&
			                   falls[ 0 ].m_path.back( ).m_tick == 680;
			if( !found ) {
				std::printf( "    falls: %zu, the first of %zu places\n", falls.size( ),
				             falls.empty( ) ? 0 : falls[ 0 ].m_path.size( ) );

				return false;
			}

			// one that went out of sight as it fell (into a portal) was as fast there.
			own.resize( 13 );
			others.resize( 11 );
			std::vector< partner_fall_t > lost;
			falls_from( own, others, lost );

			if( lost.size( ) != 1 || falls[ 0 ].m_path.back( ).m_velocity.m_z != 0.0f ||
			    lost[ 0 ].m_path.back( ).m_velocity.m_z > -300.0f ) {
				std::printf( "    falls: %zu lost, %.0f at its end\n", lost.size( ),
				             lost.empty( ) ? 0.0 : static_cast< double >( lost[ 0 ].m_path.back( ).m_velocity.m_z ) );

				return false;
			}

			// then ours replayed.
			const bool matched    = falls_matched( falls[ 0 ] );
			const bool same       = falls_run_along( falls );
			const bool left_alone = falls_left_alone( falls );
			bool       nearer{ }, loaded{ };
			play_shaft( falls[ 0 ], nearer, loaded );
			const bool ends = fall_ends_elsewhere( falls[ 0 ] );

			if( !( matched && same && left_alone && nearer && loaded && ends ) )
				std::printf( "    falls: matched %d same %d left alone %d nearer %d loaded %d ends %d\n", matched, same,
				             left_alone, nearer, loaded, ends );

			return matched && same && left_alone && nearer && loaded && ends;
		}

		// a player falling feet first at the floor.
		player_state_t falling_player( ) {
			player_state_t falling{ };
			falling.m_known    = true;
			falling.m_position = { 0.0f, 0.0f, 40.0f };
			falling.m_velocity = { 0.0f, 0.0f, -600.0f };

			return falling;
		}

		// who counts as going into a floor portal.
		bool going_into_judged( ) {
			const vector_t       floor{ 0.0f, 0.0f, 0.0f };
			const player_state_t falling = falling_player( );
			player_state_t       rising  = falling;
			rising.m_velocity            = { 0.0f, 0.0f, 600.0f };
			player_state_t far           = falling;
			far.m_position               = { 0.0f, 0.0f, 200.0f };

			// Doors' blue at 562, its feet in orange's floor portal 2.
			player_state_t doors{ };
			doors.m_known    = true;
			doors.m_position = { -9789.7f, -982.0f, -33.8f };
			doors.m_velocity = { -262.7f, -1.7f, -302.6f };
			const vector_t doors_portal{ -9788.8f, -992.0f, 0.0f };

			return going_into( falling, floor ) && !going_into( rising, floor ) && !going_into( far, floor ) &&
			       going_into( doors, doors_portal ) && !going_into( player_state_t{ }, floor );
		}

		// a run with orange's portal 2 shot at its 650 (a tick's press), the run's
		// portal landing at landing (-1 none heard) and its player going through it
		// at needed.
		replay_demo_t shot_run( std::int32_t landing, std::int32_t needed ) {
			replay_demo_t demo = walking_run( );
			demo.m_commands[ 50 ].m_command.m_buttons |= sdk::IN_ATTACK2;

			if( landing >= 0 ) {
				partner_outcome_t portal{ };
				portal.m_tick   = landing;
				portal.m_kind   = outcome_kind_t::portal;
				portal.m_entity = -1;
				portal.m_portal = 2;
				portal.m_needed = needed;
				demo.m_outcomes.push_back( portal );
			}

			return demo;
		}

		// the other player and the pair when the shot is made.
		struct shot_case_t {
			player_state_t m_other;
			std::int32_t   m_through;  // the tick they are through the other portal
			bool           m_placed{ true };
			std::int32_t   m_landing{ -1 };
			std::int32_t   m_needed{ -1 };
			bool           m_exact{ };
		};

		// the ticks the shot was fired on; marked is cleared unless the run's
		// portal knows the tick its shot was made on.
		std::vector< std::int32_t > shot_ticks( const shot_case_t& one, bool& marked ) {
			const vector_t floor{ 0.0f, 0.0f, 0.0f };
			hold_rig_t     rig( shot_run( one.m_landing, one.m_needed ) );
			rig.m_replay.set_exact( one.m_exact );
			rig.m_replay.start( 1000 );

			if( one.m_placed )
				rig.m_replay.portal( { 0, 0, { 500.0f, 0.0f, 0.0f }, 1001 } );

			rig.m_replay.portal( { 0, 1, floor, 1001 } );

			// through: out of the other portal, away from it.
			player_state_t gone = one.m_other;
			gone.m_position     = { 500.0f, 0.0f, 0.0f };
			gone.m_velocity     = { 0.0f, 0.0f, 600.0f };
			std::vector< std::int32_t > fired;

			for( std::int32_t tick = 1045; tick <= 1060; ++tick ) {
				rig.m_replay.set_watched( tick < one.m_through ? one.m_other : gone );
				const player_command_t made = rig.command( tick );

				// a batch's older command again.
				const player_command_t again = rig.command( tick );

				if( ( made.m_buttons & sdk::IN_ATTACK2 ) != 0 && ( again.m_buttons & sdk::IN_ATTACK2 ) != 0 &&
				    made.m_angles.m_y == 50.0f )
					fired.push_back( tick );
			}

			const std::int32_t shot = fired.empty( ) ? -1 : rig.m_replay.run_tick( fired[ 0 ] );
			marked                  = marked && ( one.m_landing < 0 ||
                                 ( !fired.empty( ) && rig.m_replay.demo( ).m_outcomes[ 0 ].m_shot == shot ) );

			return fired;
		}

		// a shot of its own waits while the other player is going into its pair,
		// until they are through or shot_wait_most ticks; then fired with the run's
		// view. with the other player clear, or a pair not both placed, it goes at once.
		bool test_shot_waits( ) {
			const bool           judged  = going_into_judged( );
			const player_state_t falling = falling_player( );
			player_state_t       far     = falling;
			far.m_position               = { 0.0f, 0.0f, 200.0f };

			// going into the portal that stays (portal 1): out of the new one,
			// which lands no earlier than the run's (Infinifling's 761), and
			// fires at once when the run's lands on the next tick (Lasers').
			player_state_t staying = falling;
			staying.m_position     = { 500.0f, 0.0f, 40.0f };
			bool       marked      = true;
			const auto through     = shot_ticks( { falling, 1052 }, marked );
			const auto capped      = shot_ticks( { falling, 1100 }, marked );
			const auto clear       = shot_ticks( { far, 1100 }, marked );
			const auto unplaced    = shot_ticks( { falling, 1100, false }, marked );
			const auto stays       = shot_ticks( { staying, 1100 }, marked );
			const auto lands       = shot_ticks( { staying, 1100, true, 653 }, marked );
			const auto next        = shot_ticks( { staying, 1100, true, 651 }, marked );

			// its own step through the portal ends the wait (Funnel Catch's 713).
			const auto needed  = shot_ticks( { falling, 1100, true, 651, 654 }, marked );
			const auto at_once = shot_ticks( { falling, 1100, true, 651, 653 }, marked );

			// Exact waits for nobody.
			const auto on_run = shot_ticks( { falling, 1100, true, 651, -1, true }, marked );
			const bool waited =
			    through == std::vector< std::int32_t >{ 1052 } &&
			    capped == std::vector< std::int32_t >{ 1050 + shot_wait_most } &&
			    clear == std::vector< std::int32_t >{ 1050 } && unplaced == std::vector< std::int32_t >{ 1050 } &&
			    stays == std::vector< std::int32_t >{ 1050 } && lands == std::vector< std::int32_t >{ 1052 } &&
			    next == std::vector< std::int32_t >{ 1050 } && needed == std::vector< std::int32_t >{ 1051 } &&
			    at_once == std::vector< std::int32_t >{ 1050 } && on_run == std::vector< std::int32_t >{ 1050 } &&
			    marked;

			if( !( judged && waited ) )
				std::printf( "    shot waits: judged %d, fired at %d %d %d %d %d %d %d\n", judged,
				             through.empty( ) ? -1 : through[ 0 ], capped.empty( ) ? -1 : capped[ 0 ],
				             clear.empty( ) ? -1 : clear[ 0 ], unplaced.empty( ) ? -1 : unplaced[ 0 ],
				             stays.empty( ) ? -1 : stays[ 0 ], lands.empty( ) ? -1 : lands[ 0 ],
				             next.empty( ) ? -1 : next[ 0 ] );

			return judged && waited;
		}

		// the ball it catches at 690 flies from 630, 10 units a tick (600 a second)
		// along -y, a packet every 3 ticks.
		partner_held_t flying_ball( ) {
			partner_held_t ball{ };
			ball.m_entity = 109;
			ball.m_from   = 690;
			ball.m_to     = 695;
			ball.m_moved  = 688;

			for( std::int32_t tick = 630; tick <= 688; tick += 3 ) {
				demos::demo_moment_t place{ };
				place.m_tick     = tick;
				place.m_position = { 95.0f, 600.0f - static_cast< float >( tick - 630 ) * 10.0f, 40.0f };
				ball.m_coming.push_back( place );
			}

			demos::demo_moment_t in_hand{ };
			in_hand.m_tick     = 690;
			in_hand.m_position = { 95.0f, 0.0f, 40.0f };
			ball.m_path.push_back( in_hand );
			copy_text( ball.m_name, sizeof( ball.m_name ), "ball_fake" );

			return ball;
		}

		// our game's ball, entity 50, and what moved it.
		struct flight_world_t {
			vector_t     m_ball{ };
			std::int32_t m_moves{ };
			std::int32_t m_moved_at{ -1 };
			vector_t     m_velocity{ };
			std::int32_t m_comes{ };  // the server tick it is made on
			bool         m_there{ };
		};

		bool flight_entity( void* context, std::int32_t index, server_entity_t& entity ) {
			const auto& game = *static_cast< const flight_world_t* >( context );

			if( index != 50 || !game.m_there )
				return false;

			entity            = { };
			entity.m_class    = "prop_weighted_cube";
			entity.m_name     = "Ball_Fake";
			entity.m_position = game.m_ball;

			return true;
		}

		bool flight_move( void* context, std::int32_t index, const vector_t* position, const vector_t*,
		                  const vector_t* moved ) {
			auto& game = *static_cast< flight_world_t* >( context );

			if( index != 50 || !position || !moved )
				return false;

			game.m_ball     = *position;
			game.m_velocity = *moved;
			++game.m_moves;

			return true;
		}

		// a floor everywhere and nothing in the way.
		bool flight_sweep( void*, const vector_t&, const vector_t&, const vector_t&, const vector_t& maxs,
		                   const std::int32_t* only, std::size_t, std::int32_t, sweep_t& out ) {
			out       = { };
			out.m_hit = !only && maxs.m_z <= 1.0f;

			return true;
		}

		// the run's catch played with ours starting at this place.
		void play_flight( const replay_demo_t& demo, const vector_t& ours, flight_world_t& world ) {
			world.m_ball             = ours;
			replay_sources_t sources = idle_sources( &world );
			sources.m_entity         = flight_entity;
			sources.m_move           = flight_move;
			sources.m_sweep          = flight_sweep;

			Replay replay;
			replay.set_sources( sources, "test" );
			replay_demo_t played = demo;
			replay.use( played, 0 );
			replay.start( 1000 );

			for( std::int32_t at = 1000; at <= 1000 + 120; ++at ) {
				player_state_t partner{ };
				partner.m_known    = true;
				partner.m_position = { static_cast< float >( replay.player_tick( at ) - 600 ), 0.0f, 0.0f };

				const std::int32_t moves = world.m_moves;
				world.m_there            = at >= world.m_comes;
				replay.follow( at, partner );

				if( world.m_moves != moves && world.m_moved_at < 0 )
					world.m_moved_at = replay.player_tick( at );
			}
		}

		// the WR runs (P2SR_TEST_DEMOS): Bridge Testing's ball_fake, caught by
		// orange at 1724, has a named flight to put ours on.
		bool world_record_ball_flies( ) {
			const std::string folder = os::environment_variable( "P2SR_TEST_DEMOS" );
			std::string       probe;

			if( folder.empty( ) || !read_board_demo( folder, "129453", probe ) ) {
				std::printf( "    ball flight: the WR run skipped (P2SR_TEST_DEMOS has no board demos)\n" );
				return true;
			}

			replay_demo_t run;
			const bool    read = replay_of( folder, "129453", "129454", 1, run );

			const auto caught = std::find_if( run.m_held.begin( ), run.m_held.end( ), []( const partner_held_t& one ) {
				return one.m_from >= 1715 && one.m_from <= 1730;
			} );

			demos::demo_moment_t start{ };
			vector_t             velocity{ };

			const bool flies = read && caught != run.m_held.end( ) && std::strcmp( caught->m_name, "ball_fake" ) == 0 &&
			                   flight_start( run, *caught, start, velocity ) && start.m_tick < caught->m_from;
			if( flies )
				std::printf( "    ball flight: ball_fake caught at %d flies from run tick %d at %.0f %.0f %.0f\n",
				             caught->m_from, start.m_tick, static_cast< double >( start.m_position.m_x ),
				             static_cast< double >( start.m_position.m_y ),
				             static_cast< double >( start.m_position.m_z ) );

			return flies;
		}

		// a dropper made the ball at 620: the partner stands until ours is made too, 30 ticks later, and as old.
		bool waits_for_dropper( replay_demo_t demo ) {
			partner_fall_t fall{ };
			fall.m_entity               = demo.m_held.front( ).m_entity;
			fall.m_path                 = demo.m_held.front( ).m_coming;
			fall.m_path.front( ).m_tick = 620;
			demo.m_falls                = { fall };
			demo.m_on_ground.assign( 700, true );
			recorded_partner::build_links( demo, nullptr, nullptr );

			if( demo.m_links.size( ) != 1 || demo.m_links[ 0 ].m_block != 629 || demo.m_links[ 0 ].m_lag != 9 ) {
				std::printf( "    waits for a dropper: %zu links\n", demo.m_links.size( ) );
				return false;
			}

			flight_world_t world;
			world.m_comes = 1050;
			play_flight( demo, { -768.0f, -181.0f, 37.0f }, world );

			// one that lay before it fell is nobody's to make.
			demo.m_falls.front( ).m_lay = true;
			recorded_partner::build_links( demo, nullptr, nullptr );

			if( world.m_moves == 1 && world.m_moved_at == 630 && demo.m_links.empty( ) )
				return true;

			std::printf( "    waits for a dropper: %d moves, the first at %d, %zu links\n", world.m_moves,
			             world.m_moved_at, demo.m_links.size( ) );

			return false;
		}

		// Bridge Testing's ball comes on a cycle of the map's own, so ours of its
		// name is put on the run's flight where the run's kept flight starts;
		// nothing is moved when ours is there already.
		bool test_ball_flight( ) {
			partner_held_t ball = flying_ball( );
			replay_demo_t  demo = walking_run( );
			demo.m_held         = { ball };

			// the flight is read from the packets, only for a ball with a name.
			demos::demo_moment_t start{ };
			vector_t             velocity{ };
			const bool           started = flight_start( demo, ball, start, velocity ) && start.m_tick == 630 &&
			                     std::fabs( velocity.m_x ) < 0.5f && std::fabs( velocity.m_y + 600.0f ) < 0.5f &&
			                     std::fabs( velocity.m_z ) < 0.5f;
			partner_held_t unnamed = ball;
			unnamed.m_name[ 0 ]    = '\0';
			const bool needs_name  = !flight_start( demo, unnamed, start, velocity );

			// one the runner had until then comes when they bring it.
			replay_demo_t  brings = demo;
			demos::taken_t taken{ };
			taken.m_entity = ball.m_entity;
			taken.m_tick   = 640;
			brings.m_taken.push_back( taken );
			const bool brought = !flight_start( brings, ball, start, velocity );

			// ours waits at the pit's edge, or already flies in step.
			flight_world_t waiting;
			play_flight( demo, { -768.0f, -181.0f, 37.0f }, waiting );
			const bool flown = waiting.m_moves == 1 && waiting.m_moved_at == 630 &&
			                   std::fabs( waiting.m_ball.m_y - 600.0f ) < 0.5f &&
			                   std::fabs( waiting.m_velocity.m_y + 600.0f ) < 0.5f;
			flight_world_t in_step;
			play_flight( demo, { 95.0f, 610.0f, 40.0f }, in_step );
			const bool left_alone = in_step.m_moves == 0;

			const bool runs   = world_record_ball_flies( );
			const bool waited = waits_for_dropper( demo );

			const bool all = started && needs_name && brought && flown && left_alone && runs && waited;
			if( !all )
				std::printf( "    ball flight: started %d named %d brought %d flown %d (%d moves at %d) left alone %d "
				             "runs %d waited %d\n",
				             started, needs_name, brought, flown, waiting.m_moves, waiting.m_moved_at, left_alone, runs,
				             waited );

			return all;
		}

		// the run carries a reflection cube through a pair at 650 that turns both around: a guest's packets, every 3
		// ticks, have the cube on the near side at 649 and on the far one at 652.
		constexpr float far_side{ 5000.0f };
		constexpr float near_yaw{ 182.0f };
		constexpr float far_yaw{ 1.0f };

		replay_demo_t carried_through( bool guessed ) {
			replay_demo_t  demo = walking_run( );
			partner_held_t cube{ };
			cube.m_entity  = 50;
			cube.m_from    = 640;
			cube.m_to      = 690;
			cube.m_guessed = guessed;

			for( demos::demo_moment_t& moment : demo.m_moments ) {
				if( moment.m_tick >= 650 )
					moment.m_position.m_x += far_side;

				if( moment.m_tick < 640 || moment.m_tick >= 690 || moment.m_tick % 3 != 1 )
					continue;

				demos::demo_moment_t place = moment;
				place.m_position.m_z       = eye_height;
				place.m_angles             = { 0.0f, moment.m_tick < 650 ? near_yaw : far_yaw, 0.0f };
				cube.m_path.push_back( place );
			}

			demo.m_held.push_back( cube );

			return demo;
		}

		// our cube, left behind by the trip, and how it was turned as it was put back.
		struct carried_world_t {
			vector_t     m_cube{ };
			float        m_yaw{ near_yaw };
			std::int32_t m_moves{ };
		};

		bool carried_entity( void* context, std::int32_t index, server_entity_t& entity ) {
			if( index != 50 )
				return false;

			const auto& game  = *static_cast< carried_world_t* >( context );
			entity            = { };
			entity.m_class    = "prop_weighted_cube";
			entity.m_position = game.m_cube;
			entity.m_angles   = { 0.0f, game.m_yaw, 0.0f };

			return true;
		}

		bool carried_move( void* context, std::int32_t, const vector_t* position, const vector_t* angles,
		                   const vector_t* ) {
			auto& game  = *static_cast< carried_world_t* >( context );
			game.m_cube = *position;
			game.m_yaw  = angles ? angles->m_y : game.m_yaw;
			++game.m_moves;

			return true;
		}

		// the cube is in its hands until the trip, which our game doesn't take it through.
		carried_world_t play_carried( replay_demo_t demo ) {
			carried_world_t  world;
			replay_sources_t sources = idle_sources( &world );
			sources.m_entity         = carried_entity;
			sources.m_move           = carried_move;

			Replay replay;
			replay.set_sources( sources, "test" );
			replay.use( demo, 0 );
			replay.start( 1000 );

			for( std::int32_t at = 1000; at <= 1060; ++at ) {
				const float    into = static_cast< float >( replay.player_tick( at ) - 600 );
				player_state_t partner{ };
				partner.m_known    = true;
				partner.m_position = { into > 50.0f ? into + far_side : into, 0.0f, 0.0f };

				if( into < 50.0f )
					world.m_cube = { into, 0.0f, eye_height };

				replay.follow( at, partner );
			}

			return world;
		}

		// what it carries comes through a pair turned as the run's was, or a reflection cube sends its laser the
		// other way (Rat Maze). with no places in the demo nothing says how, so it stays as it is.
		bool test_carried_through_turned( ) {
			const carried_world_t known   = play_carried( carried_through( false ) );
			const carried_world_t guessed = play_carried( carried_through( true ) );

			const bool turned = known.m_moves == 1 && known.m_cube.m_x > far_side && known.m_yaw == far_yaw;
			const bool left   = guessed.m_moves == 1 && guessed.m_cube.m_x > far_side && guessed.m_yaw == near_yaw;

			if( !( turned && left ) )
				std::printf( "    carried through turned: %d moves to %.0f yaw %.0f, guessed %d to %.0f yaw %.0f\n",
				             known.m_moves, static_cast< double >( known.m_cube.m_x ),
				             static_cast< double >( known.m_yaw ), guessed.m_moves,
				             static_cast< double >( guessed.m_cube.m_x ), static_cast< double >( guessed.m_yaw ) );

			return turned && left;
		}

		// let go right behind the pair: the last packet in hand still has it on the near side, the player not. ours
		// comes out in its hands all the same (Behind the Scenes' disk, put into its slot through a portal).
		bool test_carried_let_go_behind( ) {
			replay_demo_t   demo = carried_through( false );
			partner_held_t& cube = demo.m_held.front( );

			while( cube.m_path.back( ).m_tick >= 650 )
				cube.m_path.pop_back( );

			demos::demo_moment_t last = cube.m_path.back( );
			last.m_tick               = 650;
			last.m_position.m_x       = 50.0f;
			cube.m_path.push_back( last );
			cube.m_to = 652;

			const carried_world_t world = play_carried( demo );

			return world.m_moves == 1 && std::fabs( world.m_cube.m_x - far_side - 51.0f ) <= recorded_partner::held_reach;
		}

		// how far it turns from its run's view, in degrees, as it stands with the other player behind it.
		float turns_around( bool carrying ) {
			replay_demo_t demo = walking_run( );

			if( carrying ) {
				partner_held_t cube{ };
				cube.m_entity = 50;
				cube.m_from   = 605;
				cube.m_to     = 690;
				cube.m_path   = { demo.m_moments[ 10 ], demo.m_moments[ 80 ] };
				demo.m_held.push_back( cube );
			}

			hold_rig_t rig( demo );
			rig.m_runner.m_known    = true;
			rig.m_runner.m_position = { -300.0f, 0.0f, 0.0f };
			rig.m_replay.hold( 620, 300 );
			rig.m_replay.start( 1000 );
			rig.follow( 1000, 1020 );
			const float run = rig.command( 1020 ).m_angles.m_y;
			rig.follow( 1021, 1300 );

			return std::fabs( rig.command( 1300 ).m_angles.m_y - run );
		}

		// what it carries would turn with it, off the button it holds down with it (Wall Intro).
		bool test_carried_looks_ahead( ) {
			const float free  = turns_around( false );
			const float holds = turns_around( true );

			if( free < 90.0f || holds > 1.0f )
				std::printf( "    carried looks ahead: turns %.0f without and %.0f with a cube\n", static_cast< double >( free ),
				             static_cast< double >( holds ) );

			return free >= 90.0f && holds <= 1.0f;
		}

		// the run: the lever pressed with use at 640, ours swung at 643, the other
		// player's at 650, and a door at 655 that stays open.
		replay_demo_t levers_run( ) {
			replay_demo_t demo = walking_run( );

			for( demos::demo_usercmd_t& command : demo.m_commands ) {
				if( command.m_tick == 640 )
					command.m_command.m_buttons |= sdk::IN_USE;
			}

			gate_t own     = named( "lever_a-knob", gate_kind_t::mover );
			own.m_open     = 643;
			own.m_close    = 700;
			own.m_position = { 60.0f, 0.0f, 60.0f };

			gate_t other = own;
			copy_text( other.m_name, sizeof( other.m_name ), "lever_b-knob" );
			other.m_open     = 650;
			other.m_close    = 705;
			other.m_position = { 900.0f, 0.0f, 60.0f };

			gate_t door = other;
			copy_text( door.m_name, sizeof( door.m_name ), "exit_door" );
			door.m_open  = 655;
			door.m_close = -1;
			demo.m_gates = { own, other, door };

			return demo;
		}

		// our game's levers 70 and 71: a press (Open) swings ours.
		struct lever_world_t {
			// the levers' pitches, the run tick the other's swings at, the run
			// ticks ours was pressed again at and the last run tick it got to.
			float                       m_own{ };
			float                       m_other{ };
			std::int32_t                m_other_at{ -1 };
			std::int32_t                m_now{ };
			std::vector< std::int32_t > m_presses;
			std::int32_t                m_last{ };
		};

		bool lever_entity( void* context, std::int32_t index, server_entity_t& entity ) {
			auto& game = *static_cast< lever_world_t* >( context );

			if( index != 70 && index != 71 )
				return false;

			entity          = { };
			entity.m_class  = "func_door_rotating";
			entity.m_name   = index == 70 ? "lever_a-knob" : "LEVER_B-knob";
			entity.m_angles = { index == 70 ? game.m_own : game.m_other, 180.0f, 0.0f };

			return true;
		}

		bool lever_line( void* context, const char* text ) {
			auto& game = *static_cast< lever_world_t* >( context );

			if( std::strstr( text, "\"lever_a-knob\",\"Open\"" ) ) {
				game.m_presses.push_back( game.m_now );
				game.m_own = 20.0f;
			}

			return true;
		}

		struct lever_case_t {
			std::int32_t m_other_at;       // the run tick the other's lever swings at
			bool         m_own_moves;      // ours swings on its own at 643
			bool         m_held{ false };  // it stands at 645 for 10 ticks
		};

		// the levers' run played into world.
		void play_levers( const replay_demo_t& demo, const lever_case_t& one, lever_world_t& world ) {
			world.m_other_at         = one.m_other_at;
			replay_sources_t sources = idle_sources( &world );
			sources.m_entity         = lever_entity;
			sources.m_run            = lever_line;

			Replay replay;
			replay.set_sources( sources, "test" );
			replay_demo_t played = demo;
			replay.use( played, 0 );

			if( one.m_held )
				replay.hold( 645, 10 );

			replay.start( 1000 );

			for( std::int32_t at = 1000; at <= 1000 + 99; ++at ) {
				world.m_now = replay.player_tick( at );

				if( one.m_own_moves && world.m_now == 643 )
					world.m_own = 20.0f;

				if( world.m_now == world.m_other_at )
					world.m_other = 20.0f;

				// both swing back 30 ticks after.
				if( world.m_now == 676 && world.m_presses.empty( ) )
					world.m_own = 0.0f;

				player_state_t partner{ };
				partner.m_known    = true;
				partner.m_position = { static_cast< float >( world.m_now - 600 ), 0.0f, 0.0f };
				replay.follow( at, partner );
				world.m_last = std::max( world.m_last, world.m_now );
			}
		}

		// pressed again only when ours doesn't move, or the other's moves too late.
		bool levers_pressed_again( const replay_demo_t& demo ) {
			lever_world_t in_step;
			play_levers( demo, { 650, true }, in_step );
			lever_world_t stuck;
			play_levers( demo, { 650, false }, stuck );
			lever_world_t late;
			play_levers( demo, { 680, true }, late );

			// standing at 645, the track stops; it is pressed again all the
			// same, its track stopped there.
			lever_world_t waiting;
			play_levers( demo, { 650, false, true }, waiting );

			// with no press of its own (the other robot's levers), none.
			replay_demo_t unpressed = demo;

			for( demos::demo_usercmd_t& recorded : unpressed.m_commands )
				recorded.m_command.m_buttons &= ~sdk::IN_USE;

			lever_world_t watched;
			play_levers( unpressed, { 650, true, true }, watched );
			const bool played = in_step.m_presses.empty( ) && stuck.m_presses.size( ) == 1 &&
			                    stuck.m_presses[ 0 ] == 647 && late.m_presses.size( ) == 1 &&
			                    late.m_presses[ 0 ] >= 680 && late.m_presses[ 0 ] <= 682 &&
			                    waiting.m_presses.size( ) == 1 && waiting.m_presses[ 0 ] >= 645 &&
			                    waiting.m_presses[ 0 ] <= 646 && watched.m_presses.empty( ) && watched.m_last >= 680;
			if( !played ) {
				std::printf( "    press together: in step %zu, stuck %zu at %d, late %zu at %d\n",
				             in_step.m_presses.size( ), stuck.m_presses.size( ),
				             stuck.m_presses.empty( ) ? -1 : stuck.m_presses[ 0 ], late.m_presses.size( ),
				             late.m_presses.empty( ) ? -1 : late.m_presses[ 0 ] );
				std::printf( "    press together: waiting %zu at %d, watched to %d\n", waiting.m_presses.size( ),
				             waiting.m_presses.empty( ) ? -1 : waiting.m_presses[ 0 ], watched.m_last );
			}

			return played;
		}

		// however late the other player is, and however often their pull comes to nothing, each is answered with one of its
		// own; once both swung together there is no other.
		bool levers_answer_each_pull( ) {
			constexpr std::int32_t first_pull{ 2000 };
			constexpr std::int32_t between{ 200 };

			lever_world_t    world;
			replay_sources_t sources = idle_sources( &world );
			sources.m_entity         = lever_entity;
			sources.m_run            = lever_line;

			Replay        replay;
			replay_demo_t demo = levers_run( );
			replay.set_sources( sources, "test" );
			replay.use( demo, 0 );
			replay.hold( 645, 3000 );
			replay.start( 1000 );

			for( std::int32_t at = 1000; at < 1000 + 3000; ++at ) {
				const std::int32_t pulls = at < first_pull ? 0 : ( at - first_pull ) / between + 1;
				const std::int32_t into  = at < first_pull ? at - 1043 : ( at - first_pull ) % between;
				const bool         swung = into >= 0 && into < 30;

				// its own swings with the run, and stays still at the first four answers.
				world.m_now   = replay.player_tick( at );
				world.m_other = swung && pulls > 0 ? 20.0f : 0.0f;
				world.m_own   = swung && ( pulls == 0 || ( pulls > 4 && into > 0 ) ) ? 20.0f : 0.0f;

				player_state_t partner{ };
				partner.m_known        = true;
				partner.m_position.m_x = static_cast< float >( world.m_now - 600 );
				replay.follow( at, partner );
			}

			if( world.m_presses.size( ) != 5 )
				std::printf( "    press together: %zu answers to 10 pulls\n", world.m_presses.size( ) );

			return world.m_presses.size( ) == 5;
		}

		// orange presses both of Bridge Testing's end levers, 2b at 1992 and 2a at
		// 2002; blue never uses anything.
		bool bridge_levers_pair( const std::vector< press_pair_t >& pairs ) {
			return pairs.size( ) == 2 && std::strcmp( pairs[ 0 ].m_own.m_name, "lever_2b-push_button_knob" ) == 0 &&
			       std::strcmp( pairs[ 0 ].m_other.m_name, "lever_2a-push_button_knob" ) == 0 &&
			       pairs[ 0 ].m_use == 1992 && !pairs[ 0 ].m_theirs &&
			       std::strcmp( pairs[ 1 ].m_own.m_name, "lever_2a-push_button_knob" ) == 0 &&
			       pairs[ 1 ].m_use == 2002 && !pairs[ 1 ].m_theirs;
		}

		// the WR runs (P2SR_TEST_DEMOS): Bridge Testing's two end levers pair up in
		// orange's demo, and nothing else does.
		bool world_record_levers_pair( ) {
			const std::string folder = os::environment_variable( "P2SR_TEST_DEMOS" );
			std::string       probe;

			if( folder.empty( ) || !read_board_demo( folder, "129453", probe ) ) {
				std::printf( "    press together: the WR runs skipped (P2SR_TEST_DEMOS has no board demos)\n" );
				return true;
			}

			struct run_t {
				const char*  m_one;
				const char*  m_other;
				std::int32_t m_slot;
			};

			constexpr run_t runs_of[]{
			    { "184544", "184545", 1 },
			    { "184545", "184544", 0 },
			    { "111780", "111781", 1 },
			    { "111781", "111780", 0 },
			    { "67591", "67590", 1 },
			    { "67590", "67591", 0 },
			    { "156179", "156180", 1 },
			    { "156180", "156179", 0 },
			    { "131850", "131849", 1 },
			    { "131849", "131850", 0 },
			    { "160257", "160256", 1 },
			    { "160256", "160257", 0 },
			    { "95164", "95163", 1 },
			    { "95163", "95164", 0 },
			    { "124194", "124195", 1 },
			    { "124195", "124194", 0 },
			    { "129453", "129454", 1 },
			    { "129454", "129453", 0 },
			    { "85067", "85066", 1 },
			    { "85066", "85067", 0 },
			};
			bool runs = true;

			for( const run_t& one : runs_of ) {
				replay_demo_t run;

				if( !replay_of( folder, one.m_one, one.m_other, one.m_slot, run ) ) {
					std::printf( "    press together: %s not read\n", one.m_one );
					runs = false;
					continue;
				}

				std::vector< press_pair_t > pairs;
				press_pairs( run, pairs );

				const bool orange = std::strcmp( one.m_one, "129453" ) == 0;
				const bool right  = orange ? bridge_levers_pair( pairs ) : pairs.empty( );

				for( const press_pair_t& pair : pairs )
					std::printf( "    press together: %s presses %s at %d (open %d to %d) with %s (open %d to %d)\n",
					             one.m_one, pair.m_own.m_name, pair.m_use, pair.m_own.m_open, pair.m_own.m_close,
					             pair.m_other.m_name, pair.m_other.m_open, pair.m_other.m_close );

				if( !right ) {
					std::printf( "    press together: %s has %zu pairs\n", one.m_one, pairs.size( ) );
					runs = false;
				}
			}

			return runs;
		}

		// presses made together with the other player's: a lever this player
		// pressed pairs with the other's that swung then; the played replay presses
		// again when its own doesn't move, and again when the other's moves too late.
		bool test_press_together( ) {
			replay_demo_t demo = levers_run( );

			// a leaf of the door they open is nearer its eye, and starts later than its lever.
			gate_t leaf = demo.m_gates.front( );
			copy_text( leaf.m_name, sizeof( leaf.m_name ), "door_leaf" );
			leaf.m_open     = 646;
			leaf.m_close    = 900;
			leaf.m_position = { 45.0f, 0.0f, 60.0f };
			demo.m_gates.push_back( leaf );

			std::vector< press_pair_t > pairs;
			press_pairs( demo, pairs );
			const bool paired = pairs.size( ) == 1 && std::strcmp( pairs[ 0 ].m_own.m_name, "lever_a-knob" ) == 0 &&
			                    std::strcmp( pairs[ 0 ].m_other.m_name, "lever_b-knob" ) == 0 &&
			                    pairs[ 0 ].m_use == 640 && pairs[ 0 ].m_theirs;

			// the line that presses it again; none for a name that would end it.
			std::string command;
			const bool  line = press_command( "lever_a-knob", command ) &&
			                  command == R"(cmd1 script {EntFire("lever_a-knob","Open","",0,null)})" &&
			                  !press_command( "a\"b", command );

			const bool played = levers_pressed_again( demo ) && levers_answer_each_pull( );
			const bool runs   = world_record_levers_pair( );

			const bool all = paired && line && played && runs;
			if( !all )
				std::printf( "    press together: paired %d line %d played %d runs %d\n", paired, line, played, runs );

			return all;
		}

		// a player's portal does the run's portal's job when it is on its surface
		// and over it, wherever the player's aim put it there.
		bool test_portal_serves( ) {
			// Flings: the wall the partner walks into (blue portal 2, facing +x),
			// and a player's shot 60 units along it.
			gate_t wall       = named( "blue portal 2", gate_kind_t::portal );
			wall.m_portal     = 2;
			wall.m_position   = { -64.0f, -155.1f, 184.0f };
			const bool along  = serves( wall, { -64.0f, -95.0f, 184.0f } );
			const bool beside = !serves( wall, { -64.0f, -219.2f, 184.0f } ) &&
			                    !serves( wall, { -20.0f, -155.1f, 184.0f } );
			const bool above = serves( wall, { -64.0f, -155.1f, 290.0f } ) &&
			                   !serves( wall, { -64.0f, -155.1f, 296.1f } );

			// Lasers: blue's first portal 2 (603), 108 units along the wall
			// from the one the partner goes through (777), isn't it.
			gate_t lasers     = wall;
			lasers.m_position = { -921.0f, -256.0f, -520.0f };
			lasers.m_angles   = { 0.0f, 90.0f, 0.0f };
			const bool first  = !serves( lasers, { -1029.0f, -256.0f, -520.0f } ) &&
			                   serves( lasers, { -960.0f, -256.0f, -520.0f } );

			// a floor portal (Flings' orange portal 1): on the floor over it,
			// not on the wall beside it.
			gate_t floor     = wall;
			floor.m_position = { 704.0f, 1056.0f, 18.0f };
			floor.m_angles   = { 270.0f, 97.9f, 0.0f };

			const bool flat = serves( floor, { 650.0f, 1100.0f, 18.5f } ) &&
			                  !serves( floor, { 704.0f, 1056.0f, 74.0f } );
			if( !( along && beside && above && first && flat ) )
				std::printf( "    portal serves: along %d beside %d above %d first %d flat %d\n", along, beside, above,
				             first, flat );

			return along && beside && above && first && flat;
		}

		constexpr test_t tests[]{
		    { "partner gates portal serves", test_portal_serves },
		    { "partner gates shot waits", test_shot_waits },
		    { "partner falls", test_falls },
		    { "partner gates ball flight", test_ball_flight },
		    { "partner carries through turned", test_carried_through_turned },
		    { "partner carries, let go behind a pair", test_carried_let_go_behind },
		    { "partner carries looks ahead", test_carried_looks_ahead },
		    { "partner gates press together", test_press_together },
		};
	}

	// partner flight tests go here, in this file only.
	test_table_t partner_flights_tests( ) noexcept {
		return make_table( tests );
	}
}
