#include "partner_uses_test_support.h"
#include "recorded_partner/given_objects.h"
#include "test_support.h"
#include "tests.h"

#include <cstdio>
#include <vector>

// what the partner's button drops for the player, and that it drops another one (docs/recorded_partner.md, "The
// player's next try").
namespace p2sr::tests {
	namespace {
		using recorded_partner::drop_given;
		using recorded_partner::next_try_t;
		using recorded_partner::not_caught;
		using recorded_partner::outcome_kind_t;
		using recorded_partner::partner_outcome_t;
		using recorded_partner::take_given;

		bool expect( bool passed, const char* what ) {
			if( !passed )
				std::printf( "    given objects: %s\n", what );

			return passed;
		}

		bool expect_number( std::int32_t got, std::int32_t wanted, const char* what ) {
			if( got != wanted )
				std::printf( "    given objects: %s: %d, not %d\n", what, got, wanted );

			return got == wanted;
		}

		// the partner's press at 660 drops the cube that the runner takes at 700.
		replay_demo_t dropping_run( ) {
			replay_demo_t     demo = try_run( touch_of( thing_kind_t::portals ), false );
			partner_outcome_t press{ };
			press.m_tick   = second_up;
			press.m_kind   = outcome_kind_t::press;
			press.m_entity = 18;
			demo.m_outcomes.push_back( press );

			recorded_partner::partner_fall_t fall{ };
			fall.m_entity = 33;
			fall.m_path.resize( 1 );
			fall.m_path[ 0 ].m_tick = second_up + 10;
			demo.m_falls.push_back( fall );

			// as the runner's own demo has it.
			demos::carried_t carried{ };
			carried.m_entity  = 33;
			carried.m_picked  = trip_tick;
			carried.m_dropped = -1;
			recorded_partner::taken_from( { carried }, demo.m_taken );

			return demo;
		}

		std::vector< touch_t > given_in( const replay_demo_t& demo ) {
			std::vector< touch_t > touches;
			recorded_partner::add_given( demo, touches );

			return touches;
		}

		// what came out of a dropper after its press, also one that lay in it from the start, and not what came after a
		// press of the runner's.
		bool test_given( ) {
			const replay_demo_t          run   = dropping_run( );
			const std::vector< touch_t > given = given_in( run );

			replay_demo_t lay         = run;
			lay.m_falls[ 0 ].m_lay    = true;
			replay_demo_t         own = run;
			demos::press_change_t change{ };
			change.m_tick   = second_up + 5;
			change.m_entity = 19;
			change.m_down   = true;
			own.m_presses.push_back( change );

			// what moves elsewhere is the dropper itself.
			replay_demo_t dropper                = own;
			own.m_presses.back( ).m_position     = before_it;
			dropper.m_presses.back( ).m_position = elsewhere;

			return expect_number( static_cast< std::int32_t >( given.size( ) ), 1, "cubes its press gave" ) &&
			       expect( given[ 0 ].m_given && given[ 0 ].m_made == second_up && given[ 0 ].m_first == trip_tick,
			               "the cube it gave isn't the run's" ) &&
			       expect( given_in( lay ).size( ) == 1, "it didn't give the cube that lay in the dropper" ) &&
			       expect( given_in( own ).empty( ), "it gave a cube that the runner's own press dropped" ) &&
			       expect( given_in( dropper ).size( ) == 1, "its dropper counts as the runner's press" );
		}

		// how often it goes back for one who took the cube and stands before it again, with the cube there or gone, and
		// after a death or not.
		std::int32_t went_for_given( bool gone, bool died = false ) {
			replay_demo_t demo = dropping_run( );
			find_uses( demo, given_in( demo ), stands_in_run( ) );
			demo.m_outcomes.clear( );

			try_rig_t rig( demo );
			rig.play_until( on_run( 720 ) );
			rig.m_entities[ 34 ].m_class = "prop_weighted_cube";
			rig.set( 2, "m_hAttachedObject", 34 );
			rig.play( 20 );
			rig.at( behind_it );
			rig.play( 20 );
			rig.set( 2, "m_hAttachedObject", -1 );

			// back from it, nothing of the run is behind them any more. the cube goes after that.
			if( died ) {
				rig.at( before_it );
				rig.m_replay.respawned( 1 );
				rig.play( 5 );
			}

			if( gone )
				rig.m_entities[ 34 ].m_class = nullptr;

			rig.play( 5 );
			rig.at( before_it );
			rig.play_until( on_run( 1190 ) );

			return rig.went( );
		}

		// which of ours it is: the one that falls as the run's did, or that they take where the run's runner did.
		bool test_given_ours( ) {
			replay_demo_t demo = dropping_run( );
			find_uses( demo, given_in( demo ), stands_in_run( ) );

			next_try_t next{ };
			drop_given( demo, 32, 40, next );
			const bool others = next.m_given < 0;
			drop_given( demo, 33, 34, next );
			take_given( demo, standing( elsewhere ), 34, next );
			const bool falls = next.m_object == 34 && next.m_given == second_up;
			take_given( demo, standing( elsewhere ), 40, next );
			const bool another = next.m_object == 40 && next.m_given < 0;
			take_given( demo, standing( before_it ), 41, next );
			const bool taken = next.m_object == 41 && next.m_given == second_up;

			return expect( others, "another object that falls is the one it gave" ) &&
			       expect( falls, "the one that fell isn't the one it gave" ) &&
			       expect( another, "one they took elsewhere is the one it gave" ) &&
			       expect( taken, "one they took where the run did isn't the one it gave" );
		}

		// one they catch flies on when they are too late: it is theirs to take only near where the run's was caught.
		bool test_given_not_caught( ) {
			replay_demo_t demo = dropping_run( );
			const touch_t lies = given_in( demo ).front( );
			demo.m_falls[ 0 ].m_path.resize( 2 );
			demo.m_falls[ 0 ].m_path[ 1 ].m_tick = trip_tick;
			const touch_t caught                 = given_in( demo ).front( );

			return expect( not_caught( caught, trip_tick + 1, elsewhere ), "one that flew on is still theirs" ) &&
			       expect( !not_caught( caught, trip_tick, elsewhere ), "one on its way is lost" ) &&
			       expect( !not_caught( caught, trip_tick + 1, runner_place( trip_tick ) ), "one that lies there is lost" ) &&
			       expect( !not_caught( lies, trip_tick + 1, elsewhere ), "one the run's took from the floor is lost" );
		}

		bool test_given_gone( ) {
			return expect_number( went_for_given( false ), 0, "for a cube that they put down it went back" ) &&
			       expect_number( went_for_given( true ), 1, "for a cube that is no more it went back" ) &&
			       expect_number( went_for_given( true, true ), 1, "for a cube that went after their death it went back" );
		}

		constexpr test_t tests[]{
		    { "partner given objects of the run", test_given },
		    { "partner given objects ours", test_given_ours },
		    { "partner given objects not caught", test_given_not_caught },
		    { "partner given objects gone", test_given_gone },
		};
	}

	// tests of what the partner's button drops go here, in this file only.
	test_table_t partner_given_objects_tests( ) noexcept {
		return make_table( tests );
	}
}
