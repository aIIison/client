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
			const bool on = rig.m_replay.track( ) == 651.0 && rig.m_replay.times_back( ) == 0;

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
			const bool there = replay.track( ) == 620.0 && rig.m_moved_to.m_x == 20.0f && replay.times_back( ) == 1;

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

		// ---- the cube ---------------------------------------------------------------

		const vector_t taken_at{ 40.0f, 0.0f, 40.0f };
		const vector_t left_at{ 40.0f, 100.0f, 40.0f };

		demos::demo_moment_t cube_moment( std::int32_t tick, const vector_t& at ) {
			return { tick, at, { }, { }, 0, 0, tick };
		}

		// it takes the cube at 640 and lets go of it at 660, 100 units away.
		replay_demo_t cube_run( ) {
			replay_demo_t demo = walking_run( );
			holds_button( demo, sdk::IN_USE, 638, 1 );
			holds_button( demo, sdk::IN_USE, 658, 1 );
			demo.m_outcomes = { outcome( 640, outcome_kind_t::pickup, "", cube, taken_at ),
			                    outcome( 660, outcome_kind_t::drop, "", cube, left_at ) };

			partner_held_t held{ };
			held.m_entity = cube;
			held.m_from   = 640;
			held.m_to     = 660;
			held.m_path   = { cube_moment( 640, taken_at ), cube_moment( 659, left_at ) };
			demo.m_held   = { held };

			partner_drop_t drop{ };
			drop.m_entity = cube;
			drop.m_from   = 660;
			drop.m_to     = 664;
			drop.m_check  = 670;
			drop.m_path   = { cube_moment( 659, left_at ), cube_moment( 664, left_at ) };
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

		// a carry that is done stays done, and a cube still to be carried is, once.
		bool test_save_the_cube( ) {
			back_rig_t rig( cube_run( ) );
			rig.m_entities[ cube ].m_position = taken_at;
			rig.m_replay.start( 1000 );
			rig.play( 1000, 1080, 0 );
			const std::size_t lines = rig.m_signals.size( );

			// back, past the pickup that isn't made again, and saved there.
			rig.m_entities[ cube ].m_position = left_at;
			rig.m_replay.go_back( 620 );
			rig.play( 1081, 1106, 0 );

			clock_save_t save{ };
			rig.m_replay.save_clock( save );
			rig.play( 1107, 1120, 0 );
			rig.m_replay.load_clock( save );
			rig.play( 1107, 1140, 0 );

			return expect( rig.done_since( lines ) == 0, "a carry done is done again after a load" ) &&
			       expect( apart( rig.m_entities[ cube ].m_position, left_at ) == 0.0f, "its cube is moved" );
		}

		constexpr test_t tests[]{
		    { "partner recovery refuses", test_refuses },
		    { "partner recovery goes back", test_goes_back },
		    { "partner recovery after its end", test_after_its_end },
		    { "partner recovery portal", test_portal_again },
		    { "partner recovery portal three times", test_portal_three_times },
		    { "partner recovery lever", test_lever_again },
		    { "partner recovery floor button", test_floor_button_again },
		    { "partner recovery cube", test_cube_again },
		    { "partner recovery silent stretch", test_silent_stretch },
		    { "partner recovery loitering", test_loitering_again },
		    { "partner recovery saved before", test_save_before },
		    { "partner recovery saved in between", test_save_in_between },
		    { "partner recovery saved cube", test_save_the_cube },
		};
	}

	test_table_t partner_recovery_tests( ) noexcept {
		return make_table( tests );
	}
}
