#include "partner_gates_support.h"
#include "recorded_partner/partner_relations.h"
#include "recorded_partner/player_uses.h"
#include "recorded_partner/way_back.h"
#include "test_partner_run.h"
#include "test_support.h"
#include "tests.h"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

// a partner goes back in its run for a player who needs another try (docs/recorded_partner.md, "The player's next try").
namespace p2sr::tests {
	namespace {
		using recorded_partner::clock_save_t;
		using recorded_partner::done_by;
		using recorded_partner::fade_ticks;
		using recorded_partner::find_uses;
		using recorded_partner::follow_respawn;
		using recorded_partner::follow_t;
		using recorded_partner::follow_uses;
		using recorded_partner::follow_wait;
		using recorded_partner::keep_signs_before;
		using recorded_partner::need_rested;
		using recorded_partner::need_ticks;
		using recorded_partner::need_tried;
		using recorded_partner::need_waited;
		using recorded_partner::next_try_t;
		using recorded_partner::next_use;
		using recorded_partner::outcome_kind_t;
		using recorded_partner::partner_held_t;
		using recorded_partner::partner_outcome_t;
		using recorded_partner::rest_ticks;
		using recorded_partner::touch_t;
		using recorded_partner::unseen_ticks;
		using recorded_partner::way_phase_t;

		// ---- the run ------------------------------------------------------------------

		// the partner walks a unit a tick from 600 to 1499. its pair stands from 660 on, and it takes the first portal away
		// at 780. the runner goes through at 700, lands at 730 and walks on.
		constexpr std::int32_t run_end{ 1500 };
		constexpr std::int32_t first_up{ 650 };
		constexpr std::int32_t second_up{ 660 };
		constexpr std::int32_t trip_tick{ 700 };
		constexpr std::int32_t lands_on{ 730 };
		constexpr std::int32_t taken_down{ 780 };

		constexpr vector_t before_it{ 0.0f, 1000.0f, 0.0f };
		constexpr vector_t entry_at{ 0.0f, 500.0f, 0.0f };
		constexpr vector_t exit_at{ 1000.0f, 500.0f, 0.0f };
		constexpr vector_t behind_it{ 1400.0f, 1000.0f, 0.0f };
		constexpr vector_t elsewhere{ 3000.0f, 3000.0f, 0.0f };
		constexpr vector_t taken_to{ 3000.0f, 500.0f, 0.0f };

		vector_t runner_place( std::int32_t tick ) {
			if( tick < trip_tick )
				return before_it;

			if( tick < lands_on ) {
				const float into = static_cast< float >( tick - trip_tick ) / static_cast< float >( lands_on - trip_tick );

				return { exit_at.m_x + 400.0f * into, exit_at.m_y + 500.0f * into, 300.0f * into * ( 1.0f - into ) };
			}

			return { behind_it.m_x + static_cast< float >( tick - lands_on ), behind_it.m_y, 0.0f };
		}

		gate_t portal( const char* name, std::int32_t number, std::int32_t open, std::int32_t close, const vector_t& at ) {
			gate_t made   = gate( name, gate_kind_t::portal, open, close, at, 1 );
			made.m_portal = number;

			return made;
		}

		// what the runner touched, of a kind: the partner's pair unless told otherwise.
		touch_t touch_of( thing_kind_t kind, std::int32_t made = second_up, std::int32_t first = trip_tick ) {
			touch_t touch      = tie_at( kind, taken_down - 1, made ).m_touch;
			touch.m_first      = first;
			touch.m_last       = first + 1;
			touch.m_end        = taken_down;
			touch.m_gates[ 0 ] = portal( "one", 1, first_up, taken_down, entry_at );
			touch.m_gates[ 1 ] = portal( "two", 2, second_up, -1, exit_at );

			return touch;
		}

		std::vector< bool > stands_in_run( ) {
			std::vector< bool > stands( static_cast< std::size_t >( run_end ), true );
			std::fill( stands.begin( ) + trip_tick, stands.begin( ) + lands_on, false );

			return stands;
		}

		replay_demo_t try_run( const touch_t& touch, bool keeps ) {
			replay_demo_t demo = walking_run( );
			demo.m_robot       = robot_t::blue;

			for( std::int32_t tick = 700; tick < run_end; ++tick ) {
				demos::demo_usercmd_t command = demo.m_commands.back( );
				demos::demo_moment_t  moment  = demo.m_moments.back( );
				command.m_tick                = tick;
				moment.m_tick                 = tick;
				moment.m_position.m_x         = static_cast< float >( tick - 600 );
				demo.m_commands.push_back( command );
				demo.m_moments.push_back( moment );
			}

			for( std::int32_t tick = 600; tick < run_end; ++tick )
				demo.m_runner_moments.push_back( { tick, runner_place( tick ), { }, false } );

			demo.m_on_ground.assign( static_cast< std::size_t >( run_end ), true );
			demo.m_acts  = { first_up - 6, second_up - 6, taken_down - 6 };
			demo.m_gates = { touch.m_gates[ 0 ], touch.m_gates[ 1 ],
			                 portal( "one", 1, taken_down, -1, taken_to ) };
			find_uses( demo, { touch }, stands_in_run( ) );

			if( !keeps )
				return demo;

			tie_t tie   = tie_at( touch.m_kind, taken_down - 1, touch.m_made );
			tie.m_touch = touch;
			demo.m_ties = { tie };

			return demo;
		}

		// ---- and its game --------------------------------------------------------------

		// our server's tick with the partner on time at one of its run.
		constexpr std::int32_t on_run( std::int32_t tick ) {
			return tick + 400;
		}

		constexpr std::int32_t light_bridge{ 12 };

		struct try_rig_t : hold_rig_t {
			std::int32_t m_now{ 999 };  // the last tick played
			std::int32_t m_ends{ };
			std::int32_t m_turns{ };  // how often it set off for the runner
			bool         m_shoots{ true };
			bool         m_failed{ };
			std::int32_t m_was_at{ 600 };
			double       m_blocks_from{ -1.0 };  // a light bridge is in its way for three ticks of its track from there
			bool         m_flies{ };             // the game has it in the air
			float        m_falls{ };             // how deep it falls

			explicit try_rig_t( bool keeps, thing_kind_t kind = thing_kind_t::portals )
			    : try_rig_t( try_run( touch_of( kind ), keeps ) ) {
			}

			explicit try_rig_t( replay_demo_t demo ) : hold_rig_t( std::move( demo ), true, true ) {
				portal_world( *this, { 0.0f, 9000.0f, 0.0f }, { 1000.0f, 9000.0f, 0.0f }, true );
				m_entities[ 22 ].m_placed = false;
				m_entities[ 23 ].m_placed = false;
				set( 1, "m_hAttachedObject", -1 );
				set( 2, "m_hAttachedObject", -1 );
				at( before_it );
				m_replay.set_recovers( true );
				m_replay.start( 1000 );
			}

			way_phase_t phase( ) const {
				return m_replay.way_back( ).m_phase;
			}

			std::int32_t went( ) const {
				return static_cast< std::int32_t >( m_replay.way_counts( ).m_for_player );
			}

			// the runner stands there.
			void at( const vector_t& place ) {
				m_runner.m_position = place;
				m_runner.m_grounded = true;
			}

			void put_portal( std::int32_t index, const vector_t& place ) {
				m_entities[ static_cast< std::size_t >( index ) ].m_placed   = true;
				m_entities[ static_cast< std::size_t >( index ) ].m_position = place;
			}

			// what its shots make, each time its track comes to them. put past them it doesn't shoot.
			void shoot( ) {
				const std::int32_t is_at = static_cast< std::int32_t >( m_replay.track( ) );

				const bool plays   = m_shoots && is_at <= m_was_at + 2;
				const auto came_to = [ & ]( std::int32_t tick ) { return plays && m_was_at < tick && is_at >= tick; };

				if( came_to( first_up ) )
					put_portal( 22, entry_at );

				if( came_to( second_up ) )
					put_portal( 23, exit_at );

				if( came_to( taken_down ) )
					put_portal( 22, taken_to );

				m_was_at = is_at;
			}

			void tick( ) {
				++m_now;

				player_state_t player{ };
				player.m_position = m_now == 1000 ? vector_t{ } : m_moved_to;
				player.m_grounded = !m_flies;
				player.m_known    = true;
				m_replay.set_watched( m_runner );

				if( m_replay.fell( ) != body_reason_t::none && phase( ) == way_phase_t::none )
					player.m_position.m_z -= m_falls;

				const double beyond = m_replay.track( ) - m_blocks_from;
				m_in_way            = m_blocks_from >= 0.0 && beyond >= 0.0 && beyond <= 2.0 ? light_bridge : -1;

				const follow_t did = m_replay.follow( m_now, player );
				m_ends += did == follow_t::ended ? 1 : 0;
				m_failed = m_failed || did == follow_t::failed;
				shoot( );
			}

			void play( std::int32_t ticks ) {
				for( std::int32_t count = 0; count < ticks; ++count )
					tick( );
			}

			void play_until( std::int32_t server_tick ) {
				play( server_tick - m_now );
			}

			// ticks until it is in a phase; -1 when it isn't within a number of them.
			std::int32_t play_to( way_phase_t wanted, std::int32_t most ) {
				for( std::int32_t count = 1; count <= most; ++count ) {
					tick( );

					if( phase( ) == wanted )
						return count;
				}

				return -1;
			}

			// the runner through the pair, as fast as in the run.
			void go_through( ) {
				m_runner.m_grounded = false;
				m_runner.m_position = entry_at;
				tick( );
				m_runner.m_position = exit_at;
				tick( );
			}

			// and short of where the run landed: back to where they were.
			void miss( ) {
				go_through( );
				at( before_it );
			}

			void make_it( ) {
				go_through( );
				m_runner.m_position = { 1200.0f, 800.0f, 50.0f };
				play( 10 );
				at( behind_it );
			}
		};

		bool expect( bool passed, const char* what ) {
			if( !passed )
				std::printf( "    player uses: %s\n", what );

			return passed;
		}

		bool expect_number( std::int32_t got, std::int32_t wanted, const char* what ) {
			if( got != wanted )
				std::printf( "    player uses: %s: %d, not %d\n", what, got, wanted );

			return got == wanted;
		}

		// ---- the uses of a run ------------------------------------------------------------

		// from the landing before each to the one after it, without what the runner made themselves.
		bool test_found( ) {
			replay_demo_t demo = try_run( touch_of( thing_kind_t::portals ), false );
			touch_t       own  = touch_of( thing_kind_t::portals, -1, 650 );
			find_uses( demo,
			           { touch_of( thing_kind_t::bridge, 660, 800 ), own, touch_of( thing_kind_t::portals ),
			             touch_of( thing_kind_t::funnel, 660, 710 ) },
			           stands_in_run( ) );

			if( !expect_number( static_cast< std::int32_t >( demo.m_uses.size( ) ), 3, "its uses" ) )
				return false;

			const auto& uses = demo.m_uses;

			return expect( uses[ 0 ].m_touch.m_first == 700 && uses[ 1 ].m_touch.m_first == 710, "they aren't in order" ) &&
			       expect( uses[ 0 ].m_from == 600 && uses[ 0 ].m_landing == lands_on, "the first one's landing is wrong" ) &&
			       expect( uses[ 1 ].m_from == 600 && uses[ 1 ].m_landing == lands_on, "two of a flight land apart" ) &&
			       expect( uses[ 2 ].m_from == lands_on && uses[ 2 ].m_landing == 802, "the next one's landing is wrong" ) &&
			       expect_number( next_use( demo, -1 ), 0, "the next use of one who begins" ) &&
			       expect_number( next_use( demo, 700 ), 1, "the next use after the first" ) &&
			       expect_number( next_use( demo, 800 ), -1, "the next use after the last" ) &&
			       expect_number( done_by( demo, lands_on - 1 ), -1, "done before the landing" ) &&
			       expect_number( done_by( demo, lands_on ), 710, "done on the landing" );
		}

		player_state_t standing( const vector_t& place ) {
			player_state_t player{ };
			player.m_known    = true;
			player.m_grounded = true;
			player.m_position = place;

			return player;
		}

		// a run whose runner is where they began again from 900 on.
		replay_demo_t returning_run( ) {
			replay_demo_t demo = try_run( touch_of( thing_kind_t::portals ), false );

			for( demos::track_moment_t& moment : demo.m_runner_moments ) {
				if( moment.m_tick >= 900 )
					moment.m_position = before_it;
			}

			return demo;
		}

		// where the run comes by before and after a use, it stays as it was; elsewhere it says how far they are.
		bool test_used_to( ) {
			const replay_demo_t demo = returning_run( );
			next_try_t          next{ };
			follow_uses( demo, standing( before_it ), 800, next );
			const bool missed = next.m_used_to == -1;
			follow_uses( demo, standing( { 1500.0f, 1000.0f, 0.0f } ), 800, next );
			const bool past = next.m_used_to == trip_tick;
			follow_uses( demo, standing( before_it ), 800, next );
			const bool done = next.m_used_to == trip_tick;

			// near no part of it, or in the air, nothing changes either.
			follow_uses( demo, standing( elsewhere ), 800, next );
			player_state_t flies = standing( before_it );
			flies.m_grounded     = false;
			follow_uses( demo, flies, 800, next );

			return expect( missed, "a place the run comes to again is past the use" ) &&
			       expect( past, "one who is behind it isn't done with it" ) &&
			       expect( done, "a place the run was at before is before the use" ) &&
			       expect_number( next.m_used_to, trip_tick, "somewhere else they are done with" );
		}

		// one who fell back to where the run never came again isn't done with it, and that is a sign.
		bool test_fell_back( ) {
			const replay_demo_t demo = try_run( touch_of( thing_kind_t::portals ), false );
			next_try_t          next{ };
			next.m_used_to = trip_tick;
			follow_uses( demo, standing( before_it ), 800, next );

			return expect_number( next.m_used_to, -1, "back before it they are done with" ) &&
			       expect_number( need_ticks( next, second_up ), need_tried, "a fall back isn't a sign, it needs" );
		}

		// a landing the run comes by twice counts for one who touched it, but not from under it.
		bool test_landed( ) {
			replay_demo_t demo = try_run( touch_of( thing_kind_t::portals ), false );

			for( demos::track_moment_t& moment : demo.m_runner_moments ) {
				if( moment.m_tick < 650 )
					moment.m_position = behind_it;
			}

			next_try_t untouched{ };
			follow_uses( demo, standing( behind_it ), 800, untouched );
			next_try_t touched{ };
			touched.m_touched = true;
			vector_t under    = behind_it;
			under.m_z -= 100.0f;
			follow_uses( demo, standing( under ), 800, touched );
			const bool below = touched.m_used_to == -1;
			follow_uses( demo, standing( behind_it ), 800, touched );

			return expect_number( untouched.m_used_to, -1, "without a touch they are done with" ) &&
			       expect( below, "under the landing they are done with it" ) &&
			       expect_number( touched.m_used_to, trip_tick, "after a touch and the landing they are done with" );
		}

		// a respawn counts as the earliest time the run was there, one off its way as its beginning.
		bool test_respawn( ) {
			const replay_demo_t demo = returning_run( );
			next_try_t          start{ };
			next_try_t          off{ };
			next_try_t          behind{ };
			start.m_used_to = off.m_used_to = trip_tick;
			follow_respawn( demo, before_it, 950, start );
			follow_respawn( demo, elsewhere, 950, off );
			follow_respawn( demo, { 1560.0f, 1000.0f, 0.0f }, 950, behind );

			return expect_number( start.m_used_to, -1, "back at the start they are done with" ) &&
			       expect_number( off.m_used_to, -1, "off its way they are done with" ) &&
			       expect_number( behind.m_used_to, trip_tick, "back behind it they are done with" ) &&
			       expect_number( need_ticks( start, second_up ), need_tried, "a death isn't a sign, it needs" );
		}

		// a sign from before the thing was made isn't about it, and without one it slows down but never stops.
		bool test_needs( ) {
			next_try_t next{ };
			next.m_sign               = 640;
			const std::int32_t early  = need_ticks( next, second_up );
			next.m_tries              = 2;
			const std::int32_t slowed = need_ticks( next, second_up );
			next.m_sign               = second_up;

			return expect_number( early, need_waited, "with an old sign it needs" ) &&
			       expect_number( slowed, need_rested, "after two tries it needs" ) &&
			       expect_number( need_ticks( next, second_up ), need_tried, "with a new sign it needs" );
		}

		// a death or a fall back is a sign for every use of what was made by then, not only for the next one.
		bool test_sign_lasts( ) {
			const replay_demo_t demo = try_run( touch_of( thing_kind_t::portals ), false );
			next_try_t          next{ };
			follow_respawn( demo, before_it, 950, next );
			follow_uses( demo, standing( { 1500.0f, 1000.0f, 0.0f } ), 960, next );

			return expect_number( next.m_used_to, trip_tick, "past the use they are done with" ) &&
			       expect_number( need_ticks( next, 940 ), need_tried, "of a thing from before their death it needs" ) &&
			       expect_number( need_ticks( next, 955 ), need_waited, "of a thing made after their death it needs" );
		}

		// going back it makes some things anew, and the sign is about the others still.
		bool test_sign_kept( ) {
			next_try_t tried{ };
			next_try_t died{ };
			tried.m_sign = 950;
			died.m_lost  = 950;
			keep_signs_before( tried, 800 );
			keep_signs_before( died, 800 );

			return expect_number( need_ticks( tried, 660 ), need_tried, "tried, of a thing that stays it needs" ) &&
			       expect_number( need_ticks( died, 660 ), need_tried, "dead since, of a thing that stays it needs" ) &&
			       expect_number( need_ticks( tried, 800 ), need_waited, "tried, of a thing made anew it needs" ) &&
			       expect_number( need_ticks( died, 800 ), need_waited, "dead since, of a thing made anew it needs" );
		}

		// the run's runner died too, and came back where they had been before the use: as they do, nothing is open again.
		bool test_run_death( ) {
			replay_demo_t demo   = returning_run( );
			demo.m_runner_deaths = { 890 };
			next_try_t as_run{ };
			as_run.m_used_to = trip_tick;
			follow_respawn( demo, before_it, 950, as_run );

			// dead before they did what the run had done by its death, they need it all.
			next_try_t early{ };
			follow_respawn( demo, before_it, 950, early );

			// from the use into the death, with no landing.
			demo.m_runner_deaths = { trip_tick + 10 };
			next_try_t used{ };
			used.m_touched = true;
			follow_respawn( demo, before_it, 950, used );

			return expect_number( as_run.m_used_to, trip_tick, "after the run's death they are done with" ) &&
			       expect_number( need_ticks( as_run, second_up ), need_waited, "after the run's death it needs" ) &&
			       expect_number( early.m_used_to, -1, "after an earlier death they are done with" ) &&
			       expect_number( need_ticks( early, second_up ), need_tried, "after an earlier death it needs" ) &&
			       expect_number( used.m_used_to, trip_tick, "after a use into the run's death they are done with" );
		}

		// ---- only late --------------------------------------------------------------------

		// the pair stands until they went through, so however long they take, and whatever they do, it stays.
		bool test_late( ) {
			try_rig_t stands( true );
			stands.play( 20000 );
			const bool waits = stands.went( ) == 0 && stands.m_replay.track( ) == 779.0;
			stands.make_it( );
			stands.play( 900 );

			try_rig_t hops( true );

			for( std::int32_t count = 0; count < 4000; ++count ) {
				hops.at( { static_cast< float >( count % 80 ), 1000.0f, static_cast< float >( count % 40 ) } );
				hops.m_runner.m_grounded = count % 40 == 0;
				hops.tick( );
			}

			// another route: where the run never was, before they come to the exit's side without the pair.
			try_rig_t around( true );
			around.at( elsewhere );
			around.play( 3000 );

			return expect( waits, "it goes back for one who stands before it" ) &&
			       expect( stands.m_ends == 1 && stands.went( ) == 0, "it doesn't end with one who was late" ) &&
			       expect( hops.went( ) == 0, "it goes back for one who hops about" ) &&
			       expect( around.went( ) == 0, "it goes back for one on another route" );
		}

		// 2,000 ticks behind all the way, at the places of the run.
		bool test_behind( ) {
			try_rig_t rig( true );

			for( std::int32_t tick = 600; tick < run_end; ++tick ) {
				if( tick == 600 )
					rig.play( 2000 );

				if( tick == trip_tick )
					rig.go_through( );

				rig.at( runner_place( tick ) );
				rig.m_runner.m_grounded = tick < trip_tick || tick >= lands_on;
				rig.tick( );
			}

			rig.play( 900 );

			return expect( rig.went( ) == 0 && rig.m_ends == 1, "it goes back for one who is behind all the way" );
		}

		// made it by some way that nothing saw: behind the use they never need it.
		bool test_skipped( ) {
			try_rig_t rig( false );
			rig.at( { 1500.0f, 1000.0f, 0.0f } );
			rig.play( 3000 );

			return expect( rig.went( ) == 0 && rig.m_ends == 1, "it goes back for one who skipped it" );
		}

		// the partner's bridge, stood on twice with a floor in between, and then taken away.
		replay_demo_t twice_run( ) {
			const touch_t first  = touch_of( thing_kind_t::bridge );
			const touch_t second = touch_of( thing_kind_t::bridge, second_up, 760 );
			replay_demo_t demo   = try_run( first, true );
			tie_t         tie    = demo.m_ties[ 0 ];
			tie.m_touch          = second;
			demo.m_ties.push_back( tie );
			find_uses( demo, { first, second }, stands_in_run( ) );

			return demo;
		}

		void stand_on_bridge( try_rig_t& rig, const vector_t& place ) {
			rig.at( place );
			rig.set( 2, "m_hGroundEntity", light_bridge );
			rig.play( 20 );
			rig.set( 2, "m_hGroundEntity", -1 );
		}

		// off it once they have it still to come, however long that takes; and after the second time it goes.
		bool test_twice( ) {
			try_rig_t rig( twice_run( ) );
			rig.m_entities[ light_bridge ].m_class = "projected_wall_entity";
			rig.set( light_bridge, "m_hSourcePortal", 22 );
			rig.play( 400 );
			stand_on_bridge( rig, exit_at );

			// a jump off it, which lands a little later.
			rig.m_runner.m_grounded = false;
			rig.m_runner.m_position = { 1300.0f, 900.0f, 80.0f };
			rig.play( 15 );
			const bool flies = rig.m_replay.track( ) == 779.0;
			rig.at( behind_it );
			rig.play( 3000 );
			const bool waits = rig.m_replay.track( ) == 779.0 && rig.went( ) == 0;
			stand_on_bridge( rig, { 1430.0f, 1000.0f, 0.0f } );
			rig.play( 900 );

			return expect( flies, "it takes the bridge away as they jump off it for the first time" ) &&
			       expect( waits, "it takes the bridge away before the second time" ) &&
			       expect( rig.m_ends == 1 && rig.went( ) == 0, "after the second time it doesn't go" );
		}

		// ---- their next try -----------------------------------------------------------------

		// they used it, landed short, and it is gone: it goes back before its shot, and keeps it for them again.
		bool test_next_try( ) {
			try_rig_t rig( true );
			rig.play( 400 );
			rig.miss( );
			const std::int32_t on     = rig.play_to( way_phase_t::fades_out, 200 );
			const std::int32_t target = rig.m_replay.way_back( ).m_target;
			const bool         late   = rig.m_replay.track( ) > 780.0;
			rig.play( 600 );
			const bool keeps = rig.went( ) == 1 && rig.m_replay.track( ) == 779.0 && rig.phase( ) == way_phase_t::none;
			rig.make_it( );
			rig.play( 900 );

			return expect( on >= need_tried && on <= need_tried + 4, "it doesn't go back about 60 ticks after a miss" ) &&
			       expect( late, "its clock goes back before it is there" ) &&
			       expect_number( target, first_up - 6 - 12, "it goes back to" ) &&
			       expect( keeps, "it doesn't keep it for the second try" ) &&
			       expect( rig.went( ) == 1 && rig.m_ends == 1 && !rig.m_failed, "it doesn't end after the second try" );
		}

		// nobody touched it, and it is gone: only once they clearly wait there.
		bool test_never_touched( ) {
			try_rig_t rig( false );
			rig.play_until( on_run( taken_down ) );
			const std::int32_t on = rig.play_to( way_phase_t::fades_out, 600 );

			return expect( on >= need_waited && on <= need_waited + 2, "it doesn't go back after 300 ticks" );
		}

		bool test_ten_misses( ) {
			try_rig_t rig( true );
			rig.play( 200 );

			for( std::int32_t miss = 1; miss <= 10; ++miss ) {
				rig.miss( );
				rig.play( 600 );

				if( !expect_number( rig.went( ), miss, "after a miss it went back" ) ||
				    !expect( rig.m_replay.track( ) == 779.0, "it doesn't stand for the next try" ) )
					return false;
			}

			rig.make_it( );
			rig.play( 900 );

			return expect( rig.m_ends == 1 && rig.went( ) == 10, "it doesn't end after ten misses" );
		}

		// without a sign from them it slows down after two, but doesn't forget them.
		bool test_unused( ) {
			try_rig_t rig( false );
			rig.play_until( on_run( taken_down ) );
			rig.play( 2 * ( 300 + 200 ) + 250 );
			const std::int32_t two = rig.went( );
			rig.play( need_waited );
			const std::int32_t still = rig.went( );
			rig.play( need_rested );

			return expect_number( two, 2, "without a sign it went back" ) &&
			       expect_number( still, 2, "soon after its two tries it went back" ) &&
			       expect_number( rig.went( ), 3, "long after its two tries it went back" );
		}

		// they died and are back before it.
		bool test_death( ) {
			try_rig_t rig( false );
			rig.play_until( on_run( 900 ) );
			const std::int32_t before = rig.went( );
			rig.at( { 1500.0f, 1000.0f, 0.0f } );
			rig.play( 60 );
			rig.at( before_it );
			rig.m_replay.respawned( 0 );  // its own isn't theirs
			rig.m_replay.respawned( 1 );
			const std::int32_t on = rig.play_to( way_phase_t::fades_out, 200 );

			return expect_number( before, 0, "before their death it went back" ) &&
			       expect_number( on, need_tried, "after their death it goes back after" );
		}

		// one who hops on the spot, or hangs in the entry tube, waits as one who stands.
		bool test_waits_in_air( ) {
			try_rig_t hangs( false );
			hangs.play_until( on_run( 900 ) );
			hangs.at( { 0.0f, 900.0f, 60.0f } );
			hangs.m_runner.m_grounded = false;
			hangs.m_replay.respawned( 1 );
			const std::int32_t on = hangs.play_to( way_phase_t::fades_out, 200 );

			try_rig_t hops( false );
			hops.play_until( on_run( 900 ) );
			hops.m_replay.respawned( 1 );

			for( std::int32_t count = 0; count < need_tried + 5; ++count ) {
				hops.at( { 0.0f, 1000.0f, static_cast< float >( count % 30 ) } );
				hops.m_runner.m_grounded = count % 30 == 0;
				hops.tick( );
			}

			return expect_number( on, need_tried, "for one who hangs in the air it goes back after" ) &&
			       expect_number( hops.went( ), 1, "for one who hops it went back" );
		}

		// one who flies off, or is in the air after a touch, is no one who waits.
		bool test_flies_by( ) {
			player_state_t flies = standing( before_it );
			next_try_t     next{ };
			follow_wait( flies, next );
			flies.m_grounded = false;
			next.m_since     = 100;
			flies.m_position.m_z += 100.0f;
			follow_wait( flies, next );
			const bool near_it = next.m_since == 100;
			flies.m_position.m_z += 100.0f;
			follow_wait( flies, next );
			const bool away = next.m_since == -1;

			next.m_touching = true;
			follow_wait( flies, next );
			next.m_touching = false;
			follow_wait( flies, next );
			const bool uses = next.m_uses_it;
			follow_wait( standing( before_it ), next );

			return expect( near_it, "a hop begins the wait anew" ) && expect( away, "a flight goes on with the wait" ) &&
			       expect( uses, "in the air after a touch they don't use it" ) &&
			       expect( !next.m_uses_it, "on the ground again they still use it" );
		}

		// it went back for them and stands for a door that only they had opened. while they need its pair it waits. once
		// they got on without that, nobody needs it there: it goes on where it left, and ends its run.
		bool test_got_on( ) {
			replay_demo_t demo            = try_run( touch_of( thing_kind_t::portals ), false );
			link_t        door            = link_at( link_kind_t::gate, 640 );
			demo.m_links                  = { door };
			demo.m_outcomes               = { outcome( first_up, outcome_kind_t::portal, "one", 22, entry_at ) };
			demo.m_outcomes[ 0 ].m_portal = 1;

			try_rig_t rig( demo );
			rig.m_value = 1;
			rig.play_until( on_run( 900 ) );
			rig.m_value = 0;
			rig.m_replay.respawned( 1 );
			rig.play( 2000 );
			const bool waits = rig.went( ) == 1 && rig.m_replay.track( ) == 640.0 && rig.phase( ) == way_phase_t::none;
			rig.at( { 1500.0f, 1000.0f, 0.0f } );
			const std::int32_t on     = rig.play_to( way_phase_t::fades_out, 200 );
			const std::int32_t target = rig.m_replay.way_back( ).m_target;
			rig.play( 60 );
			const std::uint32_t missed = rig.m_replay.outcomes_missed( );
			rig.play( 900 );

			return expect( waits, "it doesn't stand at the door while they need it" ) &&
			       expect( on >= need_tried && on <= need_tried + 12, "it stands at the door for good" ) &&
			       expect( target >= 955 && target <= 962, "it doesn't go on where it left" ) &&
			       expect_number( static_cast< std::int32_t >( missed ), 0, "what it did before counts as missed" ) &&
			       expect( rig.went( ) == 1 && rig.m_ends == 1 && !rig.m_failed, "it doesn't end after that" );
		}

		// its own death in between doesn't keep it from going back for what they need.
		bool test_past_own_death( ) {
			replay_demo_t demo = try_run( touch_of( thing_kind_t::portals ), false );
			demo.m_deaths      = { 850 };
			try_rig_t rig( demo );
			rig.play_until( on_run( 950 ) );
			rig.m_replay.respawned( 1 );
			rig.play_to( way_phase_t::fades_out, 400 );
			const std::int32_t target = rig.m_replay.way_back( ).m_target;

			return expect( target > 600 && target < second_up, "past its own death it doesn't go back" );
		}

		partner_outcome_t shot_at( std::int32_t tick, std::int32_t number, const vector_t& at ) {
			partner_outcome_t made = outcome( tick, outcome_kind_t::portal, number == 1 ? "one" : "two", -1, at );
			made.m_portal          = number;

			return made;
		}

		// it waits at a door for a while, and shoots its portals.
		replay_demo_t door_run( const touch_t& touch, std::int32_t door, bool keeps ) {
			replay_demo_t demo = try_run( touch, keeps );
			demo.m_links       = { link_at( link_kind_t::gate, door ) };
			demo.m_outcomes    = { shot_at( first_up, 1, entry_at ), shot_at( second_up, 2, exit_at ),
			                       shot_at( taken_down, 1, taken_to ) };

			return demo;
		}

		// it left at about 960 for one who died, made the pair again, and the door is shut now.
		void stand_at_door( try_rig_t& rig ) {
			rig.m_value = 1;
			rig.play( 200 );
			rig.make_it( );
			rig.play_until( on_run( 900 ) );
			rig.m_value = 0;
			rig.at( before_it );
			rig.m_replay.respawned( 1 );
			rig.play( 2000 );
		}

		bool stands_at( const try_rig_t& rig, std::int32_t tick ) {
			return rig.m_replay.track( ) == static_cast< double >( tick ) && rig.phase( ) == way_phase_t::none;
		}

		// the pair is up again, and they are only late: at a door before its keep it waits for them, however long. once
		// they went through it goes on, but no further than to the shot that takes the pair down again.
		bool test_late_again( ) {
			try_rig_t rig( door_run( touch_of( thing_kind_t::portals ), 700, true ) );
			stand_at_door( rig );
			const bool waits = rig.went( ) == 1 && stands_at( rig, 700 ) && rig.m_entities[ 22 ].m_position.m_x == entry_at.m_x;
			rig.make_it( );
			const std::int32_t on     = rig.play_to( way_phase_t::fades_out, 200 );
			const std::int32_t target = rig.m_replay.way_back( ).m_target;
			rig.play( 900 );

			return expect( waits, "it leaves a pair they haven't used yet" ) &&
			       expect( on > 0, "it stands at the door once they used the pair" ) &&
			       expect_number( target, taken_down - 12, "with a portal to move again it goes on to" ) &&
			       expect( rig.m_entities[ 22 ].m_position.m_x == taken_to.m_x, "its portal isn't where its run has it" ) &&
			       expect( rig.went( ) == 1 && rig.m_ends == 1 && !rig.m_failed, "it doesn't end after moving it" );
		}

		// the same with a pair that its run never takes down, and that only our game had lost.
		bool test_late_for_lasting( ) {
			touch_t touch              = touch_of( thing_kind_t::portals );
			touch.m_end                = -1;
			touch.m_gates[ 0 ].m_close = -1;
			try_rig_t rig( door_run( touch, 700, false ) );
			stand_at_door( rig );
			const bool waits = rig.went( ) == 1 && stands_at( rig, 700 );
			rig.make_it( );

			return expect( waits, "it leaves a lasting pair they haven't used yet" ) &&
			       expect( rig.play_to( way_phase_t::fades_out, 200 ) > 0, "it stands at the door once they used that" );
		}

		// in the air from the door to past that shot, it can't make it again: the portal is placed for it.
		bool test_places_lost( ) {
			replay_demo_t demo = door_run( touch_of( thing_kind_t::portals ), 700, false );
			std::fill( demo.m_on_ground.begin( ) + 701, demo.m_on_ground.begin( ) + 800, false );
			demo.m_flights.push_back( { 700, 800, 0, 0 } );

			try_rig_t rig( demo );
			stand_at_door( rig );
			const bool        waits = stands_at( rig, 700 );
			const std::size_t lines = rig.m_signals.size( );
			rig.make_it( );
			rig.play( 200 );

			const auto placed = std::count_if( rig.m_signals.begin( ) + static_cast< std::ptrdiff_t >( lines ),
			                                   rig.m_signals.end( ), []( const std::string& line ) {
				                                   return line.find( "NewLocation" ) != std::string::npos;
			                                   } );

			return expect( waits, "it doesn't stand before its jump" ) &&
			       expect( rig.m_replay.track( ) > 950.0, "it doesn't go on over its jump" ) &&
			       expect_number( static_cast< std::int32_t >( placed ), 1, "portals placed for it" );
		}

		// a timed button of its that ran out since: it goes on to before that, and uses it again.
		bool test_timed_again( ) {
			constexpr std::int32_t button{ 9 };
			replay_demo_t          demo = try_run( touch_of( thing_kind_t::portals ), false );
			demo.m_links                = { link_at( link_kind_t::gate, 640 ) };
			demo.m_outcomes             = { outcome( 900, outcome_kind_t::use, "", button ) };
			demo.m_presses              = { press( 900, true, "", button ), press( 1100, false, "", button ) };

			try_rig_t rig( demo );
			rig.m_entities[ button ].m_class = "prop_button";
			rig.set( button, "m_nSequence", 0 );
			rig.m_value = 1;
			rig.play_until( on_run( 910 ) );
			rig.m_value = 0;
			rig.m_replay.respawned( 1 );
			rig.play( 500 );
			const bool waits = rig.went( ) == 1 && stands_at( rig, 640 );
			rig.at( { 1500.0f, 1000.0f, 0.0f } );
			rig.play_to( way_phase_t::fades_out, 200 );

			return expect( waits, "it doesn't stand at the door before its button" ) &&
			       expect_number( rig.m_replay.way_back( ).m_target, 888, "with a button that ran out it goes on to" );
		}

		// past the first use of the pair, they have a second one to come before it is taken away.
		bool test_still_theirs( ) {
			const touch_t first  = touch_of( thing_kind_t::portals );
			const touch_t second = touch_of( thing_kind_t::portals, second_up, 760 );
			replay_demo_t demo   = door_run( first, 750, false );
			find_uses( demo, { first, second }, stands_in_run( ) );

			try_rig_t rig( demo );
			stand_at_door( rig );
			const bool stands = stands_at( rig, 750 );
			rig.make_it( );
			rig.play( 600 );
			const bool waits = stands_at( rig, 750 );
			rig.at( { 1600.0f, 1000.0f, 0.0f } );
			const std::int32_t on = rig.play_to( way_phase_t::fades_out, 200 );

			return expect( stands, "it doesn't stand at the later door" ) &&
			       expect( waits, "it leaves the pair before their second use" ) &&
			       expect( on > 0, "it stands at the door after their second use" );
		}

		// it finishes the step it is in.
		bool test_finishes_step( ) {
			replay_demo_t demo = try_run( touch_of( thing_kind_t::portals ), true );
			demo.m_acts.push_back( 864 );
			std::fill( demo.m_on_ground.begin( ) + 865, demo.m_on_ground.begin( ) + 900, false );
			demo.m_flights.push_back( { 864, 900, 0, 0 } );
			try_rig_t rig( demo );
			rig.play( 180 );
			rig.miss( );
			rig.play_to( way_phase_t::fades_out, 400 );

			const double at = rig.m_replay.track( );

			// they needed it for longer than that by then.
			return expect( at >= 899.0 && at <= 902.0, "it doesn't go back as it lands from its jump" );
		}

		void give_cube( try_rig_t& rig ) {
			rig.m_entities[ 33 ].m_class  = "prop_weighted_cube";
			rig.m_entities[ 33 ].m_weapon = -1;
			rig.set( 1, "m_hAttachedObject", 33 );
		}

		// it carries a cube from 830 to 1000.
		replay_demo_t carrying_run( ) {
			replay_demo_t  demo = try_run( touch_of( thing_kind_t::portals ), true );
			partner_held_t held{ };
			held.m_entity = 33;
			held.m_from   = 830;
			held.m_to     = 1000;
			held.m_path.push_back( { 830, { 230.0f, 0.0f, 40.0f }, { }, { }, 0, 0, 830 } );
			demo.m_held.push_back( held );

			return demo;
		}

		// it left from the middle of a carry, and stands at a door that is shut now: once they are done with the pair it goes
		// on to its pickup, not to where it left.
		bool test_got_on_carry( ) {
			replay_demo_t demo = carrying_run( );
			demo.m_links       = { link_at( link_kind_t::gate, 640 ) };
			demo.m_ties        = { };

			try_rig_t rig( demo );
			give_cube( rig );
			rig.m_value = 1;
			rig.m_replay.hold( 850, 5000 );
			rig.play_until( on_run( 900 ) );
			rig.m_value = 0;
			rig.m_replay.respawned( 1 );
			rig.play_to( way_phase_t::fades_out, 400 );
			rig.set( 1, "m_hAttachedObject", -1 );
			rig.m_entities[ 33 ].m_position = { 230.0f, 0.0f, 0.0f };
			rig.play( 2000 );
			const bool waits = rig.went( ) == 1 && rig.m_replay.track( ) == 640.0;
			rig.at( { 1500.0f, 1000.0f, 0.0f } );
			rig.play_to( way_phase_t::fades_out, 200 );

			return expect( waits, "it doesn't stand at the door after leaving its carry" ) &&
			       expect_number( rig.m_replay.way_back( ).m_target, 830 - 6 - 1, "with a cube to pick up again it goes on to" );
		}

		// saved as it leaves the middle of a carry, and loaded as they don't need it any more: the cube lies there.
		bool test_carry_saved( ) {
			try_rig_t rig( carrying_run( ) );
			give_cube( rig );
			rig.m_replay.hold( 850, 5000 );
			rig.play( 180 );
			rig.miss( );
			rig.play_to( way_phase_t::fades_out, 400 );
			rig.set( 1, "m_hAttachedObject", -1 );
			recorded_partner::clock_save_t save{ };
			rig.m_replay.save_clock( save );
			rig.play( 5 );
			rig.m_replay.load_clock( save );
			rig.at( elsewhere );
			rig.m_signals.clear( );
			rig.play( 5 );
			const auto uses = std::count_if( rig.m_signals.begin( ), rig.m_signals.end( ), []( const std::string& line ) {
				return line.find( "\"Use\"" ) != std::string::npos;
			} );

			return expect( rig.phase( ) == way_phase_t::none && rig.m_replay.track( ) == 850.0, "loaded, it isn't on its run" ) &&
			       expect_number( static_cast< std::int32_t >( uses ), 1, "loaded, it takes its cube up" );
		}

		// it rests for its lost cube, leaves for them, and rests there again once they make it without it.
		bool test_rests_again( ) {
			try_rig_t rig( carrying_run( ) );
			give_cube( rig );
			rig.m_replay.hold( 850, 9000 );
			rig.play( 180 );
			rig.make_it( );
			rig.play( 100 );
			recorded_partner::clock_save_t save{ };
			rig.m_replay.save_clock( save );
			save.m_recovery.m_goals[ 0 ] = { 830, 4 };
			save.m_recovery.m_goal_count = 1;
			save.m_recovery.m_redo_until = 900;
			rig.m_replay.load_clock( save );
			rig.play( 10 );
			rig.m_entities[ 33 ] = { };
			rig.set( 1, "m_hAttachedObject", -1 );
			const bool     rests = rig.play_to( way_phase_t::rests, 200 ) > 0;
			const vector_t there = rig.m_moved_to;
			rig.at( before_it );
			const bool leaves = rig.play_to( way_phase_t::fades_out, 400 ) > 0;
			const auto ways   = rig.m_replay.way_counts( ).m_set_off;
			rig.put_portal( 22, entry_at );
			const bool again = rig.play_to( way_phase_t::rests, 100 ) > 0 && rig.m_replay.way_counts( ).m_set_off == ways;

			return expect( rests, "it doesn't rest for its cube" ) && expect( leaves, "it doesn't leave its rest for them" ) &&
			       expect( again && apart( rig.m_moved_to, there ) == 0.0f, "it doesn't rest where it did" );
		}

		// with a cube in its hands it finishes a carry it is on, but leaves from where it stands: it puts the cube down, and
		// takes it up again when it turns back.
		bool test_carries( ) {
			const replay_demo_t full = carrying_run( );

			try_rig_t stands( full );
			give_cube( stands );
			stands.m_replay.hold( 850, 5000 );
			stands.play( 180 );
			stands.miss( );
			stands.play_to( way_phase_t::fades_out, 400 );
			const bool leaves = stands.phase( ) == way_phase_t::fades_out && stands.m_replay.track( ) == 850.0;
			const bool puts   = stands.m_signals.back( ).find( "ForceDropPhysObjects" ) != std::string::npos;
			stands.set( 1, "m_hAttachedObject", -1 );
			stands.put_portal( 22, entry_at );
			stands.m_signals.clear( );
			stands.play( 60 );
			const bool takes_up = stands.phase( ) == way_phase_t::none && !stands.m_signals.empty( ) &&
			                      stands.m_signals.back( ).find( "\"Use\"" ) != std::string::npos;

			try_rig_t runs( full );
			give_cube( runs );
			runs.play( 240 );
			runs.miss( );
			runs.play_to( way_phase_t::fades_out, 400 );

			return expect( leaves, "from where it stands in a carry it doesn't go back" ) &&
			       expect( puts, "it doesn't put its cube down" ) &&
			       expect( takes_up, "turned back, it doesn't take its cube up again" ) &&
			       expect( runs.m_replay.track( ) >= 1000.0, "it leaves in the middle of a carry it is on" );
		}

		// a jump at 1000 that lands at 1030, with a bridge in its way at first.
		replay_demo_t jumping_run( const touch_t& touch ) {
			replay_demo_t demo = try_run( touch, false );
			std::fill( demo.m_on_ground.begin( ) + 1001, demo.m_on_ground.begin( ) + 1030, false );
			demo.m_flights.push_back( { 1000, 1030, 0, 0 } );

			return demo;
		}

		void block_jump( try_rig_t& rig ) {
			rig.m_entities[ light_bridge ].m_class = "projected_wall_entity";
			rig.m_blocks_from                      = 1010.0;
		}

		// while it is off its track nobody looks whether they wait: that begins anew.
		bool test_waits_anew( ) {
			try_rig_t rig( jumping_run( touch_of( thing_kind_t::portals ) ) );
			block_jump( rig );
			rig.at( elsewhere );
			rig.play_until( on_run( 1003 ) );
			rig.at( before_it );
			rig.m_replay.respawned( 1 );
			rig.m_flies = true;
			rig.play( 12 );
			const bool fell = rig.m_replay.fell( ) != body_reason_t::none;
			rig.at( elsewhere );
			rig.play( 100 );
			rig.m_blocks_from = -1.0;
			rig.at( before_it );
			rig.play( 5 );
			const bool on = rig.m_replay.fell( ) == body_reason_t::none;
			rig.m_flies   = false;
			rig.play( 40 );
			const std::int32_t soon = rig.went( );
			rig.play( need_tried );

			return expect( fell, "it doesn't fall" ) && expect( on, "it doesn't take its jump up again" ) &&
			       expect_number( soon, 0, "before they waited in a row it went back" ) &&
			       expect_number( rig.went( ), 1, "after they waited in a row it went back" );
		}

		// they used it as a step, and need that again while it rests elsewhere.
		bool test_body_from_rest( ) {
			touch_t touch = touch_of( thing_kind_t::body );
			touch.m_place = { 100.0f, 0.0f, 0.0f };
			try_rig_t rig( jumping_run( touch ) );
			block_jump( rig );
			rig.m_falls = 900.0f;
			rig.m_flies = true;
			rig.at( elsewhere );
			const bool rests = rig.play_to( way_phase_t::rests, 3000 ) > 0 && rig.went( ) == 0;
			rig.at( before_it );
			const std::int32_t on = rig.play_to( way_phase_t::fades_out, need_waited + 5 );
			rig.play( 60 );
			const bool goes = rig.phase( ) == way_phase_t::none && rig.m_replay.track( ) < 780.0;

			return expect( rests, "it doesn't rest" ) && expect( on >= need_waited && rig.went( ) == 1, "it stays at its rest" ) &&
			       expect( goes, "it doesn't play on for them" );
		}

		// its run was over, and they miss the last one.
		bool test_after_end( ) {
			try_rig_t rig( false );
			rig.at( elsewhere );
			rig.play( 1000 );
			const bool ended = rig.m_ends == 1 && rig.went( ) == 0;
			rig.at( before_it );
			const std::int32_t on = rig.play_to( way_phase_t::fades_out, need_waited + 5 );
			rig.play( 100 );
			const bool goes = rig.phase( ) == way_phase_t::none && rig.m_replay.track( ) < 780.0;
			rig.at( { 1500.0f, 1000.0f, 0.0f } );
			rig.play( 1000 );

			return expect( ended, "its run doesn't end" ) && expect( on > 0, "after its end it doesn't go back" ) &&
			       expect( goes, "it doesn't play on from there" ) && expect_number( rig.m_ends, 1, "its end was told" );
		}

		// ---- they make it after all ------------------------------------------------------------

		// it sets off after a miss, and they are past it a number of ticks later: it goes on where it was.
		bool turns_back( std::int32_t ticks, const char* what ) {
			try_rig_t rig( true );
			rig.play( 200 );
			rig.miss( );
			rig.play_to( way_phase_t::fades_out, 200 );
			const double   left  = rig.m_replay.track( );
			const vector_t place = rig.m_moved_to;
			rig.play( ticks );
			const bool on_way = rig.phase( ) != way_phase_t::none;
			rig.at( { 1500.0f, 1000.0f, 0.0f } );
			rig.play_to( way_phase_t::none, 200 );
			// the tick it is there it plays on.
			const bool there = rig.m_shown && rig.m_replay.track( ) >= left && rig.m_replay.track( ) <= left + 1.0 &&
			                   apart( rig.m_moved_to, place ) <= 1.0f;
			const bool redo = rig.m_replay.redo_until( ) >= 0;
			rig.play( 900 );

			return expect( on_way && there, what ) && expect( !redo, "a part of its run comes again" ) &&
			       expect( rig.m_ends == 1 && !rig.m_failed && rig.went( ) == 1, "it doesn't end after turning back" );
		}

		bool test_makes_it( ) {
			return turns_back( 3, "it doesn't stay, not gone yet" ) &&
			       turns_back( fade_ticks + 2, "it doesn't turn back, unseen" ) &&
			       turns_back( fade_ticks + unseen_ticks + 5, "it doesn't turn back, as it comes in" );
		}

		// on foot, over the ground of its run, it walks back to where it left, all the way or from its first look on.
		bool walks_back( std::int32_t ticks, const char* what ) {
			const demos::robot_track_t own{ };
			replay_demo_t              demo = try_run( touch_of( thing_kind_t::portals ), true );
			build_ways( demo, &own, nullptr, nullptr );

			try_rig_t rig( std::move( demo ) );
			rig.m_solids = { { 0, { -5000.0f, -5000.0f, -64.0f }, { 5000.0f, 5000.0f, 0.0f } } };
			rig.play( 200 );
			rig.miss( );
			rig.play_to( way_phase_t::looks, 200 );
			const double   left  = rig.m_replay.track( );
			const vector_t place = rig.m_moved_to;
			rig.play( ticks );
			const float went = apart( rig.m_moved_to, place );
			rig.at( { 1500.0f, 1000.0f, 0.0f } );
			float step = 0.0f;

			for( std::int32_t count = 0; count < 200 && rig.phase( ) != way_phase_t::none; ++count ) {
				const vector_t before = rig.m_moved_to;
				rig.tick( );
				step = std::max( step, apart( before, rig.m_moved_to ) );
			}

			const bool there = rig.m_replay.track( ) >= left && rig.m_replay.track( ) <= left + 1.0 &&
			                   apart( rig.m_moved_to, place ) <= 1.0f;

			return expect( ( ticks > 10 ) == ( went > 50.0f ), "it doesn't walk for them" ) && expect( there, what ) &&
			       expect( rig.m_fades == 0 && !rig.m_pops && step <= 3.0f, "it isn't on foot all the way" ) &&
			       expect( rig.m_replay.redo_until( ) < 0, "a part of its run comes again" );
		}

		bool test_walks_back( ) {
			return walks_back( 0, "it doesn't stay" ) && walks_back( 30, "it doesn't walk back" );
		}

		// a savestate made on foot has it where it left, not on its way: it waits for them anew and sets off again.
		bool test_walk_saved( ) {
			const demos::robot_track_t own{ };
			replay_demo_t              demo = try_run( touch_of( thing_kind_t::portals ), true );
			build_ways( demo, &own, nullptr, nullptr );

			try_rig_t rig( std::move( demo ) );
			rig.m_solids = { { 0, { -5000.0f, -5000.0f, -64.0f }, { 5000.0f, 5000.0f, 0.0f } } };
			rig.play( 200 );
			rig.miss( );
			rig.play_to( way_phase_t::looks, 200 );
			const vector_t place = rig.m_moved_to;
			clock_save_t   save;
			rig.play( 30 );
			const bool walks = rig.phase( ) == way_phase_t::walks && apart( rig.m_moved_to, place ) > 50.0f;
			rig.m_replay.save_clock( save );
			const std::int32_t now = rig.m_now;
			rig.play( 5 );
			rig.m_replay.load_clock( save );
			rig.m_now = now;
			rig.tick( );
			const bool back = apart( rig.m_moved_to, place ) <= 3.0f && rig.phase( ) == way_phase_t::none;

			return expect( walks, "it doesn't walk for them" ) && expect( back, "a load doesn't have it where it left" ) &&
			       expect( rig.play_to( way_phase_t::walks, need_waited + 60 ) > 0, "it doesn't set off after a load" );
		}

		// what they need is there again.
		bool test_comes_back( ) {
			try_rig_t rig( true );
			rig.play( 200 );
			rig.miss( );
			rig.play_to( way_phase_t::fades_out, 200 );
			rig.put_portal( 22, entry_at );
			rig.play( 100 );

			return expect( rig.m_replay.track( ) > 780.0 && rig.phase( ) == way_phase_t::none,
			               "it goes back for what is there again" );
		}

		// ---- what is there ----------------------------------------------------------------------

		// how often it goes back for one who waits before a use of a kind, in a game as told.
		template < typename world_t >
		std::int32_t went_for( const touch_t& touch, world_t world ) {
			try_rig_t rig( try_run( touch, false ) );
			world( rig );
			rig.play_until( on_run( 1190 ) );

			return rig.went( );
		}

		touch_t gate_touch( ) {
			touch_t touch                  = touch_of( thing_kind_t::gate );
			touch.m_gates[ 0 ]             = link_at( link_kind_t::gate ).m_gates[ 0 ];
			touch.m_gates[ 1 ].m_name[ 0 ] = 0;

			return touch;
		}

		bool test_gate_there( ) {
			const std::int32_t open = went_for( gate_touch( ), []( try_rig_t& rig ) { rig.m_value = 1; } );
			const std::int32_t shut = went_for( gate_touch( ), []( try_rig_t& rig ) { rig.m_value = 0; } );
			const std::int32_t lost = went_for( gate_touch( ), []( try_rig_t& rig ) { rig.m_field = nullptr; } );

			return expect_number( open, 0, "for an open door it went back" ) &&
			       expect_number( shut, 1, "for a shut door it went back" ) &&
			       expect_number( lost, 0, "for a door it can't read it went back" );
		}

		bool test_object_there( ) {
			touch_t touch    = touch_of( thing_kind_t::object );
			touch.m_entity   = 33;
			const auto there = []( try_rig_t& rig ) { rig.m_entities[ 33 ].m_class = "prop_weighted_cube"; };
			const auto other = []( try_rig_t& rig ) { rig.m_entities[ 33 ].m_class = "prop_dynamic"; };

			return expect_number( went_for( touch, there ), 0, "for a cube that is there it went back" ) &&
			       expect_number( went_for( touch, other ), 1, "for a cube that is gone it went back" );
		}

		bool test_body_there( ) {
			touch_t gone = touch_of( thing_kind_t::body );
			gone.m_place = { 100.0f, 0.0f, 0.0f };
			touch_t ends = gone;
			ends.m_end   = -1;
			ends.m_place = { 899.0f, 0.0f, 0.0f };

			try_rig_t rig( try_run( ends, false ) );
			rig.play( 1000 );
			const std::int32_t before = rig.went( );
			rig.play( 1000 );

			return expect_number( went_for( gone, []( try_rig_t& ) {} ), 1, "for its body that left it went back" ) &&
			       expect_number( rig.went( ), before, "for its body that is there it went back" );
		}

		// its pair is up all the time, the first portal at x.
		void pair_at( try_rig_t& rig, float x ) {
			rig.m_shoots = false;
			rig.put_portal( 22, { x, entry_at.m_y, 0.0f } );
			rig.put_portal( 23, exit_at );
		}

		// a pair a little beside the run's serves, and one much further doesn't.
		bool test_pair_there( ) {
			const touch_t touch = touch_of( thing_kind_t::bridge );

			return expect_number( went_for( touch, []( try_rig_t& rig ) { pair_at( rig, 20.0f ); } ), 0, "for a pair beside the run's it went back" ) &&
			       expect_number( went_for( touch, []( try_rig_t& rig ) { pair_at( rig, 400.0f ); } ), 1, "for a pair elsewhere it went back" );
		}

		// ---- a keep about a pair that is gone -------------------------------------------------------

		// the pair fizzles after it went back, before they used it: it doesn't keep nothing for good.
		bool test_kept_pair_gone( ) {
			try_rig_t rig( true );
			rig.play( 200 );
			rig.m_entities[ 22 ].m_placed = false;
			rig.play( 900 );
			const bool again = rig.went( ) >= 1 && rig.m_entities[ 22 ].m_placed && rig.m_replay.track( ) == 779.0;
			rig.make_it( );
			rig.play( 900 );

			return expect( again, "it doesn't make the pair it stands for again" ) &&
			       expect( rig.m_ends == 1, "it stands for a pair that was gone, for good" );
		}

		// ---- off, and savestates ------------------------------------------------------------------------

		bool test_off( ) {
			try_rig_t rig( true );
			rig.m_replay.set_recovers( false );
			rig.play( 200 );
			rig.miss( );
			rig.m_replay.respawned( 1 );
			rig.play( 3000 );

			return expect( rig.went( ) == 0 && rig.m_ends == 1 && rig.m_fades == 0, "off, it goes back" );
		}

		// saved a number of ticks after the miss, played on and loaded: they make it, and it gets to its end.
		bool loads_at( std::int32_t ticks, const char* what ) {
			try_rig_t rig( true );
			rig.play( 200 );
			rig.miss( );
			rig.play( ticks );

			clock_save_t save{ };
			rig.m_replay.save_clock( save );
			const std::vector< server_entity_t > entities = rig.m_entities;
			const std::int32_t                   now      = rig.m_now;
			rig.play( 150 );
			rig.m_replay.load_clock( save );
			rig.m_entities   = entities;
			rig.m_now        = now;
			rig.m_was_at     = static_cast< std::int32_t >( rig.m_replay.track( ) );
			const bool there = rig.m_shown && rig.phase( ) == way_phase_t::none;
			rig.play( 800 );
			const bool keeps = rig.m_replay.track( ) == 779.0;
			rig.make_it( );
			rig.play( 900 );

			return expect( there && keeps && rig.m_shown && rig.m_ends == 1 && !rig.m_failed, what );
		}

		bool test_savestates( ) {
			const std::int32_t gone = need_tried + 5 + fade_ticks;

			return loads_at( 20, "saved after the miss" ) && loads_at( need_tried + 8, "saved as it fades out" ) &&
			       loads_at( gone + 2, "saved unseen" ) && loads_at( gone + unseen_ticks + 5, "saved as it fades in" ) &&
			       loads_at( gone + unseen_ticks + fade_ticks + 40, "saved as it does that part again" );
		}

		// it set off after its run's end, and is put far back, unseen.
		void set_off_after_end( try_rig_t& rig ) {
			rig.at( elsewhere );
			rig.play( 1000 );
			rig.at( before_it );
			rig.play_to( way_phase_t::unseen, need_waited + 100 );
		}

		// whatever cuts its way short then, it stands where its run ended.
		bool test_end_cut_short( ) {
			try_rig_t loads( false );
			set_off_after_end( loads );
			const float  far = loads.m_moved_to.m_x;
			clock_save_t save{ };
			loads.m_replay.save_clock( save );
			loads.play( 3 );
			loads.m_replay.load_clock( save );
			loads.at( { 1500.0f, 1000.0f, 0.0f } );
			loads.play( 100 );

			try_rig_t exact( false );
			set_off_after_end( exact );
			exact.m_replay.keep_in_step( true );
			exact.play( 5 );

			return expect( far < 100.0f, "it isn't on its way" ) &&
			       expect( loads.m_moved_to.m_x > 890.0f && loads.m_shown, "loaded, it stays far from its end" ) &&
			       expect( exact.m_moved_to.m_x > 890.0f && exact.m_shown, "in Exact, it stays far from its end" );
		}

		constexpr test_t tests[]{
		    { "partner player uses found", test_found },
		    { "partner player uses used to", test_used_to },
		    { "partner player uses fell back", test_fell_back },
		    { "partner player uses landed", test_landed },
		    { "partner player uses respawn", test_respawn },
		    { "partner player uses needs", test_needs },
		    { "partner player uses sign lasts", test_sign_lasts },
		    { "partner player uses sign kept", test_sign_kept },
		    { "partner player uses run death", test_run_death },
		    { "partner player uses twice", test_twice },
		    { "partner player uses carries", test_carries },
		    { "partner player uses carry saved", test_carry_saved },
		    { "partner player uses rests again", test_rests_again },
		    { "partner player uses waits anew", test_waits_anew },
		    { "partner player uses body from rest", test_body_from_rest },
		    { "partner player uses end cut short", test_end_cut_short },
		    { "partner player uses late", test_late },
		    { "partner player uses behind", test_behind },
		    { "partner player uses skipped", test_skipped },
		    { "partner player uses next try", test_next_try },
		    { "partner player uses never touched", test_never_touched },
		    { "partner player uses ten misses", test_ten_misses },
		    { "partner player uses unused", test_unused },
		    { "partner player uses death", test_death },
		    { "partner player uses waits in the air", test_waits_in_air },
		    { "partner player uses flies by", test_flies_by },
		    { "partner player uses got on", test_got_on },
		    { "partner player uses got on, carry", test_got_on_carry },
		    { "partner player uses past own death", test_past_own_death },
		    { "partner player uses late again", test_late_again },
		    { "partner player uses late for lasting", test_late_for_lasting },
		    { "partner player uses places lost", test_places_lost },
		    { "partner player uses timed again", test_timed_again },
		    { "partner player uses still theirs", test_still_theirs },
		    { "partner player uses finishes step", test_finishes_step },
		    { "partner player uses after end", test_after_end },
		    { "partner player uses makes it", test_makes_it },
		    { "partner player uses walks back", test_walks_back },
		    { "partner player uses walk saved", test_walk_saved },
		    { "partner player uses comes back", test_comes_back },
		    { "partner player uses gate", test_gate_there },
		    { "partner player uses object", test_object_there },
		    { "partner player uses body", test_body_there },
		    { "partner player uses pair", test_pair_there },
		    { "partner player uses kept pair", test_kept_pair_gone },
		    { "partner player uses off", test_off },
		    { "partner player uses savestates", test_savestates },
		};
	}

	// tests of the player's next try go here, in this file only.
	test_table_t partner_player_uses_tests( ) noexcept {
		return make_table( tests );
	}
}
