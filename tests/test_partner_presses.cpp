#include "demo_files/demo_entities.h"
#include "demo_files/demo_gates.h"
#include "demo_files/demo_presses.h"
#include "partner_gates_support.h"
#include "recorded_partner/falls.h"
#include "recorded_partner/press_ticks.h"
#include "recorded_partner/replay.h"
#include "tests.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace p2sr::tests {
	namespace {
		using recorded_partner::apart;
		using recorded_partner::outcome_kind_t;
		using recorded_partner::outcomes_from;
		using recorded_partner::partner_outcome_t;
		using recorded_partner::portal_owner;
		using recorded_partner::take_presses;
		using recorded_partner::turn_views;
		using ticks_t = std::vector< std::int32_t >;

		void print_ticks( const char* what, const std::vector< std::int32_t >& ticks ) {
			std::printf( "    %s:", what );

			for( const std::int32_t tick : ticks )
				std::printf( " %d", tick );

			std::printf( "\n" );
		}

		// a client's clock that went back: every tick has an older command with no
		// key down, which isn't the one played.
		void double_ticks( std::vector< demos::demo_usercmd_t >& commands ) {
			std::vector< demos::demo_usercmd_t > both;

			for( const demos::demo_usercmd_t& command : commands ) {
				demos::demo_usercmd_t older = command;
				older.m_command.m_number -= 1000;
				older.m_command.m_buttons = 0;
				both.push_back( older );
				both.push_back( command );
			}

			commands = both;
		}

		// a place on the path: its height and rise.
		struct path_place_t {
			float m_z;
			float m_rise;
		};

		// a guest's run around the first packet off the ground, at off.
		struct jump_case_t {
			std::int32_t                          m_off;
			std::initializer_list< path_place_t > m_places;   // from the tick five before off on
			std::initializer_list< std::int32_t > m_pressed;  // the ticks its jump key was down on
			bool                                  m_jumped;
			std::int32_t                          m_from;            // the commands the server had by the packet before
			std::int32_t                          m_to;              // and by the one after
			std::int32_t                          m_hole{ 700 };     // its client's clock skipped the ticks after it
			bool                                  m_twice{ false };  // its client's clock went back
		};

		// the ticks jump is down on once the presses are timed.
		ticks_t jump_ticks_of( const jump_case_t& one ) {
			replay_demo_t demo = walking_run( );
			std::int32_t  tick = 0;

			for( demos::demo_usercmd_t& command : demo.m_commands ) {
				const bool pressed = std::find( one.m_pressed.begin( ), one.m_pressed.end( ), command.m_tick ) !=
				                     one.m_pressed.end( );
				command.m_command.m_number  = command.m_tick;
				command.m_command.m_buttons = pressed ? sdk::IN_JUMP : 0u;
			}

			for( const path_place_t& place : one.m_places ) {
				demos::demo_moment_t& moment =
				    demo.m_moments[ static_cast< std::size_t >( one.m_off - 5 + tick++ - 600 ) ];
				moment.m_position.m_z = place.m_z;
				moment.m_velocity.m_z = place.m_rise;
			}

			// the server's packets around off.
			const std::int32_t off = one.m_off;
			demo.m_packets         = { { 0, off - 3, one.m_from }, { 0, off + 2, one.m_to } };
			demo.m_runner_states   = { { off - 3, -1.0f, false, true }, { off + 2, -1.0f, false, false, one.m_jumped } };
			demos::robot_track_t track{ };
			track.m_grounds = { { off - 20, -1 }, { off - 4, 0 }, { off, -1 } };

			const auto skipped = [ & ]( const demos::demo_usercmd_t& command ) {
				return command.m_tick > one.m_hole && command.m_tick <= off + 2;
			};

			demo.m_commands.erase( std::remove_if( demo.m_commands.begin( ), demo.m_commands.end( ), skipped ),
			                       demo.m_commands.end( ) );

			if( one.m_twice )
				double_ticks( demo.m_commands );

			time_presses( demo, track );
			ticks_t down;

			for( const demos::demo_usercmd_t& command : demo.m_commands ) {
				if( ( command.m_command.m_buttons & sdk::IN_JUMP ) != 0 &&
				    demos::usercmd_at( demo.m_commands, command.m_tick ) == &command )
					down.push_back( command.m_tick );
			}

			return down;
		}

		// a guest's jumps on the ticks its robot took off on: Vertical Flings'
		// orange, on the floor in the run's packets up to 634 and 585, off it
		// from 635 and 586.
		bool test_jump_ticks( ) {
			// pressed at 632 while its path still lands: on 634, where it took off.
			const std::initializer_list< path_place_t > landing{
			    { -186.4f, -91.0f },
			    { -188.9f, -32.0f },
			    { -191.5f, 27.0f },
			    { -192.0f, 86.0f },
			    { -188.5f, 131.0f },
			    { -182.8f, 175.0f },
			};
			const ticks_t late = jump_ticks_of( { 635, landing, { 632, 633, 635 }, true, 631, 635 } );
			const ticks_t fell = jump_ticks_of( { 635, landing, { 632, 633, 635 }, false, 631, 635 } );

			// a press the server had before the first packet didn't make it.
			const ticks_t old = jump_ticks_of( { 635, landing, { 630 }, true, 631, 635 } );

			// its path rises before the robot did (586), or after it (Multifling's
			// 1146): the first tick off the floor. two units over it are still on
			// it (Laser Crusher's 818).
			const ticks_t early = jump_ticks_of( { 686,
			                                       { { -192.0f, 37.0f },
			                                         { -192.0f, 56.0f },
			                                         { -192.0f, 74.0f },
			                                         { -188.7f, 122.0f },
			                                         { -184.6f, 170.0f } },
			                                       { 684, 686 },
			                                       true,
			                                       680,
			                                       686 } );
			const ticks_t flat  = jump_ticks_of( { 646,
			                                       { { 64.0f, 0.0f },
			                                         { 64.0f, 0.0f },
			                                         { 64.0f, 0.0f },
			                                         { 64.0f, 0.0f },
			                                         { 64.0f, 0.0f },
			                                         { 64.0f, 0.0f },
			                                         { 66.2f, 66.0f } },
			                                       { 643, 644 },
			                                       true,
			                                       641,
			                                       647 } );
			const ticks_t near  = jump_ticks_of( { 618,
			                                       { { 0.0f, 13.0f },
			                                         { 0.0f, 25.0f },
			                                         { 0.0f, 38.0f },
			                                         { 0.7f, 83.0f },
			                                         { 1.7f, 128.0f },
			                                         { 3.8f, 173.0f } },
			                                       { 617, 618, 620 },
			                                       true,
			                                       616,
			                                       619 } );

			// no command of its own there (Separation's 449): one more is made.
			const ticks_t hole  = jump_ticks_of( { 635, landing, { 632, 633, 635 }, true, 631, 633, 633 } );
			const ticks_t twice = jump_ticks_of( { 635, landing, { 632, 633, 635 }, true, 631, 635, 700, true } );

			const bool same = hole == ticks_t{ 634 } && twice == ticks_t{ 634, 635 } && late == ticks_t{ 634, 635 } &&
			                  fell == ticks_t{ 632, 633, 635 } && old == ticks_t{ 630 } &&
			                  early == ticks_t{ 684, 686 } && flat == ticks_t{ 647 } && near == ticks_t{ 618, 620 };
			if( !same ) {
				for( const ticks_t& got : { late, fell, old, early, flat, near, hole, twice } )
					print_ticks( "jump ticks", got );
			}

			return same;
		}

		// a key down in every command from the first tick to the second.
		struct keys_t {
			std::int32_t m_from;
			std::int32_t m_to;
		};

		// orange's commands numbered as their ticks with these keys down, the
		// packets, and its portals 2 that the given demo saw come up.
		replay_demo_t press_run( std::initializer_list< keys_t > keys, std::vector< demos::server_tick_t > packets,
		                         std::initializer_list< std::int32_t > portals, std::uint32_t button = sdk::IN_ATTACK2,
		                         std::uint8_t seen = demos::seen_by_blue ) {
			replay_demo_t demo = walking_run( );
			demo.m_robot       = robot_t::orange;
			demo.m_packets     = std::move( packets );

			for( demos::demo_usercmd_t& command : demo.m_commands ) {
				bool down = false;

				for( const keys_t& key : keys )
					down = down || ( command.m_tick >= key.m_from && command.m_tick <= key.m_to );

				command.m_command.m_number  = command.m_tick;
				command.m_command.m_buttons = down ? button : 0u;
			}

			for( const std::int32_t open : portals ) {
				gate_t gate{ };
				gate.m_kind   = gate_kind_t::portal;
				gate.m_owner  = portal_owner( robot_t::orange );
				gate.m_portal = 2;
				gate.m_open   = open;
				gate.m_seen   = seen;
				demo.m_gates.push_back( gate );
			}

			return demo;
		}

		// the ticks with a key down once the presses are timed.
		ticks_t timed_ticks( replay_demo_t demo ) {
			time_presses( demo, { } );
			ticks_t down;

			for( const demos::demo_usercmd_t& command : demo.m_commands ) {
				if( command.m_command.m_buttons != 0 )
					down.push_back( command.m_tick );
			}

			return down;
		}

		// says what was got and clears good when it isn't what's wanted.
		void check_ticks( bool& good, const char* what, const ticks_t& got, const ticks_t& wanted ) {
			if( got == wanted )
				return;

			good = false;
			std::printf( "    press ticks: %s:", what );

			for( const std::int32_t tick : got )
				std::printf( " %d", tick );

			std::printf( "\n" );
		}

		// the timed ticks, and the command on tick named alone naming what is used.
		void check_use( bool& good, const char* what, replay_demo_t demo, const ticks_t& wanted,
		                std::int32_t named_tick ) {
			check_ticks( good, what, timed_ticks( demo ), wanted );
			time_presses( demo, { } );

			for( const demos::demo_usercmd_t& command : demo.m_commands )
				good = good && ( command.m_command.m_used == 20 ) == ( command.m_tick == named_tick );
		}

		// presses had by their packet go on the tick before it.
		void check_early_presses( bool& good ) {
			// had by 647 (Fling Crushers' orange 560 on 559), with its view; also
			// where its client's clock skipped the tick, or went back over it.
			replay_demo_t early = press_run( { { 650, 651 } }, { { 0, 645, 640 }, { 0, 649, 655 } }, { 648 } );
			check_ticks( good, "early", timed_ticks( early ), { 647 } );
			replay_demo_t viewed = early;
			time_presses( viewed, { } );
			good = good && demos::usercmd_at( viewed.m_commands, 647 )->m_command.m_angles.m_y == 50.0f;

			replay_demo_t skipped = early;
			skipped.m_commands.erase( skipped.m_commands.begin( ) + 46, skipped.m_commands.begin( ) + 50 );
			check_ticks( good, "skipped", timed_ticks( skipped ), { 647 } );
			replay_demo_t twice = early;
			double_ticks( twice.m_commands );
			check_ticks( good, "twice", timed_ticks( twice ), { 647 } );

			// a press on a command that no tick plays.
			for( demos::demo_usercmd_t& command : early.m_commands )
				command.m_command.m_number += 100;

			demos::demo_usercmd_t older = early.m_commands[ 50 ];
			older.m_command.m_number    = 650;

			for( demos::demo_usercmd_t& command : early.m_commands )
				command.m_command.m_buttons = 0;

			early.m_commands.insert( early.m_commands.begin( ) + 50, older );
			check_ticks( good, "unplayed", timed_ticks( early ), { 647 } );

			// without its portal in the host's demo no later than its packet shows.
			check_ticks( good, "untold",
			             timed_ticks( press_run( { { 650, 651 } }, { { 0, 645, 640 }, { 0, 649, 655 } }, { 648 },
			                                     sdk::IN_ATTACK2, demos::seen_by_orange ) ),
			             { 648 } );
		}

		// late presses, taps, held keys and stalls.
		void check_later_presses( bool& good ) {
			// had late: on 652 by its portal (Vertical Flings' orange 748), else as
			// far between its packets as its command.
			const std::vector< demos::server_tick_t > late{ { 0, 648, 646 }, { 0, 656, 650 } };
			check_ticks( good, "late", timed_ticks( press_run( { { 650, 650 } }, late, { 653 } ) ), { 652 } );
			check_ticks( good, "late, no portal", timed_ticks( press_run( { { 650, 650 } }, late, { } ) ), { 655 } );

			// quick taps stay taps (Paint Rat Maze's orange uses from 1066 on), and a
			// portal is one's only.
			const std::vector< demos::server_tick_t > steady{ { 0, 641, 640 }, { 0, 662, 660 } };
			check_ticks( good, "taps",
			             timed_ticks( press_run( { { 646, 646 }, { 648, 648 }, { 650, 650 } }, steady, { } ) ),
			             { 647, 649, 651 } );
			check_ticks( good, "two taps", timed_ticks( press_run( { { 646, 646 }, { 648, 649 } }, steady, { 647 } ) ),
			             { 646, 649, 650 } );

			// held, the gun fires again for a second portal (Lasers' orange 670).
			check_ticks( good, "held",
			             timed_ticks( press_run( { { 645, 658 } },
			                                     { { 0, 641, 640 }, { 0, 648, 647 }, { 0, 662, 660 } }, { 656 } ) ),
			             { 645, 655, 656, 657, 658, 659 } );

			// two portals in one gap of a stalled connection: each press its own.
			check_ticks( good, "stall",
			             timed_ticks( press_run( { { 645, 645 }, { 668, 668 } }, { { 0, 640, 640 }, { 0, 690, 684 } },
			                                     { 662, 686 } ) ),
			             { 661, 685 } );

			// a key down in the first command isn't a press to move.
			check_ticks( good, "down before",
			             timed_ticks( press_run( { { 600, 604 } }, { { 0, 599, 590 }, { 0, 640, 620 } }, { } ) ),
			             { 600, 601, 602, 603, 604 } );
		}

		// the run's use of entity 20 seen as a button going down at 651.
		demos::press_change_t used_button( ) {
			demos::press_change_t button{ };
			button.m_tick   = 651;
			button.m_entity = 20;
			button.m_kind   = demos::press_kind_t::use;
			button.m_down   = true;

			return button;
		}

		partner_outcome_t used_outcome( ) {
			partner_outcome_t pressed{ };
			pressed.m_kind   = outcome_kind_t::use;
			pressed.m_tick   = 651;
			pressed.m_entity = 20;

			return pressed;
		}

		// what a use is of can be in a later command (Catapult Catch's orange at
		// 565), and comes on its own tick: as far between the packets, else the
		// tick before the host's demo has the button down.
		void check_named_uses( bool& good ) {
			const std::vector< demos::server_tick_t > late{ { 0, 648, 646 }, { 0, 656, 650 } };
			const std::vector< demos::server_tick_t > steady{ { 0, 641, 640 }, { 0, 662, 660 } };
			replay_demo_t                             use = press_run( { { 650, 652 } }, late, { }, sdk::IN_USE );
			use.m_commands[ 52 ].m_command.m_used         = 20;

			use.m_packets = steady;
			check_use( good, "use", use, { 651, 652, 653 }, 653 );
			const demos::press_change_t button = used_button( );
			take_presses( use, { button } );
			use.m_outcomes = { used_outcome( ) };

			// the press is nearer: the name can come after the use (Tbeam Drill's blue at 782).
			check_use( good, "use of a button", use, { 650, 651, 652 }, 652 );
			replay_demo_t held              = use;
			held.m_host_presses[ 0 ].m_tick = 654;
			held.m_outcomes[ 0 ].m_tick     = 654;
			check_use( good, "use while held", held, { 651, 652, 653 }, 653 );
			use.m_commands[ 50 ].m_command.m_used = 20;
			use.m_commands[ 52 ].m_command.m_used = 0;
			check_use( good, "use on the press", use, { 650, 651, 652 }, 650 );

			// a button the guest saw go down on its packet's tick.
			demos::press_change_t seen = button;
			seen.m_tick                = 662;
			use.m_presses              = { seen };
			take_presses( use, { button } );
			good = good && use.m_presses[ 0 ].m_tick == 651;
		}

		// more uses: again, unnamed, and of things that aren't buttons.
		void check_other_uses( bool& good ) {
			const std::vector< demos::server_tick_t > steady{ { 0, 641, 640 }, { 0, 662, 660 } };
			const demos::press_change_t               button  = used_button( );
			partner_outcome_t                         pressed = used_outcome( );

			// pressed again right after what the first press uses came.
			replay_demo_t again = press_run( { { 650, 652 }, { 654, 655 } }, steady, { }, sdk::IN_USE );

			again.m_commands[ 52 ].m_command.m_used = 20;
			take_presses( again, { button } );
			again.m_host_presses[ 0 ].m_tick = pressed.m_tick = 655;
			again.m_outcomes                                  = { pressed };
			check_use( good, "use, then a press", again, { 651, 652, 653, 654, 656 }, 654 );

			// a button that no command names, in the packets of one that is named.
			replay_demo_t other = press_run( { { 649, 649 }, { 652, 652 } }, steady, { }, sdk::IN_USE );

			other.m_commands[ 49 ].m_command.m_used = 20;
			demos::press_change_t unnamed           = button;
			unnamed.m_tick                          = 655;
			unnamed.m_entity                        = 45;
			take_presses( other, { button, unnamed } );
			pressed.m_tick          = 651;
			partner_outcome_t apart = pressed;
			apart.m_tick            = 655;
			apart.m_entity          = 45;
			other.m_outcomes        = { pressed, apart };
			check_use( good, "use of two", other, { 650, 654 }, 650 );

			// a lever.
			replay_demo_t lever                     = press_run( { { 650, 650 } }, steady, { }, sdk::IN_USE );
			lever.m_commands[ 50 ].m_command.m_used = 20;
			gate_t moved{ };
			moved.m_kind   = gate_kind_t::mover;
			moved.m_open   = 654;
			moved.m_entity = 20;
			moved.m_seen   = demos::seen_by_blue;
			lever.m_gates  = { moved };
			check_use( good, "lever", lever, { 653 }, 653 );
		}

		// cubes picked up and dropped, and a guest's use ahead of its packet.
		void check_taken_uses( bool& good ) {
			const std::vector< demos::server_tick_t > steady{ { 0, 641, 640 }, { 0, 662, 660 } };

			// a cube picked up and dropped, which no command names.
			replay_demo_t  cube = press_run( { { 648, 649 }, { 656, 656 } }, steady, { }, sdk::IN_USE );
			demos::taken_t taken{ };
			taken.m_entity    = 20;
			taken.m_tick      = 648;
			taken.m_dropped   = 660;
			cube.m_host_taken = { taken };
			check_use( good, "cube", cube, { 647, 648, 659 }, -1 );

			// picked up without a press just before the press that drops it (Industrial Fan's orange at 1469).
			replay_demo_t drop                     = press_run( { { 656, 656 } }, steady, { }, sdk::IN_USE );
			drop.m_commands[ 56 ].m_command.m_used = 20;
			drop.m_host_taken                      = { taken };
			drop.m_host_taken[ 0 ].m_tick          = 652;
			drop.m_host_taken[ 0 ].m_dropped       = 658;
			check_use( good, "drop", drop, { 657 }, 657 );

			// a guest's use on a tick of its own after the packet that already had it.
			replay_demo_t ahead             = press_run( { { 650, 650 } }, { { 0, 645, 640 }, { 0, 649, 655 } }, { }, sdk::IN_USE );
			ahead.m_presses                 = { used_button( ) };
			ahead.m_presses[ 0 ].m_tick     = 648;
			ahead.m_presses[ 0 ].m_position = { 50.0f, 0.0f, eye_height };
			ahead.m_run_start               = 600;
			std::vector< partner_outcome_t > made;
			outcomes_from( ahead, nullptr, made );

			if( made.size( ) != 1 || made[ 0 ].m_tick != 648 ) {
				good = false;
				std::printf( "    press ticks: ahead: %zu outcomes\n", made.size( ) );
			}
		}

		// a guest's presses go on the ticks its server ran them on.
		bool test_press_ticks( ) {
			bool good = true;
			check_early_presses( good );
			check_later_presses( good );
			check_named_uses( good );
			check_other_uses( good );
			check_taken_uses( good );

			if( !good )
				std::printf( "    press ticks: failed\n" );

			return good;
		}

		// a guest's run through a pair that turns it around: a packet every 3 ticks, before it at 649 and past it at 652.
		// its client's commands turn at 654; the packets have the turned view from 651 on.
		constexpr std::int32_t knows_at{ 654 };

		replay_demo_t turned_run( std::int32_t lag, bool trip, float turn ) {
			replay_demo_t demo = walking_run( );
			demo.m_lag         = lag;
			demo.m_moments.clear( );

			for( std::int32_t tick = 601; tick < 700; tick += 3 ) {
				const std::int32_t   seen = tick + lag;
				demos::demo_moment_t moment{ };
				moment.m_tick     = tick;
				moment.m_position = { static_cast< float >( tick < 650 ? tick : tick + 5000 ), 0.0f, 0.0f };
				moment.m_angles   = { 0.0f, seen < 651 ? 170.0f : 170.0f + turn, 0.0f };
				moment.m_portal   = trip && tick == 652;
				demo.m_moments.push_back( moment );
			}

			for( demos::demo_usercmd_t& command : demo.m_commands )
				command.m_command.m_angles = { 0.0f, command.m_tick < knows_at ? 170.0f : 170.0f + turn, 0.0f };

			return demo;
		}

		// the first tick whose command looks the way the pair turned it, once the views are turned.
		std::int32_t first_turned( replay_demo_t demo, float turn ) {
			turn_views( demo );

			for( const demos::demo_usercmd_t& command : demo.m_commands ) {
				if( std::fabs( std::remainder( command.m_command.m_angles.m_y - 170.0f - turn, 360.0f ) ) < 0.01f )
					return command.m_tick;
			}

			return -1;
		}

		// past a portal its commands have the turned view at once, as its server had it (Rat Maze's orange at 981, whose
		// cube would swing back). a turn of the player's own, a host's and a pair that hardly turns stay as they are.
		bool test_turned_views( ) {
			const std::int32_t guest  = first_turned( turned_run( 2, true, 180.0f ), 180.0f );
			const std::int32_t beside = first_turned( turned_run( 2, true, -90.0f ), -90.0f );
			const std::int32_t turns  = first_turned( turned_run( 2, false, 180.0f ), 180.0f );
			const std::int32_t host   = first_turned( turned_run( 0, true, 180.0f ), 180.0f );
			const std::int32_t hardly = first_turned( turned_run( 2, true, 20.0f ), 20.0f );

			const bool good = guest == 651 && beside == 651 && turns == knows_at && host == knows_at &&
			                  hardly == knows_at;

			if( !good )
				std::printf( "    turned views: guest %d, a quarter %d, without a trip %d, host %d, hardly %d\n", guest,
				             beside, turns, host, hardly );

			return good;
		}

		constexpr test_t tests[]{
		    { "partner jump ticks", test_jump_ticks },
		    { "partner press ticks", test_press_ticks },
		    { "partner turned views", test_turned_views },
		};
	}

	// partner press tests go here, in this file only.
	test_table_t partner_presses_tests( ) noexcept {
		return make_table( tests );
	}
}
