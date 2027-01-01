// the partner's ties as they play in a game made here.

#include "demo_files/demo_carriers.h"
#include "demo_files/demo_robot_track.h"
#include "partner_relations_test_support.h"
#include "recorded_partner/partner_relations.h"
#include "tests.h"

#include <vector>

namespace p2sr::tests {
	namespace {
		using recorded_partner::follow_tie;
		using recorded_partner::grounded;
		using recorded_partner::moment_at;
		using recorded_partner::standing_tie;
		using recorded_partner::tie_state_t;

		// ---- the ties, played -------------------------------------------------------------------

		// the first tie of a run, played against a runner of ours, a server tick a step.
		struct play_t {
			tie_run_t                  m_run;
			std::vector< tie_state_t > m_states;
			float                      m_speed{ 100.0f };
			std::int32_t               m_behind{ };  // ticks the newest command is behind the track

			explicit play_t( const tie_run_t& run ) : m_run( run ) {
				m_run.build( );
				m_states.resize( m_run.m_demo.m_ties.size( ) );
			}

			const tie_t& tie( ) const noexcept {
				return m_run.m_demo.m_ties.front( );
			}

			// the runner's next tick.
			player_state_t next( const vector_t& place, bool grounded, bool touching = false ) {
				player_state_t runner{ };
				runner.m_position = place;
				runner.m_velocity = { m_speed, 0.0f, 0.0f };
				runner.m_grounded = grounded;
				runner.m_known    = true;
				follow_tie( m_run.m_demo, tie( ), runner, touching, m_states.front( ) );

				return runner;
			}

			// and whether the tie then holds a partner at a tick of its track.
			bool holds( std::int32_t track, const vector_t& place, bool grounded, bool touching = false ) {
				const player_state_t runner = next( place, grounded, touching );
				return standing_tie( m_run.m_demo, runner, track, m_behind, m_states ) == 0;
			}

			// the run's own runner, at a tick of the partner's track.
			bool holds( std::int32_t track, std::int32_t runner ) {
				return holds( track, moment_at( m_run.m_demo.m_runner_moments, runner + 1 )->m_position,
				              demos::ground_at( m_run.m_runner, runner + 1 ) >= 0 );
			}
		};

		// far from everything the run's runner did.
		constexpr vector_t elsewhere{ -5000.0f, 0.0f, 0.0f };

		bool test_play_keep_trips( ) {
			tie_run_t run = trip_run( 30, 106 );
			run.m_runner.m_moments.resize( 51 );
			run.trip( run.m_runner, { 2010.0f, 0.0f, 0.0f } );
			run.runner( 80, { 2010.0f, 0.0f, 0.0f } );
			run.trip( run.m_runner, { 980.0f, 0.0f, 0.0f } );
			run.runner( 200, { 980.0f, 0.0f, 0.0f } );
			play_t play( run );

			// one tie for both trips.
			if( play.m_states.size( ) != 1 || play.tie( ).m_block != 99 || play.tie( ).m_uses != 2 )
				return false;

			// only at its tick, until the second trip.
			return !play.holds( 98, elsewhere, true ) && play.holds( 99, elsewhere, true ) &&
			       play.holds( 99, elsewhere, true, true ) && play.holds( 99, elsewhere, true ) &&
			       !play.holds( 100, elsewhere, true ) && ( play.holds( 99, elsewhere, true, true ), true ) &&
			       !play.holds( 99, elsewhere, true );
		}

		// they come together at 40 and go on side by side, the runner 32 beside the partner, at so many units a tick.
		tie_run_t side_by_side_run( float speed, std::int32_t until ) {
			const float end = 100.0f + speed * static_cast< float >( until - 40 );

			tie_run_t run;
			run.partner( 0, { } );
			run.partner( 40, { 100.0f, 0.0f, 0.0f } );
			run.partner( until, { end, 0.0f, 0.0f } );
			run.runner( 0, { 0.0f, 132.0f, 0.0f } );
			run.runner( 40, { 100.0f, 32.0f, 0.0f } );
			run.runner( until, { end, 32.0f, 0.0f } );

			return run;
		}

		bool test_play_beside( ) {
			play_t play( side_by_side_run( 4.5f, 100 ) );

			// a walk, and a bump at the same speed.
			play_t walk( side_by_side_run( 2.9f, 100 ) );
			play_t bump( side_by_side_run( 4.5f, 52 ) );

			if( play.m_states.size( ) != 1 || play.tie( ).m_kind != tie_kind_t::beside || play.tie( ).m_block != 40 ||
			    !walk.m_states.empty( ) || !bump.m_states.empty( ) )
				return false;

			// where they come together it waits for one who is late, and not for one on time or ahead.
			const bool waits = !play.holds( 39, elsewhere, true ) && play.holds( 40, elsewhere, true ) &&
			                   play.holds( 40, 30 ) && !play.holds( 40, 40 ) && !play.holds( 40, 60 );

			// one who walks up from behind it is late too, until they stand against it.
			const vector_t behind{ 67.0f, 0.0f, 0.0f };
			const bool     comes = play.holds( 40, behind, true );
			play.m_speed         = 0.0f;
			const bool stands    = !play.holds( 40, behind, true );

			// and one far past the end isn't waited for.
			return waits && comes && stands && !play.holds( 40, { 900.0f, 32.0f, 0.0f }, true );
		}

		// on its bridge or in its funnel from 40 to until; shot away at 100.
		tie_run_t ride_run( std::int32_t until ) {
			tie_run_t run;
			run.runner( 0, { } );
			run.runner( 200, { 0.0f, 0.0f, 172.0f } );
			run.partner( 200, { 0.0f, 600.0f, 0.0f } );
			run.pair( 30, 106 );
			run.carried( demos::carrier_kind_t::funnel, 40, until );

			return run;
		}

		// the run's was off again: until ours is.
		bool holds_until_off( ) {
			play_t off( ride_run( 60 ) );

			if( off.tie( ).m_block != 99 || !off.holds( 99, elsewhere, true ) )
				return false;

			for( int tick = 0; tick < 200; ++tick ) {
				if( !off.holds( 99, elsewhere, false, true ) )
					return false;
			}

			return !off.holds( 99, elsewhere, false );
		}

		// the run's was still in it at 99: until ours is as far, however long that
		// takes, or is out.
		bool holds_until_as_far( ) {
			play_t still( ride_run( 150 ) );

			for( int tick = 0; tick < 200; ++tick ) {
				if( !still.holds( 99, { 0.0f, 0.0f, 60.0f }, false, true ) )
					return false;
			}

			for( int height = 60; height < 85; ++height ) {
				if( !still.holds( 99, { 0.0f, 0.0f, static_cast< float >( height ) }, false, true ) )
					return false;
			}

			if( still.holds( 99, { 0.0f, 0.0f, 86.0f }, false, true ) )
				return false;

			// and past it, still in it.
			for( int height = 86; height < 300; ++height ) {
				if( still.holds( 99, { 0.0f, 0.0f, static_cast< float >( height ) }, false, true ) )
					return false;
			}

			// out of it early.
			play_t quick( ride_run( 150 ) );
			return quick.holds( 99, elsewhere, false, true ) && !quick.holds( 99, elsewhere, false );
		}

		// taken out of its hands: theirs, however long they hold it.
		bool holds_until_taken( ) {
			tie_run_t ball;
			ball.partner( 110, { } );
			ball.partner( 200, { 300.0f, 0.0f, 0.0f } );
			ball.runner( 200, { 100.0f, 0.0f, 0.0f } );
			ball.ball( 30, 100, 101, 100 );
			play_t taken( ball );

			const bool theirs = taken.m_states.size( ) == 1 && taken.tie( ).m_kind == tie_kind_t::keep &&
			                    taken.holds( taken.tie( ).m_block, elsewhere, true ) &&
			                    !taken.holds( taken.tie( ).m_block, elsewhere, true, true );
			if( !theirs )
				taken.m_run.print( "taken" );

			return theirs;
		}

		bool test_play_keep_touch( ) {
			return holds_until_off( ) && holds_until_as_far( ) && holds_until_taken( );
		}

		// it holds before the takeoff, then flies tick for tick with them.
		bool flies_with_them( ) {
			play_t late( catch_run( ) );

			// b 31, the runner's flight from 30 to the trip at 69.
			if( late.tie( ).m_kind != tie_kind_t::sync || late.tie( ).m_block != 31 ||
			    late.holds( 30, elsewhere, true ) )
				return false;

			// not on the ground at its takeoff, nor in the air somewhere else.
			for( int tick = 0; tick < 100; ++tick ) {
				if( !late.holds( 31, 28 ) || !late.holds( 31, elsewhere, false ) )
					return false;
			}

			// off the ground: tick for tick with them, from the first or second on.
			std::int32_t track{ 31 }, stood{ };

			for( std::int32_t runner = 32; runner <= 69; ++runner ) {
				if( late.holds( track, runner ) )
					++stood;
				else
					++track;
			}

			return stood <= 1 && track >= 68;
		}

		// with their newest command a tick behind the track, a runner as far as
		// the run's was then is on time, and one another tick behind isn't.
		bool allows_commands_behind( ) {
			play_t level( catch_run( ) );
			level.m_behind = 1;

			for( std::int32_t tick = 31; tick <= 68; ++tick ) {
				if( level.holds( tick, tick - 1 ) )
					return false;
			}

			play_t slow( catch_run( ) );
			slow.m_behind = 1;

			for( std::int32_t runner = 28; runner <= 40; ++runner )
				slow.next( moment_at( slow.m_run.m_demo.m_runner_moments, runner + 1 )->m_position, runner < 30 );

			return slow.holds( 43, 41 ) && !slow.holds( 43, 42 );
		}

		// a partner that is late goes at once; one that is ahead waits for them.
		bool waits_when_ahead( ) {
			play_t behind( catch_run( ) );
			behind.holds( 31, 45 );

			if( behind.holds( 31, 46 ) || behind.holds( 45, 46 ) || !behind.holds( 60, 46 ) )
				return false;

			// a hop on the way counts, off the way doesn't: it stands again.
			return !behind.holds( 47, moment_at( behind.m_run.m_demo.m_runner_moments, 48 )->m_position, true ) &&
			       behind.holds( 48, elsewhere, false );
		}

		// a hop before it that comes by there isn't that flight, wherever it began.
		bool ignores_earlier_hop( ) {
			tie_run_t hops;
			hops.partner( 200, { 0.0f, 600.0f, 0.0f } );
			hops.runner( 0, { 700.0f, 0.0f, 0.0f } );
			hops.runner( 10, { 775.0f, 0.0f, 60.0f } );
			hops.runner( 20, { 850.0f, 0.0f, 0.0f } );
			hops.runner( 30, { 850.0f, 0.0f, 0.0f } );
			hops.runner( 50, { 920.0f, 0.0f, 100.0f } );
			hops.runner( 69, { 980.0f, 0.0f, 20.0f } );
			hops.trip( hops.m_runner, { 2020.0f, 0.0f, 20.0f } );
			hops.runner( 90, { 2200.0f, 0.0f, 0.0f } );
			hops.runner( 200, { 2200.0f, 0.0f, 0.0f } );
			hops.flies( hops.m_runner, 1, 20 );
			hops.flies( hops.m_runner, 31, 90 );
			hops.pair( 50, -1 );
			play_t hop( hops );

			if( hop.tie( ).m_kind != tie_kind_t::sync || hop.tie( ).m_takeoff != 30 )
				return false;

			for( std::int32_t runner = 2; runner < 20; ++runner ) {
				if( !hop.holds( 31, runner ) )
					return false;
			}

			return !hop.holds( 31, { 890.0f, 60.0f, 60.0f }, false );
		}

		// a partner off the ground a tick after their takeoff: the tie is at that tick,
		// and only a runner who is late for their jump holds it there.
		bool holds_only_late_runner( std::int32_t gap ) {
			tie_run_t leaves = catch_run( );
			leaves.flies( leaves.m_partner, 31, 90 );
			play_t punctual( leaves ), tardy( leaves );
			punctual.m_behind = tardy.m_behind = gap;

			if( punctual.m_states.empty( ) || punctual.tie( ).m_kind != tie_kind_t::sync ||
			    punctual.tie( ).m_block != 30 ) {
				punctual.m_run.print( "leaves" );
				return false;
			}

			return !punctual.holds( 30, 30 - gap ) && tardy.holds( 30, 20 - gap );
		}

		// a hop onto a bridge right above their takeoff: landed on it, they aren't back.
		bool knows_they_landed_above( ) {
			tie_run_t up;
			up.partner( 200, { 0.0f, 600.0f, 0.0f } );
			up.runner( 31, { } );
			up.runner( 40, { 3.0f, 0.0f, 40.0f } );
			up.runner( 45, { 5.0f, 0.0f, 30.0f } );
			up.runner( 200, { 5.0f, 0.0f, 30.0f } );
			up.flies( up.m_runner, 31, 45 );
			up.pair( 40, -1 );
			up.carried( demos::carrier_kind_t::bridge, 46, 60 );
			play_t onto( up );

			if( onto.m_states.empty( ) || onto.tie( ).m_kind != tie_kind_t::sync || onto.tie( ).m_end < 44 ) {
				onto.m_run.print( "onto" );
				return false;
			}

			bool stands = true;

			for( std::int32_t runner = 31; runner <= 50; ++runner )
				stands = onto.holds( 44, runner );

			return !stands;
		}

		// one who jumped before it got there and waits at the end for the portal isn't waited for.
		bool goes_for_one_who_waits( ) {
			play_t early( catch_run( ) );
			early.m_speed   = 0.0f;
			const bool goes = !early.holds( 31, { 980.0f, 0.0f, 0.0f }, true ) && !early.holds( 60, { 980.0f, 0.0f, 0.0f }, true );

			play_t before( catch_run( ) );
			before.m_speed   = 0.0f;
			const bool waits = before.holds( 31, { 850.0f, 0.0f, 0.0f }, true );

			// nor is one who only comes by there.
			play_t     runs( catch_run( ) );
			const bool passes = runs.holds( 31, { 980.0f, 0.0f, 0.0f }, true );

			return goes && waits && passes;
		}

		bool test_play_sync( ) {
			// the flight itself, and how far behind they may be.
			if( !flies_with_them( ) || !allows_commands_behind( ) || !waits_when_ahead( ) || !ignores_earlier_hop( ) )
				return false;

			// they made the touch before it got there.
			play_t early( catch_run( ) );
			early.holds( 20, elsewhere, true, true );

			if( early.holds( 31, elsewhere, true ) )
				return false;

			// a takeoff right before the tie.
			for( const std::int32_t gap : { 0, 1 } ) {
				if( !holds_only_late_runner( gap ) )
					return false;
			}

			return knows_they_landed_above( ) && goes_for_one_who_waits( );
		}

		bool test_play_ready( ) {
			// the runner walks from 0 (their moment of 93) to 400 as the partner throws at 94,
			// with them at 14; taken at 120.
			tie_run_t run;
			run.partner( 200, { } );
			run.runner( 0, { } );
			run.runner( 93, { } );
			run.runner( 120, { 400.0f, 0.0f, 0.0f } );
			run.runner( 200, { 400.0f, 0.0f, 0.0f } );
			run.ball( 30, 100, 130, 120 );
			play_t play( run );

			if( play.tie( ).m_kind != tie_kind_t::ready || play.tie( ).m_block != 93 ||
			    !play.holds( 93, { -115.0f, 0.0f, 0.0f }, true ) || play.holds( 93, { -113.0f, 0.0f, 0.0f }, true ) ||
			    play.holds( 93, { 400.0f, 127.0f, 0.0f }, true ) || !play.holds( 93, { 529.0f, 0.0f, 0.0f }, true ) ||
			    play.holds( 92, elsewhere, true ) )
				return false;

			// they stand where the run's was moving off, are in the air there, or wait for it where it was taken.
			play.m_speed = 0.0f;
			return play.holds( 93, { }, true ) && !play.holds( 93, { }, false ) &&
			       !play.holds( 93, { 400.0f, 0.0f, 0.0f }, true );
		}

		bool test_play_did_without( ) {
			// past the partner's pair at 49, on to 2200.
			play_t play( trip_run( 30, 106 ) );

			// their next touch comes right as they land: past that one they are past both (Bridge Catch).
			play.m_run.m_demo.m_ties.push_back( play.tie( ) );
			play.m_run.m_demo.m_ties.back( ).m_touch.m_first = play.tie( ).m_landing + 1;

			// thrown somewhere by the partner's portal, they are past the way there, wherever the run's landed.
			play_t thrown( catch_run( ) );

			if( !thrown.holds( 31, elsewhere, true ) || thrown.holds( 31, { 2030.0f, 0.0f, 0.0f }, true ) )
				return false;

			// where the run's went before it too, nowhere, or in the air: not yet.
			return play.holds( 99, { 800.0f, 0.0f, 0.0f }, true ) && play.holds( 99, elsewhere, true ) &&
			       play.holds( 99, { 2100.0f, 0.0f, 0.0f }, false ) &&
			       !play.holds( 99, { 2100.0f, 0.0f, 0.0f }, true ) && !play.holds( 99, elsewhere, true );
		}

		// off the ground it can't stand.
		bool test_play_in_the_air( ) {
			play_t play( catch_run( ) );
			play.m_run.m_demo.m_on_ground[ 35 ] = false;

			return play.holds( 34, elsewhere, true ) && !play.holds( 35, elsewhere, true ) &&
			       play.holds( 36, elsewhere, true );
		}

		constexpr test_t tests[]{
		    { "partner relations play keep trips", test_play_keep_trips },
		    { "partner relations play beside", test_play_beside },
		    { "partner relations play keep touch", test_play_keep_touch },
		    { "partner relations play sync", test_play_sync },
		    { "partner relations play ready", test_play_ready },
		    { "partner relations play did without", test_play_did_without },
		    { "partner relations play in the air", test_play_in_the_air },
		};
	}

	// partner relation tests go here, in this file only.
	const add_tests_t add{ tests };
}
