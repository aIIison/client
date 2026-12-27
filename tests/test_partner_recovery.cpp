#include "partner_gates_support.h"
#include "recorded_partner/outcomes.h"
#include "test_partner_run.h"
#include "test_support.h"
#include "tests.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

// a partner that goes back in its run (docs/recorded_partner.md, "Recoveries").
namespace p2sr::tests {
	namespace {
		using recorded_partner::clock_save_t;
		using recorded_partner::follow_t;
		using recorded_partner::outcome_kind_t;
		using recorded_partner::partner_drop_t;
		using recorded_partner::partner_held_t;
		using recorded_partner::partner_outcome_t;

		constexpr std::int32_t lever{ 9 };
		constexpr std::int32_t cube{ 33 };

		// ---- the run and its game -----------------------------------------------

		// the walking run holds a button of its for some ticks.
		void holds_button( replay_demo_t& demo, std::uint32_t button, std::int32_t from, std::int32_t ticks ) {
			for( demos::demo_usercmd_t& command : demo.m_commands ) {
				if( command.m_tick >= from && command.m_tick < from + ticks )
					command.m_command.m_buttons |= button;
			}
		}

		// it may go back, in a game with the two pairs of portals up, a lever at 9 and a cube at 33.
		struct back_rig_t : hold_rig_t {
			explicit back_rig_t( replay_demo_t demo ) : hold_rig_t( std::move( demo ), true ) {
				portal_world( *this, { 0.0f, 2000.0f, 0.0f }, { 1000.0f, 2000.0f, 0.0f }, true );
				m_entities[ lever ].m_class    = "prop_button";
				m_entities[ cube ].m_class     = "prop_weighted_cube";
				m_entities[ cube ].m_position  = { 5000.0f, 0.0f, 0.0f };
				m_entities[ cube ].m_weapon    = -1;
				m_entities[ lever ].m_position = { 40.0f, 0.0f, 0.0f };
				set( 1, "m_hAttachedObject", -1 );
				set( 2, "m_hAttachedObject", -1 );
				m_replay.set_recovers( true );
			}

			// plays from our server's first tick to its last; the run's ticks a button went out on.
			std::vector< std::int32_t > play( std::int32_t first, std::int32_t last, std::uint32_t button ) {
				std::vector< std::int32_t > pressed;

				for( std::int32_t tick = first; tick <= last; ++tick ) {
					const std::int32_t at = m_replay.run_tick( tick );

					if( ( command( tick ).m_buttons & button ) != 0 )
						pressed.push_back( at );

					follow( tick, tick );
				}

				return pressed;
			}

			// what was done for it since a number of lines, without what listens for it.
			std::size_t done_since( std::size_t from ) const {
				return static_cast< std::size_t >(
				    std::count_if( m_signals.begin( ) + static_cast< std::ptrdiff_t >( from ), m_signals.end( ),
				                   []( const std::string& line ) {
					                   return line != "ping" && line.find( "AddOutput" ) == std::string::npos;
				                   } ) );
			}

			// lines run since a number of them that have this text.
			std::size_t lines_with( const char* text, std::size_t from = 0 ) const {
				return static_cast< std::size_t >(
				    std::count_if( m_signals.begin( ) + static_cast< std::ptrdiff_t >( from ), m_signals.end( ),
				                   [ & ]( const std::string& line ) { return line.find( text ) != std::string::npos; } ) );
			}

			std::size_t pings( ) const {
				return static_cast< std::size_t >( std::count( m_signals.begin( ), m_signals.end( ), "ping" ) );
			}
		};

		using ticks_t = std::vector< std::int32_t >;

		bool expect( bool passed, const char* what ) {
			if( !passed )
				std::printf( "    recovery: %s\n", what );

			return passed;
		}

		bool expect_ticks( const ticks_t& got, const ticks_t& wanted, const char* what ) {
			if( got == wanted )
				return true;

			std::printf( "    recovery: %s: pressed at", what );

			for( const std::int32_t tick : got )
				std::printf( " %d", tick );

			std::printf( "\n" );
			return false;
		}

		// ---- going back ----------------------------------------------------------

		// off, and before it started, it plays as ever; nor does an Exact one go back.
		bool test_refuses( ) {
			hold_rig_t rig;
			rig.m_replay.start( 1000 );
			rig.follow( 1000, 1050 );
			const bool off = !rig.m_replay.go_back( 620 );
			rig.follow( 1051, 1051 );
			const bool on = rig.m_replay.track( ) == 651.0 && rig.m_replay.redo_until( ) < 0;

			back_rig_t early( walking_run( ) );
			const bool waits = !early.m_replay.go_back( 600 );
			early.m_replay.start( 1000 );
			early.follow( 1000, 1050 );
			const bool outside = !early.m_replay.go_back( 599 ) && !early.m_replay.go_back( 651 );

			back_rig_t exact( walking_run( ) );
			exact.m_replay.set_exact( true );
			exact.m_replay.start( 1000 );
			exact.follow( 1000, 1050 );
			const bool strict = !exact.m_replay.go_back( 620 );

			return expect( off && on, "goes back though it may not" ) && expect( waits, "goes back before its start" ) &&
			       expect( outside, "goes to a tick it hasn't played" ) && expect( strict, "goes back in Exact" );
		}

		// it stands on the target for the tick it goes back on, and its next command is the run's next one.
		bool test_goes_back( ) {
			replay_demo_t demo = walking_run( );
			demo.m_timer_start = 600;
			back_rig_t rig( demo );
			Replay&    replay = rig.m_replay;
			replay.hold( 605, 10 );
			replay.start( 1000 );
			rig.play( 1000, 1060, 0 );
			const std::int32_t start  = replay.start_tick( );
			const std::int32_t waited = replay.waited( );

			// asked for, it is done on the next server tick.
			const bool asked = replay.go_back( 620 ) && replay.track( ) == 650.0;
			rig.follow( 1061, 1061 );
			const bool there = replay.track( ) == 620.0 && rig.m_moved_to.m_x == 20.0f && replay.redo_until( ) >= 650;

			// older server ticks are asked for there too: still, and never a tick from before the target.
			bool still = true;

			for( std::int32_t tick = 1050; tick <= 1061; ++tick ) {
				const player_command_t made = rig.command( tick );
				still                       = still && made.m_angles.m_y == 20.0f && ( made.m_buttons & sdk::IN_JUMP ) == 0;
			}

			// then the run's next, one after the other, also when the timer says where the run is.
			bool plays = true;

			for( std::int32_t tick = 1062; tick <= 1090; ++tick ) {
				const player_command_t made = rig.command( tick );
				const float            into = static_cast< float >( tick - 1061 + 20 );
				plays                       = plays && made.m_angles.m_y == into && ( made.m_buttons & sdk::IN_JUMP ) != 0;

				replay.timer_ticks( tick, tick - start );
				rig.follow( tick, tick );
				plays = plays && replay.track( ) == 600.0 + static_cast< double >( into );
			}

			const bool kept = replay.start_tick( ) == start && waited == 10 && replay.waited( ) == waited;

			return expect( asked, "isn't asked to go back" ) && expect( there, "isn't at the target" ) &&
			       expect( still, "an older tick gets another command" ) && expect( plays, "doesn't play on" ) &&
			       expect( kept, "its start or its wait moved" );
		}

		// also after the run's end, which is said once.
		bool test_after_its_end( ) {
			back_rig_t     rig( walking_run( ) );
			std::int32_t   ends{ };
			player_state_t player{ };
			player.m_known = true;
			rig.m_replay.start( 1000 );

			for( std::int32_t tick = 1000; tick <= 1200; ++tick ) {
				if( tick == 1120 && !rig.m_replay.go_back( 680 ) )
					return expect( false, "doesn't go back after its end" );

				if( rig.m_replay.follow( tick, player ) == follow_t::ended )
					++ends;

				if( tick == 1130 && rig.m_replay.track( ) != 690.0 )
					return expect( false, "doesn't play on after its end" );
			}

			return expect( ends == 1, "its end isn't said once" );
		}

		// released in the air by a bridge in its way, it goes back onto its track and plays on.
		bool test_after_a_fall( ) {
			constexpr std::int32_t bridge{ 12 };
			replay_demo_t          demo = walking_run( );
			demo.m_on_ground.assign( 700, true );
			std::fill( demo.m_on_ground.begin( ) + 651, demo.m_on_ground.begin( ) + 680, false );
			demo.m_flights.push_back( { 650, 680, 0, 0 } );

			back_rig_t rig( demo );
			rig.m_entities[ bridge ].m_class = "projected_wall_entity";
			rig.m_loose.m_position           = { 60.0f, 0.0f, -900.0f };
			rig.m_replay.start( 1000 );
			rig.follow( 1000, 1059 );
			rig.m_in_way = bridge;
			rig.follow( 1060, 1070 );
			rig.m_in_way    = -1;
			const bool fell = rig.m_replay.fell( ) == body_reason_t::bridge && rig.m_replay.track( ) == 660.0;

			const bool asked = rig.m_replay.go_back( 640 );
			rig.follow( 1071, 1071 );
			const bool there = rig.m_replay.fell( ) == body_reason_t::none && rig.m_replay.track( ) == 640.0 &&
			                   rig.m_moved_to.m_x == 40.0f && rig.m_moved_to.m_z == 0.0f;
			const bool runs = rig.command( 1072 ).m_forward == 1.0f;
			rig.follow( 1072, 1120 );

			return expect( fell, "it doesn't fall" ) && expect( asked && there, "it stays where it fell" ) &&
			       expect( runs && rig.m_replay.track( ) == 689.0, "it doesn't play on after a fall" );
		}

		// ---- what is so already ---------------------------------------------------

		const vector_t first_place{ 0.0f, 500.0f, 0.0f };

		partner_outcome_t portal_at( std::int32_t tick, const vector_t& at ) {
			partner_outcome_t made = outcome( tick, outcome_kind_t::portal, "blue portal 1", -1, at );
			made.m_portal          = 1;

			return made;
		}

		// a shot at 620 whose portal is at 621, where portal_world has it.
		replay_demo_t shot_run( ) {
			replay_demo_t demo = walking_run( );
			holds_button( demo, sdk::IN_ATTACK, 620, 3 );
			demo.m_outcomes = { portal_at( 621, first_place ) };

			return demo;
		}

		// played to 640, back to a tick and to 640 again: the shots of the second time.
		ticks_t shots_again( std::int32_t back, bool placed, const vector_t& at, std::size_t& done ) {
			back_rig_t rig( shot_run( ) );
			rig.m_replay.start( 1000 );
			rig.play( 1000, 1040, 0 );
			rig.m_entities[ 22 ].m_placed   = placed;
			rig.m_entities[ 22 ].m_position = at;
			const std::size_t lines         = rig.m_signals.size( );
			rig.m_replay.go_back( back );
			const ticks_t pressed = rig.play( 1041, 1041 + 640 - back, sdk::IN_ATTACK );
			done                  = rig.done_since( lines );

			return pressed;
		}

		// a portal still up isn't shot again; one that is gone or elsewhere is, once.
		bool test_portal_again( ) {
			std::size_t   up{ }, gone{ }, moved{ }, held{ };
			const ticks_t shot{ 620, 621, 622 };
			const ticks_t again = shots_again( 610, true, first_place, up );
			const ticks_t anew  = shots_again( 610, false, first_place, gone );
			const ticks_t away  = shots_again( 610, true, { 0.0f, 900.0f, 0.0f }, moved );

			// back into the middle of a shot, that isn't made a second time.
			const ticks_t middle = shots_again( 621, true, { 0.0f, 900.0f, 0.0f }, held );

			return expect_ticks( again, { }, "a portal still up" ) && expect( up == 0, "a portal up is placed" ) &&
			       expect_ticks( anew, shot, "a portal gone" ) && expect( gone == 1, "a gone one isn't placed once" ) &&
			       expect_ticks( away, shot, "a portal elsewhere" ) && expect( moved == 1, "nor one elsewhere" ) &&
			       expect_ticks( middle, { }, "in the middle of a shot" ) && expect( held == 1, "nor one half shot" );
		}

		// orange's portal 1 stood right beside its own at 621 in the run.
		replay_demo_t beside_run( ) {
			replay_demo_t demo            = shot_run( );
			gate_t        gate            = named( "orange portal 1", gate_kind_t::portal );
			gate.m_position               = { 0.0f, 565.0f, 0.0f };
			gate.m_owner                  = 2;
			gate.m_portal                 = 1;
			gate.m_open                   = 605;
			demo.m_robot                  = robot_t::blue;
			demo.m_outcomes[ 0 ].m_angles = { };
			demo.m_gates.push_back( gate );

			return demo;
		}

		// the runner's portal is at theirs as ours lands at ours: is it put at the run's place?
		bool moved_beside( const vector_t& theirs, const vector_t& ours ) {
			back_rig_t rig( beside_run( ) );
			rig.m_replay.set_recovers( false );
			rig.m_entities[ 20 ].m_position = theirs;
			rig.m_replay.start( 1000 );
			rig.play( 1000, 1020, 0 );
			rig.m_entities[ 22 ].m_position = ours;
			rig.m_replay.portal( { 0, 0, ours, 1020 } );
			rig.play( 1021, 1026, 0 );

			return rig.lines_with( "NewLocation" ) == 1;
		}

		// it leaves the run's room only for a portal that is still to come, and never goes over one that is up: the
		// game pushed ours clear of that.
		bool test_portal_room_taken( ) {
			const bool late   = moved_beside( { 0.0f, 2000.0f, 0.0f }, { 0.0f, 504.5f, 0.0f } );
			const bool there  = moved_beside( { 0.0f, 570.0f, 0.0f }, { 0.0f, 505.0f, 0.0f } );
			const bool in_way = moved_beside( { 0.0f, 449.0f, 0.0f }, { 0.0f, 514.0f, 0.0f } );

			return expect( late, "it takes a late runner's room" ) &&
			       expect( !there, "it is moved though theirs is up" ) && expect( !in_way, "it goes over one of theirs" );
		}

		// shot a second time, it lands where the runner's stood beside it in the run, as theirs is gone: it goes to the
		// run's place, near as it is.
		bool test_portal_leaves_room( ) {
			constexpr vector_t over{ 0.0f, 504.5f, 0.0f };
			back_rig_t         rig( beside_run( ) );
			rig.m_replay.start( 1000 );
			rig.play( 1000, 1040, 0 );
			rig.m_entities[ 22 ].m_placed = false;
			const std::size_t lines       = rig.m_signals.size( );
			rig.m_replay.go_back( 610 );
			rig.play( 1041, 1051, 0 );

			rig.m_entities[ 22 ].m_placed   = true;
			rig.m_entities[ 22 ].m_position = over;
			rig.m_replay.portal( { 0, 0, over, 1051 } );
			rig.play( 1052, 1056, 0 );

			return expect( rig.lines_with( "NewLocation", lines ) == 1, "a second shot takes the runner's room" );
		}

		// with its portal buttons exchanged, the run's portal 1 is its 2.
		bool test_swapped_portal_again( ) {
			back_rig_t rig( shot_run( ) );
			rig.m_replay.set_swap_portals( true );
			rig.m_entities[ 22 ].m_position = { 0.0f, 900.0f, 0.0f };
			rig.m_entities[ 23 ].m_position = first_place;
			rig.m_replay.start( 1000 );
			rig.play( 1000, 1040, 0 );
			const std::size_t lines = rig.m_signals.size( );
			rig.m_replay.go_back( 610 );

			return expect_ticks( rig.play( 1041, 1071, sdk::IN_ATTACK2 ), { }, "an exchanged portal still up" ) &&
			       expect( rig.done_since( lines ) == 0, "an exchanged portal up is placed" );
		}

		// the shots of the second time, the runner going to where its portal 1 was: up elsewhere, or gone.
		ticks_t shots_at_runner( bool placed ) {
			const vector_t elsewhere{ 0.0f, 900.0f, 0.0f };
			back_rig_t     rig( shot_run( ) );
			rig.m_replay.start( 1000 );
			rig.play( 1000, 1030, 0 );
			rig.m_replay.portal( { 0, 0, elsewhere, 1030 } );
			rig.m_replay.portal( { 0, 1, { 1000.0f, 500.0f, 0.0f }, 1030 } );
			rig.play( 1031, 1040, 0 );

			for( const std::size_t portal : { 22u, 23u } )
				rig.m_entities[ portal ].m_placed = placed;

			rig.m_entities[ 22 ].m_position = elsewhere;
			rig.m_runner.m_position         = { 80.0f, 900.0f, -36.0f };
			rig.m_runner.m_velocity         = { -1200.0f, 0.0f, 0.0f };
			rig.m_replay.go_back( 610 );

			return rig.play( 1041, 1071, sdk::IN_ATTACK );
		}

		// a shot waits for the runner to be through a portal, but not one that is gone.
		bool test_gone_portal_waits( ) {
			const ticks_t up   = shots_at_runner( true );
			const ticks_t gone = shots_at_runner( false );

			return expect( !up.empty( ) && up.front( ) > 620, "a shot doesn't wait for the runner" ) &&
			       expect_ticks( gone, { 620, 621, 622 }, "a shot waits at a portal that is gone" );
		}

		// one portal placed three times from 610 on: each shot puts it where the run had it, and it ends at the third.
		bool test_portal_three_times( ) {
			const vector_t second{ 0.0f, 700.0f, 0.0f };
			replay_demo_t  demo = walking_run( );
			demo.m_outcomes     = { portal_at( 620, first_place ), portal_at( 630, second ), portal_at( 640, first_place ) };

			for( const std::int32_t tick : { 620, 630, 640 } )
				holds_button( demo, sdk::IN_ATTACK, tick, 1 );

			back_rig_t rig( demo );
			rig.m_replay.start( 1000 );
			rig.play( 1000, 1050, 0 );
			rig.m_replay.go_back( 610 );
			ticks_t shots;

			for( std::int32_t tick = 1051; tick <= 1091; ++tick ) {
				for( const std::int32_t shot : rig.play( tick, tick, sdk::IN_ATTACK ) ) {
					shots.push_back( shot );
					rig.m_entities[ 22 ].m_position = shot == 630 ? second : first_place;
				}
			}

			// it stands at the third place already, which is the first one's too.
			const bool ends = apart( rig.m_entities[ 22 ].m_position, first_place ) == 0.0f;

			return expect_ticks( shots, { 630, 640 }, "a portal placed three times" ) &&
			       expect( ends, "it isn't at its third place" );
		}

		// it uses the lever at 638, which is down in the run at 640.
		replay_demo_t lever_run( bool timed ) {
			replay_demo_t demo = walking_run( );
			holds_button( demo, sdk::IN_USE, 638, 2 );
			demo.m_outcomes = { outcome( 640, outcome_kind_t::use, "", lever ) };

			if( timed )
				demo.m_presses = { press( 640, true, "", lever ), press( 660, false, "", lever ) };

			return demo;
		}

		struct lever_t {
			ticks_t       m_pressed;
			std::size_t   m_done{ };
			std::uint32_t m_counted{ };
		};

		// played to 650, back to 620 and to 655, the lever's animation then being this.
		lever_t lever_again( bool timed, bool readable, std::int64_t animation ) {
			back_rig_t rig( lever_run( timed ) );
			rig.m_field = readable ? rig.m_field : nullptr;
			rig.m_replay.start( 1000 );
			rig.play( 1000, 1050, 0 );

			if( readable )
				rig.set( lever, "m_nSequence", animation );

			const std::size_t lines = rig.m_signals.size( );
			rig.m_replay.go_back( 620 );

			lever_t again{ };
			again.m_pressed = rig.play( 1051, 1086, sdk::IN_USE );
			again.m_done    = rig.done_since( lines );
			again.m_counted = rig.m_replay.outcomes_landed( ) + rig.m_replay.outcomes_delivered( );

			return again;
		}

		// a lever still down isn't used again, one that came up is, once. a timed one runs again whatever it is, and
		// one that can't be read stays as it is.
		bool test_lever_again( ) {
			const ticks_t used{ 638, 639 };
			const lever_t down   = lever_again( false, true, 1 );
			const lever_t up     = lever_again( false, true, 0 );
			const lever_t timed  = lever_again( true, true, 1 );
			const lever_t unread = lever_again( false, false, 0 );
			const bool    once   = down.m_counted == 1 && up.m_counted == 1 && timed.m_counted == 1 && unread.m_counted == 1;

			return expect_ticks( down.m_pressed, { }, "a lever down" ) && expect( down.m_done == 0, "it is used for it" ) &&
			       expect_ticks( up.m_pressed, used, "a lever up" ) && expect( up.m_done == 1, "it isn't used once" ) &&
			       expect_ticks( timed.m_pressed, used, "a timed button" ) &&
			       expect_ticks( unread.m_pressed, { }, "an unreadable lever" ) &&
			       expect( unread.m_done == 0, "it is used for it unread" ) && expect( once, "it is counted twice" );
		}

		// it taps use at 630 and 636, and the lever is down at 638: neither tap throws one back that is still down.
		ticks_t taps_again( std::int64_t animation ) {
			replay_demo_t demo = walking_run( );
			holds_button( demo, sdk::IN_USE, 630, 2 );
			holds_button( demo, sdk::IN_USE, 636, 2 );
			demo.m_outcomes = { outcome( 638, outcome_kind_t::use, "", lever ) };

			back_rig_t rig( demo );
			rig.m_replay.start( 1000 );
			rig.play( 1000, 1050, 0 );
			rig.set( lever, "m_nSequence", animation );
			rig.m_replay.go_back( 620 );

			return rig.play( 1051, 1086, sdk::IN_USE );
		}

		bool test_double_use( ) {
			return expect_ticks( taps_again( 1 ), { }, "a lever down, tapped twice" ) &&
			       expect_ticks( taps_again( 0 ), { 630, 631, 636, 637 }, "a lever up, tapped twice" );
		}

		// the second time asked for in batches of two, the newest first, and each batch twice: from our first tick on.
		ticks_t batches_again( std::int64_t animation, std::int32_t first ) {
			back_rig_t rig( lever_run( false ) );
			rig.m_replay.start( 1000 );
			rig.play( 1000, 1050, 0 );
			rig.set( lever, "m_nSequence", animation );
			rig.m_replay.go_back( 620 );
			rig.play( 1051, first - 1, 0 );
			ticks_t pressed;

			for( std::int32_t tick = first; tick <= 1086; tick += 2 ) {
				for( const std::int32_t asked : { tick + 1, tick, tick + 1, tick } ) {
					const std::int32_t at = rig.m_replay.run_tick( asked );

					if( ( rig.command( asked ).m_buttons & sdk::IN_USE ) != 0 )
						pressed.push_back( at );
				}

				rig.follow( tick, tick + 1 );
			}

			return pressed;
		}

		// a press is found whichever command of a batch it is in, and stays left out in all that hold it.
		bool test_batches( ) {
			return expect_ticks( batches_again( 1, 1052 ), { }, "a lever down, in a batch's older command" ) &&
			       expect_ticks( batches_again( 1, 1053 ), { }, "a lever down, in one batch" ) &&
			       expect_ticks( batches_again( 0, 1053 ), { 639, 638, 639, 638 }, "a lever up, in one batch" );
		}

		// it stands on a floor button from 630 to 640: neither is done a second time while that is so, and the button
		// isn't forced up under someone else.
		bool test_floor_button_again( ) {
			replay_demo_t demo = walking_run( );
			demo.m_outcomes    = { outcome( 630, outcome_kind_t::press, "", lever ),
			                       outcome( 640, outcome_kind_t::release, "", lever ) };
			back_rig_t rig( demo );
			rig.m_replay.start( 1000 );
			rig.play( 1000, 1050, 0 );
			rig.set( lever, "m_nSequence", 1 );
			const std::size_t lines = rig.m_signals.size( );
			rig.m_replay.go_back( 620 );
			rig.play( 1051, 1090, 0 );

			return expect( lines > 0 && rig.done_since( lines ) == 0, "a floor button is forced a second time" );
		}

		// one that is up again and pressed in for it a second time is let out again too, also over a savestate.
		bool test_floor_button_forced( ) {
			replay_demo_t demo = walking_run( );
			demo.m_outcomes    = { outcome( 630, outcome_kind_t::press, "", lever ),
			                       outcome( 640, outcome_kind_t::release, "", lever ) };
			back_rig_t rig( demo );
			rig.m_replay.start( 1000 );
			rig.play( 1000, 1050, 0 );
			const std::size_t lines = rig.m_signals.size( );
			rig.m_replay.go_back( 620 );
			rig.play( 1051, 1064, 0 );
			rig.set( lever, "m_nSequence", 1 );

			clock_save_t save{ };
			rig.m_replay.save_clock( save );
			rig.play( 1065, 1080, 0 );
			const bool out = rig.lines_with( "PressIn", lines ) == 1 && rig.lines_with( "PressOut", lines ) == 1;
			rig.m_replay.load_clock( save );
			rig.play( 1065, 1080, 0 );

			return expect( out, "a button pressed in for it isn't let out" ) &&
			       expect( rig.lines_with( "PressOut", lines ) == 2, "nor is it after a load" );
		}

		// ---- the cube ---------------------------------------------------------------

		const vector_t taken_at{ 40.0f, 0.0f, 40.0f };
		const vector_t left_at{ 40.0f, 100.0f, 40.0f };

		demos::demo_moment_t cube_moment( std::int32_t tick, const vector_t& at ) {
			return { tick, at, { }, { }, 0, 0, tick };
		}

		// it takes the cube at 640 and lets go of it at 660, 100 units away or at another rest.
		replay_demo_t cube_run( const vector_t& rest = left_at ) {
			replay_demo_t demo = walking_run( );
			holds_button( demo, sdk::IN_USE, 638, 1 );
			holds_button( demo, sdk::IN_USE, 658, 1 );
			demo.m_outcomes = { outcome( 640, outcome_kind_t::pickup, "", cube, taken_at ),
			                    outcome( 660, outcome_kind_t::drop, "", cube, rest ) };

			partner_held_t held{ };
			held.m_entity = cube;
			held.m_from   = 640;
			held.m_to     = 660;
			held.m_path   = { cube_moment( 640, taken_at ), cube_moment( 659, rest ) };
			demo.m_held   = { held };

			partner_drop_t drop{ };
			drop.m_entity = cube;
			drop.m_from   = 660;
			drop.m_to     = 664;
			drop.m_check  = 670;
			drop.m_path   = { cube_moment( 659, rest ), cube_moment( 664, rest ) };
			demo.m_drops  = { drop };

			return demo;
		}

		struct cube_t {
			ticks_t     m_used;
			std::size_t m_done{ };
			vector_t    m_at{ };
		};

		// played to 680, back to 620 and to 680 again, the cube then being there, in somebody's hands or in none.
		cube_t cube_again( const vector_t& at, std::int32_t holder ) {
			back_rig_t rig( cube_run( ) );
			rig.m_entities[ cube ].m_position = taken_at;
			rig.m_replay.start( 1000 );
			rig.play( 1000, 1080, 0 );
			rig.m_entities[ cube ].m_position = at;

			if( holder > 0 )
				rig.set( holder, "m_hAttachedObject", cube );

			const std::size_t lines = rig.m_signals.size( );
			rig.m_replay.go_back( 620 );

			cube_t again{ };
			again.m_used = rig.play( 1081, 1141, sdk::IN_USE );
			again.m_done = rig.done_since( lines );
			again.m_at   = rig.m_entities[ cube ].m_position;

			return again;
		}

		// a cube at its rest, or nearer to that than to where it was taken, or with the runner, isn't carried again: it
		// stays where it is.
		bool test_cube_again( ) {
			const vector_t nearer_rest{ 40.0f, 60.0f, 40.0f };
			const vector_t nearer_pickup{ 40.0f, 40.0f, 40.0f };
			const cube_t   rests = cube_again( left_at, 0 );
			const cube_t   near  = cube_again( nearer_rest, 0 );
			const cube_t   taken = cube_again( { 900.0f, 0.0f, 0.0f }, 2 );
			const cube_t   lies  = cube_again( taken_at, 0 );
			const cube_t   back  = cube_again( nearer_pickup, 0 );

			// one in its hands isn't taken again, but let go of.
			const cube_t in_hand = cube_again( taken_at, 1 );

			const bool stay = apart( rests.m_at, left_at ) == 0.0f && apart( near.m_at, nearer_rest ) == 0.0f &&
			                  taken.m_at.m_x == 900.0f;
			const bool none = rests.m_done == 0 && near.m_done == 0 && taken.m_done == 0;
			const bool once = lies.m_done == 1 && back.m_done == 1 && in_hand.m_done == 1;

			return expect_ticks( rests.m_used, { }, "a cube at its rest" ) &&
			       expect_ticks( near.m_used, { }, "a cube nearer its rest" ) &&
			       expect_ticks( taken.m_used, { }, "a cube with the runner" ) &&
			       expect_ticks( lies.m_used, { 638 }, "a cube at its pickup" ) &&
			       expect_ticks( back.m_used, { 638 }, "a cube nearer its pickup" ) &&
			       expect_ticks( in_hand.m_used, { 658 }, "a cube in its hands" ) &&
			       expect( stay, "a cube that is done is moved" ) && expect( none, "a done carry is done for it" ) &&
			       expect( once, "a carry to do isn't done once" );
		}

		// played on its cube run to 680, with the cube somewhere from then on.
		void play_cube( back_rig_t& rig, const vector_t& at ) {
			rig.m_entities[ cube ].m_position = taken_at;
			rig.m_replay.start( 1000 );
			rig.play( 1000, 1080, 0 );
			rig.m_entities[ cube ].m_position = at;
		}

		// two taps for one pickup: a cube that is done isn't used by either.
		bool test_cube_tapped_twice( ) {
			replay_demo_t demo = cube_run( );
			holds_button( demo, sdk::IN_USE, 634, 1 );
			back_rig_t rig( demo );
			play_cube( rig, left_at );
			rig.m_replay.go_back( 620 );

			return expect_ticks( rig.play( 1081, 1141, sdk::IN_USE ), { }, "a cube at its rest, tapped twice" );
		}

		// a rest out of reach of the pickup: while it plays the carry again the cube isn't pulled off it.
		bool test_far_cube( ) {
			const vector_t far_off{ 40.0f, 300.0f, 40.0f };
			back_rig_t     rig( cube_run( far_off ) );
			play_cube( rig, far_off );
			rig.m_replay.go_back( 620 );
			bool stays = true;

			for( std::int32_t tick = 1081; tick <= 1141; ++tick ) {
				rig.play( tick, tick, 0 );
				stays = stays && apart( rig.m_entities[ cube ].m_position, far_off ) == 0.0f;
			}

			return expect( stays, "a cube at its rest is pulled off it" );
		}

		// taken at 640 to its first rest, and from there at 670 to a second one.
		replay_demo_t two_carries( const vector_t& second ) {
			replay_demo_t demo = cube_run( );
			holds_button( demo, sdk::IN_USE, 668, 1 );
			holds_button( demo, sdk::IN_USE, 678, 1 );
			demo.m_outcomes.push_back( outcome( 670, outcome_kind_t::pickup, "", cube, left_at ) );
			demo.m_outcomes.push_back( outcome( 680, outcome_kind_t::drop, "", cube, second ) );
			demo.m_drops[ 0 ].m_check = 665;

			partner_held_t held = demo.m_held[ 0 ];
			held.m_from         = 670;
			held.m_to           = 680;
			held.m_path         = { cube_moment( 670, left_at ), cube_moment( 679, second ) };
			demo.m_held.push_back( held );

			partner_drop_t drop = demo.m_drops[ 0 ];
			drop.m_from         = 680;
			drop.m_to           = 684;
			drop.m_check        = 690;
			drop.m_path         = { cube_moment( 679, second ), cube_moment( 684, second ) };
			demo.m_drops.push_back( drop );

			return demo;
		}

		// both carries done by 695, or only the first by 665: back to 620, with the cube somewhere.
		cube_t carries_again( std::int32_t done_by, const vector_t& at ) {
			back_rig_t rig( two_carries( { 40.0f, 400.0f, 40.0f } ) );
			rig.m_entities[ cube ].m_position = taken_at;
			rig.m_replay.start( 1000 );
			rig.play( 1000, done_by + 400, 0 );
			rig.m_entities[ cube ].m_position = at;
			const std::size_t lines           = rig.m_signals.size( );
			rig.m_replay.go_back( 620 );

			cube_t again{ };
			again.m_used = rig.play( done_by + 401, done_by + 401 + 45, sdk::IN_USE );
			again.m_done = rig.done_since( lines );
			again.m_at   = rig.m_entities[ cube ].m_position;

			return again;
		}

		// the cube is where the second carry took it: the first one doesn't fetch it from there. one the second carry
		// still has to come for is carried from the start.
		bool test_two_carries( ) {
			const vector_t second{ 40.0f, 400.0f, 40.0f };
			const cube_t   both  = carries_again( 695, second );
			const cube_t   first = carries_again( 665, second );

			return expect_ticks( both.m_used, { }, "a cube carried twice" ) &&
			       expect( both.m_done == 0 && apart( both.m_at, second ) == 0.0f, "its first carry fetches it back" ) &&
			       expect_ticks( first.m_used, { 638 }, "a cube carried once of twice" );
		}

		// ours is another entity than the run's, and somebody holds it far from the run's places.
		ticks_t other_index_again( std::int32_t holder, bool& stays ) {
			constexpr std::int32_t ours{ 57 };
			const vector_t         away{ 900.0f, 0.0f, 0.0f };
			back_rig_t             rig( cube_run( ) );
			rig.m_entities[ ours ]            = rig.m_entities[ cube ];
			rig.m_entities[ ours ].m_position = taken_at;
			rig.m_entities[ cube ]            = { };
			rig.m_replay.start( 1000 );
			rig.play( 1000, 1080, 0 );

			rig.m_entities[ ours ].m_position = away;
			rig.set( holder, "m_hAttachedObject", ours );
			rig.m_replay.go_back( 620 );
			const ticks_t used = rig.play( 1081, 1141, sdk::IN_USE );
			stays              = apart( rig.m_entities[ ours ].m_position, away ) == 0.0f;

			return used;
		}

		bool test_other_index( ) {
			bool          with_runner{ }, with_it{ };
			const ticks_t runner = other_index_again( 2, with_runner );
			const ticks_t itself = other_index_again( 1, with_it );

			return expect_ticks( runner, { }, "another entity with the runner" ) &&
			       expect( with_runner, "it is taken from the runner" ) &&
			       expect_ticks( itself, { 658 }, "another entity in its hands" );
		}

		// our timer misses ticks while it plays a carry again that is done: it stays done, and nothing is said again.
		bool test_timer_steps_back( ) {
			const vector_t nearer_rest{ 40.0f, 60.0f, 40.0f };
			replay_demo_t  demo = cube_run( );
			demo.m_timer_start  = 600;
			back_rig_t rig( demo );
			play_cube( rig, nearer_rest );
			rig.m_replay.go_back( 620 );
			ticks_t used = rig.play( 1081, 1092, sdk::IN_USE );

			// at 631, just past the ping, and at 648, in the carry.
			for( const std::int32_t last : { 1112, 1150 } ) {
				const std::int32_t next = last == 1112 ? 1093 : 1113;
				rig.m_replay.timer_ticks( next, next - rig.m_replay.start_tick( ) - 3 );

				for( const std::int32_t tick : rig.play( next, last, sdk::IN_USE ) )
					used.push_back( tick );
			}

			return expect_ticks( used, { }, "a timer that steps back" ) &&
			       expect( apart( rig.m_entities[ cube ].m_position, nearer_rest ) == 0.0f, "it moves a cube that is done" ) &&
			       expect( rig.pings( ) == 1, "it says a ping again" );
		}

		// a carry left out once is made when the cube was knocked back since, and kept in its hands.
		bool test_back_twice( ) {
			back_rig_t rig( cube_run( ) );
			play_cube( rig, left_at );
			rig.m_replay.go_back( 620 );
			const ticks_t first = rig.play( 1081, 1141, sdk::IN_USE );

			rig.m_entities[ cube ].m_position = taken_at;
			rig.m_replay.go_back( 620 );
			const ticks_t second = rig.play( 1142, 1169, sdk::IN_USE );

			// lost on the way: put back in its hands.
			rig.m_entities[ cube ].m_position = { 40.0f, -200.0f, 40.0f };
			rig.play( 1170, 1178, 0 );

			return expect_ticks( first, { }, "a cube at its rest, the first time" ) &&
			       expect_ticks( second, { 638 }, "a cube knocked back" ) &&
			       expect( rig.m_entities[ cube ].m_position.m_y > 0.0f, "a lost cube isn't put back in its hands" );
		}

		// a cube it caught in flight and put down: one at its rest isn't put on the flight again.
		bool test_flight_again( ) {
			const vector_t caught{ 95.0f, 0.0f, 40.0f };
			const vector_t rest{ 95.0f, -200.0f, 40.0f };
			replay_demo_t  demo = cube_run( );
			demo.m_outcomes.clear( );

			partner_held_t& held = demo.m_held[ 0 ];
			held.m_from          = 690;
			held.m_to            = 694;
			held.m_path          = { cube_moment( 690, caught ), cube_moment( 693, rest ) };
			copy_text( held.m_name, sizeof( held.m_name ), "ball" );

			for( std::int32_t tick = 630; tick < 690; ++tick )
				held.m_coming.push_back( cube_moment( tick, { 95.0f, static_cast< float >( 690 - tick ) * 10.0f, 40.0f } ) );

			partner_drop_t& drop = demo.m_drops[ 0 ];
			drop.m_from          = 694;
			drop.m_to            = 696;
			drop.m_check         = 698;
			drop.m_path          = { cube_moment( 693, rest ), cube_moment( 696, rest ) };

			back_rig_t rig( demo );
			rig.m_entities[ cube ].m_name = "ball";
			rig.m_replay.start( 1000 );
			rig.play( 1000, 1050, 0 );
			const bool flew = rig.m_entities[ cube ].m_position.m_x == 95.0f;
			rig.play( 1051, 1099, 0 );
			rig.m_entities[ cube ].m_position = rest;
			rig.m_replay.go_back( 620 );
			rig.play( 1100, 1140, 0 );

			return expect( flew, "ours isn't put on the flight" ) &&
			       expect( apart( rig.m_entities[ cube ].m_position, rest ) == 0.0f, "ours flies a second time" );
		}

		// ---- what it reads of our game -------------------------------------------------

		// a gate that was open the first time and has shut since is waited for.
		bool test_gate_again( ) {
			back_rig_t rig( linked_run( { link_at( link_kind_t::gate, link_side_t::wait, 660 ) } ) );
			rig.m_value = 1;
			rig.m_replay.start( 1000 );
			rig.play( 1000, 1080, 0 );
			const bool open = rig.m_replay.track( ) == 680.0;

			rig.m_value = 0;
			rig.m_replay.go_back( 620 );
			rig.play( 1081, 1150, 0 );
			const bool stands = rig.m_replay.track( ) == 660.0 && rig.m_replay.blocked_link( ) == 0;
			rig.m_value       = 1;
			rig.play( 1151, 1160, 0 );

			return expect( open, "an open gate holds it" ) && expect( stands, "it goes through a shut gate" ) &&
			       expect( rig.m_replay.track( ) > 660.0, "it doesn't go on once it opens" );
		}

		// its pair died since: until it is up again it isn't taken for one the runner took down.
		bool test_tie_again( ) {
			back_rig_t rig( tied_run( { tie_at( thing_kind_t::portals, 650, 610 ) } ) );
			rig.m_replay.start( 1000 );
			rig.play( 1000, 1070, 0 );
			const bool kept = rig.m_replay.track( ) == 650.0 && rig.m_replay.stand( ) == body_reason_t::keep;

			for( const std::size_t portal : { 22u, 23u } )
				rig.m_entities[ portal ].m_placed = false;

			rig.m_replay.go_back( 605 );
			rig.play( 1071, 1085, 0 );

			for( const std::size_t portal : { 22u, 23u } )
				rig.m_entities[ portal ].m_placed = true;

			rig.play( 1086, 1150, 0 );

			return expect( kept, "a tie doesn't hold it" ) &&
			       expect( rig.m_replay.track( ) == 650.0 && rig.m_replay.stand( ) == body_reason_t::keep,
			               "a tie is over as its pair isn't up yet" );
		}

		// it pulls lever_a at 640, which swings at 643, and the runner lever_b, which swings at 650.
		replay_demo_t levers_run( ) {
			replay_demo_t demo = walking_run( );
			holds_button( demo, sdk::IN_USE, 640, 1 );

			gate_t own     = named( "lever_a", gate_kind_t::mover );
			own.m_open     = 643;
			own.m_close    = 670;
			own.m_position = { 60.0f, 0.0f, 60.0f };

			gate_t other     = named( "lever_b", gate_kind_t::mover );
			other.m_open     = 650;
			other.m_close    = 677;
			other.m_position = { 900.0f, 0.0f, 60.0f };
			demo.m_gates     = { own, other };

			return demo;
		}

		constexpr std::size_t own_lever{ 30 };
		constexpr std::size_t other_lever{ 31 };

		void add_levers( back_rig_t& rig ) {
			rig.m_entities[ own_lever ].m_class   = "func_door_rotating";
			rig.m_entities[ own_lever ].m_name    = "lever_a";
			rig.m_entities[ other_lever ].m_class = "func_door_rotating";
			rig.m_entities[ other_lever ].m_name  = "lever_b";
		}

		// a lever that doesn't move is pulled again the second time as well.
		bool test_press_pair_again( ) {
			back_rig_t rig( levers_run( ) );
			add_levers( rig );
			rig.m_replay.start( 1000 );
			rig.play( 1000, 1090, 0 );
			const std::size_t first = rig.lines_with( "\"Open\"" );
			rig.m_replay.go_back( 620 );
			rig.play( 1091, 1165, 0 );

			return expect( first == 3, "a stuck lever isn't pulled again" ) &&
			       expect( rig.lines_with( "\"Open\"" ) == 6, "nor is it the second time" );
		}

		// saved after both swung, before it went back: a load doesn't pull it once more.
		bool test_save_press_pair( ) {
			back_rig_t rig( levers_run( ) );
			add_levers( rig );
			rig.m_replay.start( 1000 );
			rig.play( 1000, 1043, 0 );
			rig.m_entities[ own_lever ].m_angles = { 20.0f, 0.0f, 0.0f };
			rig.play( 1044, 1050, 0 );
			rig.m_entities[ other_lever ].m_angles = { 20.0f, 0.0f, 0.0f };
			rig.play( 1051, 1070, 0 );
			rig.m_entities[ own_lever ].m_angles   = { };
			rig.m_entities[ other_lever ].m_angles = { };
			rig.play( 1071, 1080, 0 );

			clock_save_t save{ };
			rig.m_replay.save_clock( save );
			rig.m_replay.go_back( 620 );
			rig.play( 1081, 1090, 0 );
			rig.m_replay.load_clock( save );
			rig.play( 1081, 1099, 0 );

			return expect( rig.lines_with( "\"Open\"" ) == 0, "a load pulls a lever that swung" );
		}

		// ---- the silent stretch ------------------------------------------------------

		// what it said isn't said again; what is still to come is, and its death takes no portal down twice.
		bool test_silent_stretch( ) {
			replay_demo_t demo = shot_run( );
			demo.m_deaths      = { 640 };
			back_rig_t rig( demo );
			rig.m_replay.start( 1000 );
			rig.play( 1000, 1050, 0 );

			// its portal placed for it, and both taken down with its death.
			const bool        first  = rig.pings( ) == 1 && rig.done_since( 0 ) == 3;
			const std::size_t closed = rig.done_since( 0 );
			rig.m_replay.go_back( 620 );
			rig.play( 1051, 1099, 0 );
			const bool silent = rig.pings( ) == 1 && rig.done_since( 0 ) == closed;

			// one it went back before is still to come.
			back_rig_t early( walking_run( ) );
			early.m_replay.start( 1000 );
			early.play( 1000, 1025, 0 );
			early.m_replay.go_back( 610 );
			early.play( 1026, 1060, 0 );

			return expect( first, "nothing is said or closed the first time" ) &&
			       expect( silent, "it is said or closed again" ) &&
			       expect( early.pings( ) == 1, "what is still to come isn't said" );
		}

		// what comes on the tick of its newest command, which it hadn't played when it went back, is still to come: a ping
		// and a death at 630, also over a savestate.
		bool test_newest_command( ) {
			replay_demo_t demo = shot_run( );
			demo.m_deaths      = { 630 };
			back_rig_t rig( demo );
			rig.m_replay.start( 1000 );
			rig.play( 1000, 1029, 0 );
			rig.command( 1030 );
			const std::size_t lines = rig.m_signals.size( );
			const bool        early = rig.pings( ) == 0;
			rig.m_replay.go_back( 622 );
			rig.play( 1030, 1033, 0 );

			clock_save_t save{ };
			rig.m_replay.save_clock( save );
			rig.m_replay.load_clock( save );
			rig.play( 1034, 1060, 0 );

			return expect( early, "it is said too soon" ) && expect( rig.pings( ) == 1, "its ping is never said" ) &&
			       expect( rig.done_since( lines ) == 2, "its portals outlive its death" );
		}

		// it is late now, but its loitering before a free link is skipped only past what it plays a second time.
		bool test_loitering_again( ) {
			link_t door   = link_at( link_kind_t::gate, link_side_t::wait, 660 );
			door.m_loiter = 610;
			back_rig_t rig( linked_run( { door } ) );
			rig.m_value = 1;
			rig.m_replay.start( 1000 );
			rig.play( 1000, 1050, 0 );
			rig.m_replay.go_back( 620 );
			rig.play( 1051, 1081, 0 );
			const bool whole = rig.m_replay.track( ) == 650.0;
			rig.play( 1082, 1085, 0 );
			const bool skipped = rig.m_replay.track( ) >= 660.0;

			return expect( whole, "it skips loitering it plays again" ) && expect( skipped, "it never skips it" );
		}

		// ---- savestates -----------------------------------------------------------------

		// saved after the use, before it went back: loaded, the lever is down and used.
		bool test_save_before( ) {
			back_rig_t rig( lever_run( false ) );
			rig.m_replay.start( 1000 );
			rig.play( 1000, 1050, 0 );
			rig.set( lever, "m_nSequence", 1 );

			clock_save_t save{ };
			rig.m_replay.save_clock( save );
			const std::size_t lines = rig.m_signals.size( );
			rig.m_replay.go_back( 610 );
			rig.play( 1051, 1060, 0 );
			rig.m_replay.load_clock( save );

			const bool    old  = rig.m_replay.track( ) == 650.0 && rig.m_replay.redo_until( ) < 0;
			const ticks_t used = rig.play( 1051, 1090, sdk::IN_USE );
			const bool    goes = rig.m_replay.track( ) == 690.0;

			return expect( old, "the savestate's clock isn't the old one" ) && expect_ticks( used, { }, "a load" ) &&
			       expect( rig.done_since( lines ) == 0 && rig.pings( ) == 1, "it is done or said again" ) &&
			       expect( goes, "it doesn't go on" ) &&
			       expect( rig.m_replay.outcomes_delivered( ) == 1, "it isn't counted once" );
		}

		// saved where it plays a second time: that is still so after the load, also once it passed it.
		bool test_save_in_between( ) {
			back_rig_t rig( lever_run( false ) );
			rig.m_replay.start( 1000 );
			rig.play( 1000, 1050, 0 );
			rig.set( lever, "m_nSequence", 1 );
			const std::size_t lines = rig.m_signals.size( );
			rig.m_replay.go_back( 610 );
			rig.play( 1051, 1061, 0 );

			clock_save_t save{ };
			rig.m_replay.save_clock( save );
			const std::int32_t redo = rig.m_replay.redo_until( );
			rig.play( 1062, 1110, 0 );
			rig.m_replay.load_clock( save );

			const bool    kept = rig.m_replay.track( ) == 620.0 && rig.m_replay.redo_until( ) == redo && redo >= 650;
			const ticks_t used = rig.play( 1062, 1130, sdk::IN_USE );
			const bool    goes = rig.m_replay.track( ) == 689.0;

			return expect( kept, "where it plays again isn't kept" ) && expect_ticks( used, { }, "a load in between" ) &&
			       expect( rig.done_since( lines ) == 0 && rig.pings( ) == 1, "it is done or said a second time" ) &&
			       expect( goes, "it doesn't go on in between" );
		}

		// a carry that is done stays done, and its cube where it is: nearer its rest than its pickup.
		bool test_save_the_cube( ) {
			const vector_t nearer_rest{ 40.0f, 60.0f, 40.0f };
			back_rig_t     rig( cube_run( ) );
			play_cube( rig, nearer_rest );
			const std::size_t lines = rig.m_signals.size( );

			// back, past the pickup that isn't made again, and saved there.
			rig.m_replay.go_back( 620 );
			rig.play( 1081, 1106, 0 );

			clock_save_t save{ };
			rig.m_replay.save_clock( save );
			rig.play( 1107, 1120, 0 );
			rig.m_replay.load_clock( save );
			rig.play( 1107, 1140, 0 );

			return expect( rig.done_since( lines ) == 0, "a carry done is done again after a load" ) &&
			       expect( apart( rig.m_entities[ cube ].m_position, nearer_rest ) == 0.0f, "its cube is moved" );
		}

		constexpr test_t tests[]{
		    { "partner recovery refuses", test_refuses },
		    { "partner recovery goes back", test_goes_back },
		    { "partner recovery after its end", test_after_its_end },
		    { "partner recovery after a fall", test_after_a_fall },
		    { "partner recovery portal", test_portal_again },
		    { "partner recovery portal room", test_portal_leaves_room },
		    { "partner recovery portal room taken", test_portal_room_taken },
		    { "partner recovery portal three times", test_portal_three_times },
		    { "partner recovery exchanged portal", test_swapped_portal_again },
		    { "partner recovery gone portal", test_gone_portal_waits },
		    { "partner recovery double use", test_double_use },
		    { "partner recovery batches", test_batches },
		    { "partner recovery lever", test_lever_again },
		    { "partner recovery floor button", test_floor_button_again },
		    { "partner recovery forced button", test_floor_button_forced },
		    { "partner recovery cube", test_cube_again },
		    { "partner recovery cube tapped twice", test_cube_tapped_twice },
		    { "partner recovery far cube", test_far_cube },
		    { "partner recovery two carries", test_two_carries },
		    { "partner recovery other index", test_other_index },
		    { "partner recovery timer steps back", test_timer_steps_back },
		    { "partner recovery back twice", test_back_twice },
		    { "partner recovery flight", test_flight_again },
		    { "partner recovery gate", test_gate_again },
		    { "partner recovery tie", test_tie_again },
		    { "partner recovery press pair", test_press_pair_again },
		    { "partner recovery silent stretch", test_silent_stretch },
		    { "partner recovery newest command", test_newest_command },
		    { "partner recovery loitering", test_loitering_again },
		    { "partner recovery saved before", test_save_before },
		    { "partner recovery saved in between", test_save_in_between },
		    { "partner recovery saved press pair", test_save_press_pair },
		    { "partner recovery saved cube", test_save_the_cube },
		};
	}

	test_table_t partner_recovery_tests( ) noexcept {
		return make_table( tests );
	}
}
