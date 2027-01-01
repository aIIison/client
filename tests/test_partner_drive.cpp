#include "config.h"
#include "config_file.h"
#include "events.h"
#include "practice/practice.h"
#include "practice/practice_logic.h"
#include "practice_support.h"
#include "recorded_partner/recorded_partner.h"
#include "recorded_partner/test_drive.h"
#include "recorded_partner/view_check.h"
#include "settings/settings_layout.h"
#include "settings/settings_model.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ticks.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

namespace p2sr::tests {
	namespace {
		using namespace practice;
		using namespace recorded_partner;

		// the Practice screen's view: You play reads and writes the partner robot, and the demo is asked for the side
		// the player doesn't pick there, except while the partner in play waits for another map's.
		bool test_recorded_partner_practice_view( ) {
			partner_rig_t rig;
			rig.m_state = recorded_partner::demo_state_t::downloading;
			Events                            events;
			Config                            config;
			recorded_partner::RecordedPartner partner;
			if( !( partner.demo( "mp_coop_doors", robot_t::blue ) == recorded_partner::demo_state_t::unknown &&
			       partner.player_robot( ) == robot_t::blue ) )
				return false;

			if( !partner.install( rig.sources( events, config ) ) )
				return false;

			partner.switch_to( true );

			const setting_id_t setting = config.find( recorded_partner::robot_setting );
			if( !( partner.player_robot( ) == robot_t::blue && std::strcmp( config.text( setting ), "orange" ) == 0 ) )
				return false;

			partner.set_player_robot( robot_t::orange );
			if( !( partner.player_robot( ) == robot_t::orange && std::strcmp( config.text( setting ), "blue" ) == 0 ) )
				return false;

			partner.set_player_robot( robot_t::none );
			if( !( partner.player_robot( ) == robot_t::orange ) )
				return false;

			// You play as it is set, then as it is picked over a paused map.
			if( !( partner.demo( "mp_coop_doors", robot_t::orange ) == recorded_partner::demo_state_t::downloading &&
			       rig.m_maps.size( ) == 1 && rig.m_maps[ 0 ] == "mp_coop_doors" &&
			       rig.m_robots.back( ) == robot_t::blue ) )
				return false;

			partner.demo( "mp_coop_doors", robot_t::blue );
			if( !( rig.m_robots.back( ) == robot_t::orange && partner.player_robot( ) == robot_t::orange ) )
				return false;

			// the partner in play waits for Doors: Lasers isn't asked for.
			if( !( partner.arm( "mp_coop_doors" ) ) )
				return false;

			rig.m_maps.clear( );
			if( !( partner.demo( "mp_coop_lasers", robot_t::blue ) == recorded_partner::demo_state_t::unknown &&
			       rig.m_maps.empty( ) &&
			       partner.demo( "mp_coop_doors", robot_t::blue ) == recorded_partner::demo_state_t::downloading &&
			       rig.m_maps.size( ) == 1 ) )
				return false;

			partner.remove( );

			return true;
		}

		// the engine a replay drives: its sources, and what it was told.
		struct replay_rig_t {
			command_source_fn_t         m_source[ 2 ]{ };
			void*                       m_context[ 2 ]{ };
			std::vector< std::int32_t > m_moved;  // the players teleported
			std::vector< vector_t >     m_teleported;
			std::vector< vector_t >     m_placed;
			std::vector< vector_t >     m_speeds;  // with each placement
			std::vector< vector_t >     m_views;
			std::vector< std::string >  m_problems;
			std::int32_t                m_jumped{ };  // how often a player was told to count as one who jumped
			std::int32_t                m_stood{ };   // and its crouch to be over
			bool                        m_refuse{ };

			// the player's crouch: on its way into one, the milliseconds of that to go, and something in the way of its head.
			bool         m_ducking{ };
			std::int32_t m_crouch_left{ };
			bool         m_no_room{ };

			static bool set_source( void* context, std::int32_t player, command_source_fn_t source,
			                        void* source_context ) {
				auto& rig = *static_cast< replay_rig_t* >( context );

				if( player < 0 || player > 1 )
					return false;

				rig.m_source[ player ]  = source;
				rig.m_context[ player ] = source_context;

				return true;
			}

			static bool teleport( void* context, std::int32_t player, const vector_t* position, const vector_t*,
			                      const vector_t* ) {
				auto& rig = *static_cast< replay_rig_t* >( context );
				rig.m_moved.push_back( player );

				if( position )
					rig.m_teleported.push_back( *position );

				return true;
			}

			static bool place( void* context, std::int32_t, const vector_t& position, const vector_t& velocity ) {
				auto& rig = *static_cast< replay_rig_t* >( context );
				rig.m_placed.push_back( position );
				rig.m_speeds.push_back( velocity );

				return !rig.m_refuse;
			}

			static bool set_jumped( void* context, std::int32_t ) {
				++static_cast< replay_rig_t* >( context )->m_jumped;
				return true;
			}

			static bool end_crouch( void* context, std::int32_t ) {
				++static_cast< replay_rig_t* >( context )->m_stood;
				return true;
			}

			static bool set_crouch_time( void* context, std::int32_t, std::int32_t left ) {
				static_cast< replay_rig_t* >( context )->m_crouch_left = left;
				return true;
			}

			static bool field( void* context, std::int32_t, const char* name, std::int64_t& value ) {
				const auto& rig = *static_cast< replay_rig_t* >( context );

				if( std::strcmp( name, "m_Local.m_bDucking" ) == 0 )
					value = rig.m_ducking ? 1 : 0;
				else if( std::strcmp( name, "m_Local.m_nDuckTimeMsecs" ) == 0 )
					value = rig.m_crouch_left;
				else
					return false;

				return true;
			}

			static bool sweep( void* context, const vector_t&, const vector_t&, const vector_t&, const vector_t&,
			                   const std::int32_t*, std::size_t, std::int32_t, sweep_t& out ) {
				out.m_start_solid = static_cast< replay_rig_t* >( context )->m_no_room;
				return true;
			}

			static bool run( void*, const char* ) {
				return true;
			}

			static void on_problem( void* context, const char* why ) {
				static_cast< replay_rig_t* >( context )->m_problems.emplace_back( why );
			}

			static bool set_view( void* context, std::int32_t, const vector_t& angles ) {
				static_cast< replay_rig_t* >( context )->m_views.push_back( angles );

				return true;
			}

			recorded_partner::replay_sources_t sources( ) {
				recorded_partner::replay_sources_t sources{ };
				sources.m_set_source = set_source;
				sources.m_teleport   = teleport;
				sources.m_place      = place;
				sources.m_set_jumped = set_jumped;
				sources.m_end_crouch = end_crouch;
				sources.m_field      = field;
				sources.m_sweep      = sweep;
				sources.m_run        = run;
				sources.m_context    = this;

				sources.m_set_crouch_time = set_crouch_time;

				return sources;
			}
		};

		// a run going +x a unit a tick from 600 to 699, its view turning a degree a tick.
		recorded_partner::replay_demo_t straight_run( ) {
			recorded_partner::replay_demo_t demo{ };

			for( std::int32_t tick = 600; tick < 700; ++tick ) {
				const float          into = static_cast< float >( tick - 600 );
				demos::usercmd_t     command{ };
				demos::demo_moment_t moment{ };
				command.m_angles = { 0.0f, into, 0.0f };
				moment           = { tick, { into, 0.0f, 0.0f }, { 60.0f, 0.0f, 0.0f }, command.m_angles, 0, 0, tick };
				demo.m_commands.push_back( { tick, 0, command } );
				demo.m_moments.push_back( moment );
			}

			demo.m_run_start = 600;
			demo.m_lag       = 0;

			return demo;
		}

		// a single player's demo says how fast they were at each place, in the packet sent a tick later; a coop
		// robot's goes by its path.
		bool test_replay_own_velocity( ) {
			replay_rig_t rig;
			Replay       replay;
			replay.set_sources( rig.sources( ), "test" );
			replay.set_exact( true );

			for( const robot_t robot : { robot_t::none, robot_t::blue } ) {
				replay_demo_t demo = straight_run( );
				demo.m_robot       = robot;

				demos::runner_state_t packet{ };
				packet.m_tick     = 611;
				packet.m_grounded = true;
				packet.m_velocity = { 61.5f, 2.0f, 0.0f };
				demo.m_runner_states.push_back( packet );

				replay.use( demo, 0 );
				replay.start( 1000 );

				player_state_t player{ };
				player.m_known    = true;
				player.m_position = { 10.0f, 0.0f, 0.0f };
				replay.follow( 1010, player );
			}

			return rig.m_speeds.size( ) == 2 && rig.m_speeds[ 0 ].m_x == 61.5f && rig.m_speeds[ 0 ].m_y == 2.0f &&
			       rig.m_speeds[ 1 ].m_x == 60.0f && rig.m_speeds[ 1 ].m_y == 0.0f;
		}

		// in the air from a jump of its run it counts as one who jumped, on the ground it doesn't. crouched there, it
		// stands where its run stood.
		bool test_replay_jump_counts( ) {
			replay_demo_t demo = straight_run( );

			for( const std::int32_t tick : { 605, 608, 610, 612 } ) {
				demos::runner_state_t packet{ };
				packet.m_tick     = tick;
				packet.m_jumped   = tick == 608 || tick == 610;
				packet.m_ducked   = tick == 608;
				packet.m_grounded = !packet.m_jumped;
				demo.m_runner_states.push_back( packet );
			}

			replay_rig_t rig;
			Replay       replay;
			replay.set_sources( rig.sources( ), "test" );
			replay.set_exact( true );
			replay.use( demo, 0 );
			replay.start( 1000 );

			for( std::int32_t tick = 1005; tick < 1016; ++tick ) {
				player_state_t player{ };
				player.m_known    = true;
				player.m_ducked   = true;
				player.m_position = { static_cast< float >( tick - 1000 ), 0.0f, 0.0f };
				replay.follow( tick, player );
			}

			return rig.m_placed.size( ) == 11 && rig.m_jumped == 4 && rig.m_stood == 2;
		}

		// does the partner hold the crouch key on our tick?
		bool crouches( replay_rig_t& rig, std::int32_t tick ) {
			player_command_t command{ };
			rig.m_source[ 0 ]( rig.m_context[ 0 ], tick, command );
			return ( command.m_buttons & sdk::IN_DUCK ) != 0;
		}

		// a run that lagged pressed its crouch key long before it crouched: it counts from a packet before the crouch,
		// and always in a jump.
		bool test_replay_late_crouch( ) {
			replay_demo_t demo = straight_run( );

			for( demos::demo_usercmd_t& command : demo.m_commands )
				command.m_command.m_buttons = sdk::IN_DUCK;

			for( std::int32_t tick = 600; tick < 640; tick += demos::packet_ticks ) {
				demos::runner_state_t packet{ };
				packet.m_tick    = tick;
				packet.m_jumped  = tick < 609;
				packet.m_ducking = tick >= 621;
				demo.m_runner_states.push_back( packet );
			}

			replay_rig_t rig;
			Replay       replay;
			replay.set_sources( rig.sources( ), "test" );
			replay.use( demo, 0 );
			replay.start( 1000 );

			return crouches( rig, 1005 ) && !crouches( rig, 1012 ) && !crouches( rig, 1017 ) && crouches( rig, 1018 ) &&
			       crouches( rig, 1030 );
		}

		// crouched in the air, where its run left the ground without a jump and crouched at 630: it is stood up until just
		// before that, but not into something.
		bool test_replay_stands_in_air( ) {
			for( const bool no_room : { false, true } ) {
				replay_demo_t demo = straight_run( );

				for( std::int32_t tick = 600; tick < 680; ++tick ) {
					demos::runner_state_t packet{ };
					packet.m_tick     = tick;
					packet.m_grounded = tick < 610;
					packet.m_ducked   = tick >= 630;
					demo.m_runner_states.push_back( packet );
				}

				replay_rig_t rig;
				Replay       replay;
				rig.m_no_room = no_room;
				replay.set_sources( rig.sources( ), "test" );
				replay.set_exact( true );
				replay.use( demo, 0 );
				replay.start( 1000 );

				for( std::int32_t tick = 1000; tick < 1040; ++tick ) {
					player_state_t player{ };
					player.m_known    = true;
					player.m_ducked   = true;
					player.m_position = { static_cast< float >( tick - 1000 ), 0.0f, 0.0f };
					replay.follow( tick, player );
				}

				// from 610 to 626.
				if( rig.m_stood != ( no_room ? 0 : 17 ) || rig.m_jumped != 0 )
					return false;
			}

			return true;
		}

		// its run begins to crouch at 615, and is crouched from 625 on. waiting at 620, a crouch it has begun is as far then
		// as before; at 630 it goes on.
		bool test_replay_waits_crouching( ) {
			for( const std::int32_t stands : { 620, 630 } ) {
				replay_demo_t demo = straight_run( );

				for( std::int32_t tick = 600; tick < 680; ++tick ) {
					demos::runner_state_t packet{ };
					packet.m_tick    = tick;
					packet.m_ducking = tick >= 615 && tick < 625;
					packet.m_ducked  = tick >= 625;
					demo.m_runner_states.push_back( packet );
				}

				replay_rig_t rig;
				Replay       replay;
				replay.set_sources( rig.sources( ), "test" );
				replay.use( demo, 0 );
				replay.hold( stands, 50 );
				replay.start( 1000 );
				rig.m_crouch_left = 1000;
				std::int32_t took{ };

				for( std::int32_t tick = 1000; replay.track( ) < 635.0 && tick < 1100; ++tick ) {
					player_state_t player{ };
					player.m_known    = true;
					player.m_position = { static_cast< float >( replay.track( ) ) - 600.0f, 0.0f, 0.0f };
					rig.m_ducking     = replay.track( ) >= 615.0;
					replay.follow( tick, player );

					// the game's tick.
					rig.m_crouch_left -= rig.m_ducking ? 16 : 0;
					took += rig.m_ducking ? 1 : 0;
				}

				// the ticks from 615 to 635 without the wait, one more or less; or all of them.
				const std::int32_t counted = ( 1000 - rig.m_crouch_left ) / 16;
				const bool         right   = stands == 620 ? std::abs( counted - 20 ) <= 1 : counted == took;

				if( replay.track( ) != 635.0 || took <= 60 || !right ) {
					std::printf( "    replay waits crouching: at %d track %.1f took %d counted %d\n", stands,
					             replay.track( ), took, counted );
					return false;
				}
			}

			return true;
		}

		// our 1005 is the first run's 545, our 2005 the second's 575.
		bool drives_own_commands( replay_rig_t& rig ) {
			player_command_t one{ }, other{ };
			if( !( rig.m_source[ 0 ]( rig.m_context[ 0 ], 1005, one ) && one.m_angles.m_y == 545.0f &&
			       rig.m_source[ 1 ]( rig.m_context[ 1 ], 2005, other ) && other.m_angles.m_y == 575.0f ) )
				return false;

			return true;
		}

		// our timer's start stands for the run's; each tick the run is where its timer counted as many
		// ticks as ours, and a demo without its timer keeps its start.
		bool follows_timers( replay_rig_t& rig, recorded_partner::Replay& first, recorded_partner::Replay& second ) {
			player_command_t one{ };

			first.timer_started( 1003 );
			if( !( first.start_tick( ) == 1003 && rig.m_source[ 0 ]( rig.m_context[ 0 ], 1008, one ) &&
			       one.m_angles.m_y == 545.0f && second.start_tick( ) == 2000 ) )
				return false;

			// each tick, the run is where its timer counted as many ticks as
			// ours: a tick our timer missed holds the run back; a demo
			// without its timer keeps its start.
			first.timer_ticks( 1010, 7 );
			second.timer_ticks( 2010, 7 );
			if( !( first.start_tick( ) == 1003 && second.start_tick( ) == 2000 ) )
				return false;

			first.timer_ticks( 1010, -1 );
			if( !( first.start_tick( ) == 1003 ) )
				return false;

			first.timer_started( 1000 );

			return true;
		}

		// a player far off is moved alone; letting one go keeps the other's.
		bool moves_and_releases( replay_rig_t& rig, recorded_partner::Replay& first,
		                         recorded_partner::Replay& second ) {
			// // a player far from both runs.
			player_state_t strayed{ };
			strayed.m_known    = true;
			strayed.m_position = { 500.0f, 0.0f, 0.0f };
			if( !( first.follow( 1010, strayed ) == follow_t::none && rig.m_moved.size( ) == 1 &&
			       rig.m_moved[ 0 ] == 0 && second.follow( 2010, strayed ) == follow_t::none &&
			       rig.m_moved.size( ) == 2 && rig.m_moved[ 1 ] == 1 && first.jumps( ) == 1 && second.jumps( ) == 1 ) )
				return false;

			// // letting one go keeps the other.
			first.release( );
			if( !( !rig.m_source[ 0 ] && rig.m_source[ 1 ] && !first.started( ) && second.started( ) &&
			       first.ready( ) ) )
				return false;

			second.clear( );

			if( !( !rig.m_source[ 1 ] && !second.ready( ) && second.slot( ) == -1 ) )
				return false;

			return true;
		}

		// two replays drive two players at once, each from its own demo, clock and command source; moving or
		// letting go of one keeps the other's.
		bool test_replay_two_slots( ) {
			replay_rig_t           rig;
			const replay_sources_t sources = rig.sources( );

			// one demo, two runs, to its end: 60 ticks from the server's 540, 30
			// from 570.
			const std::string demo  = partner_demo( );
			const auto*       bytes = reinterpret_cast< const std::uint8_t* >( demo.data( ) );
			replay_demo_t     blue, orange;
			if( !( read_replay( bytes, demo.size( ), 0, 60 - demo_tail, blue ) &&
			       read_replay( bytes, demo.size( ), 1, 30 - demo_tail, orange ) && blue.m_run_start == 540 &&
			       orange.m_run_start == 570 && std::strcmp( blue.m_map, "mp_coop_doors" ) == 0 ) )
				return false;

			Replay first, second;
			first.set_sources( sources, "test" );
			second.set_sources( sources, "test" );
			blue.m_timer_start = blue.m_run_start;  // as if its timer was read
			first.use( blue, 0 );
			second.use( orange, 1 );
			if( !( first.start( 1000 ) && second.start( 2000 ) && rig.m_context[ 0 ] == &first &&
			       rig.m_context[ 1 ] == &second ) )
				return false;

			return drives_own_commands( rig ) && follows_timers( rig, first, second ) &&
			       moves_and_releases( rig, first, second );
		}

		// the run's own timer and crouch from its demo's packets.
		bool reads_runner_state( ) {
			// // packet states of a single-player and a coop run.
			const std::vector< demos::runner_state_t > single{ { 100, 4.0f / 60.0f, false, true },
			                                                   { 102, 6.0f / 60.0f, false, true },
			                                                   { 668, 572.0f / 60.0f, false, false } };
			const std::vector< demos::runner_state_t > coop{ { 112, 15.0f / 60.0f, false, true },
			                                                 { 300, 203.0f / 60.0f, false, true },
			                                                 { 322, 1.0f / 60.0f, true, true },
			                                                 { 323, -1.0f, true, false },
			                                                 { 1433, 1112.0f / 60.0f, false, false } };
			const float                                interval = default_interval_per_tick;

			// // the timer's first and last tick.
			if( !( demos::timer_start_tick( single, interval ) == 96 &&
			       demos::timer_start_tick( coop, interval ) == 321 && demos::timer_start_tick( { }, interval ) == -1 &&
			       demos::timer_start_tick( { { 10, -1.0f, false, false } }, interval ) == -1 &&
			       demos::timer_last_tick( coop ) == 1433 &&
			       demos::timer_last_tick( { { 10, 0.0f, false, false }, { 13, -1.0f, false, false } } ) == 10 &&
			       demos::timer_last_tick( { } ) == -1 ) )
				return false;

			// // the state at a tick, and the crouch window.
			if( !( demos::runner_at( coop, 111 ) == nullptr && demos::runner_at( coop, 322 )->m_ducked &&
			       demos::runner_at( coop, 400 )->m_tick == 323 && demos::runner_at( coop, 5000 )->m_tick == 1433 ) )
				return false;

			if( !( crouched_near( coop, 319 ) && crouched_near( coop, 900 ) && !crouched_near( coop, 318 ) &&
			       !crouched_near( coop, 1436 ) && !crouched_near( { }, 5 ) ) )
				return false;

			return true;
		}

		// the view: the packet's after the command, which has a portal's turn; between a guest's packets,
		// the command's own.
		bool reads_view( ) {
			// // commands turning 10 degrees a tick and one packet view.
			std::vector< demos::demo_usercmd_t > commands( 3 );

			for( std::int32_t index = 0; index < 3; ++index ) {
				commands[ static_cast< std::size_t >( index ) ].m_tick                 = 600 + index;
				commands[ static_cast< std::size_t >( index ) ].m_command.m_angles.m_y = 10.0f *
				                                                                         static_cast< float >( index );
			}

			std::vector< demos::demo_moment_t > moments( 1 );
			moments[ 0 ].m_tick   = 597;
			moments[ 0 ].m_angles = { -10.0f, 170.0f, 0.0f };
			vector_t view{ };

			// // the packet's view, else the command's.
			if( !( view_at( commands, moments, 4, 601, view ) && view.m_x == -10.0f && view.m_y == 170.0f ) )
				return false;

			if( !( view_at( commands, moments, 0, 602, view ) && view.m_y == 20.0f &&
			       view_at( commands, moments, 0, 900, view ) && view.m_y == 20.0f &&
			       !view_at( commands, moments, 0, 599, view ) ) )
				return false;

			// // how far two views are apart.
			if( !( view_apart( { 0.0f, 179.0f, 0.0f }, { 0.5f, -179.0f, 0.0f } ) == 2.0f &&
			       view_apart( { 3.0f, 10.0f, 0.0f }, { 0.0f, 10.0f, 0.0f } ) == 3.0f ) )
				return false;

			return true;
		}

		// the run's own timer and crouch from its demo's packets, and what its player saw at a tick.
		bool test_drive_run_state( ) {
			return reads_runner_state( ) && reads_view( );
		}

		// near its run it is placed; far off it is teleported; it is put beside the other player.
		bool places_near_and_far( recorded_partner::Replay& replay, replay_rig_t& rig ) {
			player_state_t player{ };
			player.m_known = true;

			player.m_position = { 9.5f, 0.0f, 0.0f };
			replay.follow( 1010, player );
			if( !( rig.m_placed.size( ) == 1 && rig.m_placed[ 0 ].m_x == 9.0f && rig.m_teleported.empty( ) ) )
				return false;

			// far off: a teleport, counted as a jump.
			player.m_position  = { 500.0f, 0.0f, 0.0f };
			const follow_t far = replay.follow( 1011, player );
			if( !( far == follow_t::none && rig.m_teleported.size( ) == 1 && rig.m_teleported[ 0 ].m_x == 9.0f &&
			       replay.jumps( ) == 1 ) )
				return false;

			// the other player where its run is: it is put beside them.
			player_state_t other{ };
			other.m_known    = true;
			other.m_position = { 10.0f, 4.0f, 0.0f };
			replay.set_watched( other );
			player.m_position = { 10.0f, 0.0f, 0.0f };
			replay.follow( 1012, player );
			if( !( rig.m_placed.size( ) == 2 && std::fabs( rig.m_placed[ 1 ].m_y + 28.05f ) < 0.001f &&
			       rig.m_placed[ 1 ].m_x == 9.0f ) )
				return false;

			replay.set_watched( player_state_t{ } );

			return true;
		}

		// our timer's start begins the timeline again; past the run's end it ends once.
		bool restarts_and_ends( recorded_partner::Replay& replay, replay_rig_t& rig ) {
			player_state_t player{ };
			player.m_known = true;

			replay.timer_started( 1005 );
			if( !( replay.start_tick( ) == 1005 && replay.player_tick( 1012 ) == 607 ) )
				return false;

			// past the run's last command it ends, once, and isn't placed.
			player.m_position = { 99.0f, 0.0f, 0.0f };
			if( !( replay.follow( 1105, player ) == follow_t::ended && rig.m_placed.size( ) == 2 ) )
				return false;

			if( !( replay.follow( 1106, player ) == follow_t::none && rig.m_placed.size( ) == 2 ) )
				return false;

			replay.release( );

			return true;
		}

		// a placement the game refuses stops it, and the problem is said once.
		bool stops_on_refusal( recorded_partner::Replay& replay, replay_rig_t& rig ) {
			player_state_t player{ };
			player.m_known = true;

			rig.m_refuse = true;
			replay.start( 2000 );
			player.m_position = { 10.0f, 0.0f, 0.0f };

			if( !( replay.follow( 2010, player ) == follow_t::failed && !replay.started( ) &&
			       rig.m_problems.size( ) == 1 && replay.follow( 2011, player ) == follow_t::none ) )
				return false;

			return true;
		}

		// placed playback: the partner is put where its run is each tick and clear of the other player; our
		// timer restarts the timeline, and a refused placement stops it, said once.
		bool test_partner_placed( ) {
			replay_demo_t    demo = straight_run( );
			replay_rig_t     rig;
			replay_sources_t sources = rig.sources( );
			sources.m_problem        = replay_rig_t::on_problem;

			Replay           unplaced;
			replay_sources_t without = sources;
			without.m_place          = nullptr;
			unplaced.set_sources( without, "test" );
			unplaced.set_exact( true );
			replay_demo_t copy = demo;
			unplaced.use( copy, 0 );
			if( !( !unplaced.start( 1000 ) && !unplaced.started( ) ) )
				return false;

			// Exact: a body (Adaptive) stops at the other player instead.
			Replay replay;
			replay.set_sources( sources, "test" );
			replay.set_exact( true );
			replay.use( demo, 0 );
			player_command_t command{ };
			if( !( replay.start( 1000 ) && rig.m_source[ 0 ] &&
			       rig.m_source[ 0 ]( rig.m_context[ 0 ], 1009, command ) ) )
				return false;

			return places_near_and_far( replay, rig ) && restarts_and_ends( replay, rig ) &&
			       stops_on_refusal( replay, rig );
		}

		// it is placed where the player's newest command left the run, and each frame the view is where
		// the client draws.
		bool places_and_draws( recorded_partner::Replay& replay, replay_rig_t& rig ) {
			player_command_t command{ };

			player_state_t player{ };
			player.m_known    = true;
			player.m_position = { 9.0f, 0.0f, -4.0f };
			replay.follow( 1010, player );
			player.m_position = { 11.0f, 0.0f, -2.0f };
			if( !( rig.m_source[ 0 ]( rig.m_context[ 0 ], 1011, command ) ) )
				return false;

			replay.follow( 1012, player );
			if( !( rig.m_placed.size( ) == 2 && std::fabs( rig.m_placed[ 0 ].m_x - 9.0f ) < 1e-4f &&
			       rig.m_placed[ 0 ].m_z == 0.0f && std::fabs( rig.m_placed[ 1 ].m_x - 11.0f ) < 1e-4f &&
			       replay.player_tick( 1012 ) == 611 ) )
				return false;

			// each frame the view where the client draws: a step behind the
			// player's newest command, plus the time since it came.
			const double first = replay.view( 1012, 0.5f / 60.0f );
			rig.m_source[ 0 ]( rig.m_context[ 0 ], 1013, command );
			const double second = replay.view( 1014, 0.5f / 60.0f );
			if( !( std::fabs( first - 610.5 ) < 1e-4 && std::fabs( second - 611.5 ) < 1e-4 &&
			       rig.m_views.size( ) == 2 && std::fabs( rig.m_views[ 0 ].m_y - 10.5f ) < 1e-3f &&
			       std::fabs( rig.m_views[ 1 ].m_y - 11.5f ) < 1e-3f ) )
				return false;

			return true;
		}

		// the drawn eye bobs once where the run went level; a step across a portal isn't counted.
		bool measures_motion( ) {
			std::vector< frame_sample_t > frames;

			for( int index = 0; index < 5; ++index ) {
				const float    x = static_cast< float >( index );
				frame_sample_t frame{
				    0.017f * x, 0, 0, 0.0, { x, 0.0f, index == 1 ? 67.0f : 64.0f }, { }, { }, { x, 0.0f, 0.0f }, { }, false, index == 4 };
				frames.push_back( frame );
			}

			const motion_t motion = compare_motion( frames.data( ), frames.size( ) );

			if( !( motion.m_steps == 3 && motion.m_up_most == 3.0f &&
			       std::fabs( motion.m_up - std::sqrt( 6.0f ) ) < 1e-4f && motion.m_across == 0.0f &&
			       motion.m_turn == 0.0f && motion.m_hitches == 2 ) )
				return false;

			return true;
		}

		// what keeps a driven view steady: it is placed against the newest command, the view goes between the
		// run's ticks, and the drawn motion is measured against the run's.
		bool test_drive_motion( ) {
			// // between two ticks, and the tick the client draws.
			const vector_t half = view_between( { 0.0f, 170.0f, 0.0f }, { 10.0f, -170.0f, 0.0f }, 0.5f );
			if( !( half.m_x == 5.0f && half.m_y == 180.0f ) )
				return false;

			if( !( drawn_tick( 100, 2, 0.0f ) == 98.0 &&
			       std::fabs( drawn_tick( 100, 2, 0.5f / 60.0f ) - 98.5 ) < 1e-4 &&
			       drawn_tick( 100, 2, 1.0f ) == 100.0 ) )
				return false;

			// // a straight run, between its ticks.
			replay_demo_t demo = straight_run( );
			vector_t      view{ };
			path_t        path{ };
			if( !( view_at( demo.m_commands, demo.m_moments, 0, 610.25, view ) && view.m_y == 10.25f &&
			       path_at( demo.m_moments, 610.25, path ) && path.m_position.m_x == 10.25f ) )
				return false;

			// // started on a replay.
			replay_rig_t     rig;
			replay_sources_t sources = rig.sources( );
			sources.m_set_view       = replay_rig_t::set_view;

			Replay replay;
			replay.set_sources( sources, "test" );
			replay.use( demo, 0 );
			player_command_t command{ };
			if( !( replay.start( 1000 ) && rig.m_source[ 0 ] &&
			       rig.m_source[ 0 ]( rig.m_context[ 0 ], 1009, command ) ) )
				return false;

			return places_and_draws( replay, rig ) && measures_motion( );
		}

		// the run's yaw at a tick, -1 before it starts.
		float yaw_at( const recorded_partner::replay_demo_t& demo, double tick ) {
			vector_t view{ };

			return recorded_partner::view_at( demo.m_commands, demo.m_moments, 0, tick, view ) ? view.m_y : -1.0f;
		}

		// packets two ticks apart to 610, through a portal at 606, then one at 620; a command holds its packet's view.
		recorded_partner::replay_demo_t stepped_run( ) {
			replay_demo_t demo{ };

			for( std::int32_t tick = 600; tick < 630; ++tick ) {
				const std::int32_t packet = tick - tick % 2;
				demos::usercmd_t   command{ };
				command.m_angles = { 0.0f, static_cast< float >( packet - 600 ), 0.0f };
				demo.m_commands.push_back( { tick, 0, command } );
				const bool through = tick >= 606;  // through a portal at 606

				if( tick % 2 == 0 && tick <= 610 ) {
					const vector_t place{ static_cast< float >( tick - 600 ) + ( through ? 1000.0f : 0.0f ), 0.0f,
					                      0.0f };
					const vector_t angles{
					    0.0f, through ? 90.0f + static_cast< float >( tick - 606 ) : static_cast< float >( tick - 600 ),
					    0.0f };
					demo.m_moments.push_back( { tick, place, { 60.0f, 0.0f, 0.0f }, angles, 0, 0, tick } );
				}
			}

			demo.m_moments.push_back(
			    { 620, { 1020.0f, 0.0f, 0.0f }, { 60.0f, 0.0f, 0.0f }, { 0.0f, 104.0f, 0.0f }, 0, 0, 620 } );

			return demo;
		}

		// a drawn view standing still while the run turns on is a hold; standing still at the end, or
		// while the run's view does too, isn't.
		bool counts_holds( ) {
			const float                   yaws[]{ 0.0f, 1.0f, 2.0f, 2.0f, 2.0f, 2.0f, 3.0f, 4.0f, 4.0f, 4.0f };
			std::vector< frame_sample_t > frames, punched;

			for( std::size_t index = 0; index < std::size( yaws ); ++index ) {
				frame_sample_t frame{ };
				frame.m_time = 0.01f * static_cast< float >( index );
				frame.m_view = { 0.0f, yaws[ index ], 0.0f };
				punched.push_back( frame );
				frame.m_run_view = { 0.0f, static_cast< float >( index ), 0.0f };
				frames.push_back( frame );
			}

			const motion_t motion = compare_motion( frames.data( ), frames.size( ) );

			if( !( motion.m_holds == 1 && std::fabs( motion.m_held - 0.03f ) < 1e-4f &&
			       compare_motion( punched.data( ), punched.size( ) ).m_holds == 0 ) )
				return false;

			return true;
		}

		// packets two ticks apart with the older view held between them: the drawn view goes evenly from one
		// to the next, and a view standing still in a turn counts.
		bool test_drive_view_steps( ) {
			const replay_demo_t demo = stepped_run( );

			if( !( yaw_at( demo, 600.5 ) == 0.5f && yaw_at( demo, 601.0 ) == 1.0f && yaw_at( demo, 601.5 ) == 1.5f &&
			       yaw_at( demo, 602.0 ) == 2.0f ) )
				return false;

			if( !( yaw_at( demo, 604.0 ) == 4.0f && yaw_at( demo, 605.0 ) == 90.0f && yaw_at( demo, 606.0 ) == 90.0f &&
			       yaw_at( demo, 607.0 ) == 91.0f ) )
				return false;

			if( !( yaw_at( demo, 615.5 ) == 15.0f && yaw_at( demo, 616.5 ) == 16.0f ) )
				return false;

			if( !( yaw_at( demo, 599.0 ) == -1.0f ) )
				return false;

			return counts_holds( );
		}

		// a view checked against the run's shows how far apart in ticks and degrees they are.
		bool test_partner_view_check( ) {
			// // a run turning a degree a tick.
			replay_demo_t demo{ };

			for( std::int32_t tick = 600; tick < 700; ++tick ) {
				demos::usercmd_t command{ };
				command.m_angles = { 0.0f, static_cast< float >( tick - 600 ), 0.0f };
				demo.m_commands.push_back( { tick, 0, command } );
				demo.m_moments.push_back( { tick, { }, { }, command.m_angles, 0, 0, tick } );
			}

			demo.m_lag = 0;

			// // one view ahead of it and one standing still.
			view_check_t ahead{ }, still{ };

			for( std::int32_t tick = 610; tick < 690; ++tick ) {
				check_view( ahead, demo, { 1.0f, static_cast< float >( tick + 2 - 600 ), 0.0f },
				            static_cast< double >( tick ) );
				check_view( still, demo, { 0.0f, 0.0f, 0.0f }, static_cast< double >( tick ) );
			}

			// // how far apart each came out.
			const double samples = static_cast< double >( ahead.m_samples );
			if( !( ahead.m_samples == 80 && std::fabs( ahead.m_pitch / samples - 1.0 ) < 1e-6 &&
			       std::fabs( ahead.m_yaw / samples - 2.0 ) < 1e-6 &&
			       ahead.m_apart[ view_check_lags + 2 ] / samples == 1.0 && ahead.m_most == 2.0f ) )
				return false;

			if( !( still.m_samples == 80 && still.m_most == 89.0f && still.m_apart[ view_check_lags ] / 80.0 == 49.5 ) )
				return false;

			return true;
		}

		player_state_t nobody( void*, std::int32_t ) {
			return player_state_t{ };
		}

		std::int32_t partner_slot( void* context ) {
			return static_cast< partner_rig_t* >( context )->m_partner_slot;
		}

		// the drive starts on its map's level start, never on the recorded partner's player; off gives
		// the controls back.
		bool drives_on_level_start( Events& events, recorded_partner::TestDrive& drive, partner_rig_t& rig ) {
			// // another map's level start does nothing.
			game_state_t state{ };
			events.dispatch( frame_event_t{ 1, 0.016f, &state } );
			events.dispatch( level_start_event_t{ "mp_coop_laser_2", 500 } );
			if( !( drive.replay( 0 ).ready( ) && !drive.replay( 0 ).started( ) && rig.m_player < 0 ) )
				return false;

			// // its own starts the drive.
			events.dispatch( level_start_event_t{ "mp_coop_doors", 1000 } );
			player_command_t command{ };
			if( !( drive.replay( 0 ).started( ) && rig.m_player == 0 &&
			       rig.m_source( rig.m_source_context, 1005, command ) && command.m_angles.m_y == 545.0f ) )
				return false;

			// // never on the partner's player; off lets go.
			rig.m_partner_slot = 0;
			events.dispatch( level_start_event_t{ "mp_coop_doors", 2000 } );
			if( !( !drive.replay( 0 ).started( ) && rig.m_source == nullptr ) )
				return false;

			rig.m_partner_slot = 1;
			events.dispatch( level_start_event_t{ "mp_coop_doors", 3000 } );
			drive.stop( );
			if( !( rig.m_source == nullptr && !drive.replay( 0 ).ready( ) && same_run( 600, 640 ) &&
			       !same_run( 600, 700 ) ) )
				return false;

			return true;
		}

		// the test drive: a wrong player or file is refused, a demo starts on its map's level start and never
		// on the recorded partner's player, and off gives the controls back.
		bool test_test_drive( ) {
			// // an installed drive with a demo to read.
			TempFolder    folder{ "test_drive" };
			partner_rig_t rig;
			rig.m_path = folder.file( "blue.dem" );
			write_file( rig.m_path, partner_demo( ) );
			Events                            events;
			Config                            config;
			const recorded_partner::sources_t partner = rig.sources( events, config );
			test_drive_sources_t              sources{ };
			sources.m_events       = &events;
			sources.m_replay       = recorded_partner::replay_sources( partner );
			sources.m_player       = nobody;
			sources.m_partner_slot = partner_slot;

			TestDrive drive;

			if( !drive.install( sources ) )
				return false;

			// // a wrong player or file, then a good one.
			if( !( !drive.drive( 2, rig.m_path, 0 ) && !drive.drive( 0, folder.file( "none.dem" ), 0 ) ) )
				return false;

			if( !( drive.drive( 0, rig.m_path, 60 - recorded_partner::demo_tail ) ) )
				return false;

			for( int wait = 0; wait < 200 && !drive.replay( 0 ).done( ); ++wait )
				std::this_thread::sleep_for( std::chrono::milliseconds( 10 ) );

			if( !drives_on_level_start( events, drive, rig ) )
				return false;

			drive.remove( );

			return true;
		}

		// ---- a driven player who misses, or dies ---------------------------------------

		struct driven_t {
			player_state_t m_player;
			std::int64_t   m_life{ };
			bool           m_blocks{ };  // the partner waits for it to get out of its way
		};

		driven_t g_driven;

		std::int32_t blocked_partner( void* ) {
			return g_driven.m_blocks ? 560 : -1;
		}

		player_state_t driven_player( void*, std::int32_t slot ) {
			return slot == 0 ? g_driven.m_player : player_state_t{ };
		}

		bool driven_field( void*, std::int32_t, const char* field, std::int64_t& value ) {
			value = g_driven.m_life;
			return std::strcmp( field, "m_lifeState" ) == 0;
		}

		// blue driven from our 1000 on, the run's 540, standing where it is told.
		struct driven_rig_t {
			TempFolder    m_folder{ "test_drive_miss" };
			partner_rig_t m_rig;
			Events        m_events;
			Config        m_config;
			TestDrive     m_drive;
			std::int32_t  m_now{ 999 };

			// with a body it goes back in its run when it has to, and may stand in the partner's way.
			bool begins( bool has_body = false, bool in_way = false ) {
				g_driven                     = { };
				g_driven.m_player.m_known    = true;
				g_driven.m_player.m_position = { 40.0f, 0.0f, 0.0f };
				m_rig.m_path                 = m_folder.file( "blue.dem" );
				write_file( m_rig.m_path, partner_demo( ) );

				test_drive_sources_t sources{ };
				sources.m_events         = &m_events;
				sources.m_replay         = replay_sources( m_rig.sources( m_events, m_config ) );
				sources.m_replay.m_field = driven_field;
				sources.m_player         = driven_player;
				sources.m_partner_slot   = partner_slot;

				sources.m_partner_blocked = blocked_partner;

				if( !m_drive.install( sources ) )
					return false;

				m_drive.adapt( has_body );
				m_drive.recover( has_body );
				m_drive.stand_in_way( in_way );

				if( !m_drive.drive( 0, m_rig.m_path, 60 - demo_tail ) )
					return false;

				for( int wait = 0; wait < 200 && !m_drive.replay( 0 ).done( ); ++wait )
					std::this_thread::sleep_for( std::chrono::milliseconds( 10 ) );

				m_events.dispatch( level_start_event_t{ "mp_coop_doors", 1000 } );

				return m_drive.replay( 0 ).started( );
			}

			void play( std::int32_t ticks ) {
				game_state_t state{ };

				for( std::int32_t count = 0; count < ticks; ++count ) {
					state.m_tick = ++m_now;
					m_events.dispatch( frame_event_t{ 1, 0.016f, &state } );
				}
			}

			double track( ) const {
				return m_drive.replay( 0 ).track( );
			}
		};

		// let fall on its tick, it lies where it landed, and then stands on its run before going on, once.
		bool test_drive_miss( ) {
			driven_rig_t rig;

			if( !rig.begins( ) || rig.m_drive.miss( 0, 10, 20 ) || rig.m_drive.miss( 2, 20, 10 ) ||
			    !rig.m_drive.miss( 0, 20, 5 ) )
				return false;

			rig.play( 60 );
			const bool falls             = rig.m_drive.replay( 0 ).fell( ) != body_reason_t::none && rig.track( ) == 560.0;
			g_driven.m_player.m_grounded = true;
			rig.play( lie_ticks );
			const bool lies = rig.m_drive.replay( 0 ).fell( ) != body_reason_t::none;
			rig.play( 5 );
			const bool stands = rig.m_drive.replay( 0 ).fell( ) == body_reason_t::none && rig.track( ) == 545.0;
			rig.play( stand_ticks - 10 );
			const bool still = rig.track( ) == 545.0;
			rig.play( 45 );
			const bool on = rig.track( ) > 565.0 && rig.m_drive.replay( 0 ).fell( ) == body_reason_t::none;

			// its next try has no miss, so it stands nowhere.
			g_driven.m_player.m_grounded = false;
			rig.m_events.dispatch( level_start_event_t{ "mp_coop_doors", rig.m_now + 1 } );
			rig.play( 30 );
			const bool next = rig.track( ) > 565.0;

			if( !( falls && lies && stands && still && on && next ) )
				std::printf( "    drive miss: falls %d lies %d stands %d still %d on %d next %d, track %.1f\n", falls, lies,
				             stands, still, on, next, rig.track( ) );

			return falls && lies && stands && still && on && next;
		}

		// one who returns to something earlier stands first, and then does more of its run again, once.
		bool test_drive_miss_further( ) {
			driven_rig_t rig;

			if( !rig.begins( ) || rig.m_drive.miss( 0, 20, 10, 15 ) || !rig.m_drive.miss( 0, 20, 10, 5 ) )
				return false;

			rig.play( 60 );
			g_driven.m_player.m_grounded = true;
			rig.play( lie_ticks + stand_ticks - 5 );
			const bool stands = rig.track( ) == 550.0;
			double     least  = rig.track( );

			for( std::int32_t count = 0; count < 20; ++count ) {
				rig.play( 1 );
				least = std::min( least, rig.track( ) );
			}

			rig.play( 20 );
			const bool on = rig.track( ) > 560.0;

			if( !( stands && least == 545.0 && on ) )
				std::printf( "    drive miss further: stands %d least %.1f track %.1f\n", stands, least, rig.track( ) );

			return stands && least == 545.0 && on;
		}

		// a dead one isn't followed, and goes on from where its run was at its respawn.
		bool test_drive_dead( ) {
			driven_rig_t rig;

			if( !rig.begins( ) )
				return false;

			rig.play( 30 );
			const double at     = rig.track( );
			const auto   placed = rig.m_rig.m_placed.size( );
			g_driven.m_life     = 2;
			rig.play( 50 );
			const bool waits             = rig.track( ) == at && rig.m_rig.m_placed.size( ) == placed;
			g_driven.m_life              = 0;
			g_driven.m_player.m_grounded = true;
			rig.play( 5 );
			const bool back = rig.track( ) == 540.0;
			rig.play( stand_ticks + 20 );

			// the first tick on the floor near there, not in the air; from a tube far over it the one nearest under that.
			replay_demo_t demo = straight_run( );
			demo.m_on_ground.assign( 700, true );
			std::fill( demo.m_on_ground.begin( ), demo.m_on_ground.begin( ) + 610, false );
			const bool near_it = tick_near( demo, { 0.0f, 0.0f, 0.0f } ) == 610 &&
			                     tick_near( demo, { 50.0f, 0.0f, 500.0f } ) == 650;

			if( !( waits && back && near_it && rig.track( ) > 550.0 ) )
				std::printf( "    drive dead: waits %d back %d near %d, track %.1f\n", waits, back, near_it, rig.track( ) );

			return waits && back && near_it && rig.track( ) > 550.0;
		}

		// one whose run died there too goes on from the run's respawn, though that is where its run began, and not from
		// there for any other death.
		bool test_drive_run_death( ) {
			replay_demo_t demo = straight_run( );
			demo.m_deaths      = { 640 };

			for( demos::demo_moment_t& moment : demo.m_moments ) {
				if( moment.m_tick >= 660 )
					moment.m_position.m_x -= 660.0f;
			}

			const bool finds = run_respawn( demo, 634 ) == 660 && run_respawn( demo, 645 ) == 660;
			const bool other = run_respawn( demo, 620 ) == -1 && run_respawn( demo, 660 ) == -1 &&
			                   run_respawn( straight_run( ), 640 ) == -1;

			// it may be put on its run ahead of where it is, but not past its end.
			replay_rig_t rig;
			Replay       replay;
			replay.set_sources( rig.sources( ), "test" );
			replay.set_exact( true );
			replay.use( demo, 0 );
			replay.start( 1000 );

			player_state_t player{ };
			player.m_known = true;
			replay.follow( 1040, player );
			const bool past = replay.put_back( 700 );
			const bool puts = replay.put_back( 660 );
			replay.follow( 1041, player );
			const bool there = replay.track( ) == 660.0;
			replay.follow( 1042, player );
			const bool on = replay.track( ) == 661.0;

			if( !( finds && other && !past && puts && there && on ) )
				std::printf( "    drive run death: finds %d other %d past %d puts %d there %d on %d\n", finds, other, past,
				             puts, there, on );

			return finds && other && !past && puts && there && on;
		}

		// the partner waits for it to go: it makes room, unless it is to stand in its way.
		bool test_drive_in_way( ) {
			for( const bool in_way : { false, true } ) {
				driven_rig_t rig;

				if( !rig.begins( true, in_way ) )
					return false;

				rig.play( 30 );
				const double before = rig.track( );
				g_driven.m_blocks   = true;
				rig.play( 5 );

				if( ( rig.track( ) > before ) != in_way ) {
					std::printf( "    drive in way: %d, track %.1f, then %.1f\n", in_way, before, rig.track( ) );
					return false;
				}
			}

			return true;
		}

		// it runs along x, a unit a tick, to where the partner stands.
		bool test_drive_out_of_way( ) {
			replay_demo_t demo = straight_run( );
			demo.m_on_ground.assign( 700, true );
			std::fill( demo.m_on_ground.begin( ) + 620, demo.m_on_ground.begin( ) + 630, false );

			const vector_t in_way = place_at( demo, 690 );
			for( std::int32_t tick = 600; tick < 700; ++tick )
				demo.m_runner_moments.push_back( { tick, in_way, { }, false } );

			// back to the last place on the floor that is clear of it, and never into the air. it may stay in one.
			const std::int32_t clear = out_of_way( demo, 690, 610 );
			const bool         stays = out_of_way( demo, 610, 610 ) == 610;

			if( clear != 619 || !stays )
				std::printf( "    drive out of way: clear %d stays %d\n", clear, stays );

			return clear == 619 && stays;
		}

		constexpr test_t tests[]{
		    { "practice test drive in way", test_drive_in_way },
		    { "practice test drive out of way", test_drive_out_of_way },
		    { "practice replay two slots", test_replay_two_slots },
		    { "practice replay own velocity", test_replay_own_velocity },
		    { "practice replay jump counts", test_replay_jump_counts },
		    { "practice replay late crouch", test_replay_late_crouch },
		    { "practice replay stands in air", test_replay_stands_in_air },
		    { "practice replay waits crouching", test_replay_waits_crouching },
		    { "practice test drive", test_test_drive },
		    { "practice test drive miss", test_drive_miss },
		    { "practice test drive miss further", test_drive_miss_further },
		    { "practice test drive dead", test_drive_dead },
		    { "practice test drive run death", test_drive_run_death },
		    { "practice test drive run state", test_drive_run_state },
		    { "practice test drive motion", test_drive_motion },
		    { "practice recorded partner placed", test_partner_placed },
		    { "practice test drive view steps", test_drive_view_steps },
		    { "practice recorded partner view check", test_partner_view_check },
		    { "practice recorded partner practice view", test_recorded_partner_practice_view },
		};
	}

	// partner drive tests go here, in this file only.
	const add_tests_t add{ tests };
}
