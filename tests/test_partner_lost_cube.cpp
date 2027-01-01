#include "partner_gates_support.h"
#include "recorded_partner/outcomes.h"
#include "test_partner_run.h"
#include "test_support.h"
#include "tests.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// a partner whose cube is lost, or whose own work is undone (docs/recorded_partner.md, "Recoveries").
namespace p2sr::tests {
	namespace {
		using recorded_partner::clock_save_t;
		using recorded_partner::cue_after;
		using recorded_partner::follow_t;
		using recorded_partner::lost_ticks;
		using recorded_partner::offset_by;
		using recorded_partner::outcome_kind_t;
		using recorded_partner::partner_drop_t;
		using recorded_partner::partner_fall_t;
		using recorded_partner::partner_held_t;
		using recorded_partner::partner_outcome_t;
		using recorded_partner::rest_ticks;
		using recorded_partner::way_phase_t;

		constexpr std::int32_t run_end{ 1400 };
		constexpr std::int32_t cube{ 33 };
		constexpr std::int32_t next_cube{ 45 };
		constexpr std::int32_t button{ 9 };

		// ---- the run ------------------------------------------------------------------

		// it takes the cube where it lies at 640 and lets go of it at 760, onto a place beside its way.
		constexpr std::int32_t taken{ 640 };
		constexpr std::int32_t let_go{ 760 };
		constexpr std::int32_t at_rest{ 800 };
		constexpr std::int32_t waits_at{ 637 };  // before it presses for it at 638
		constexpr vector_t     lies_at{ 80.0f, 0.0f, 40.0f };
		constexpr vector_t     rests_at{ 240.0f, 150.0f, 0.0f };

		demos::demo_moment_t moment( std::int32_t tick, const vector_t& at ) {
			return { tick, at, { }, { }, 0, 0, tick };
		}

		void press_use( replay_demo_t& demo, std::int32_t tick ) {
			for( demos::demo_usercmd_t& command : demo.m_commands ) {
				if( command.m_tick == tick )
					command.m_command.m_buttons |= sdk::IN_USE;
			}
		}

		// a unit a tick from 600 on, on the ground.
		replay_demo_t long_run( ) {
			replay_demo_t demo = walking_run( );
			demo.m_robot       = robot_t::blue;

			for( std::int32_t tick = 700; tick < run_end; ++tick ) {
				demos::demo_usercmd_t command = demo.m_commands.back( );
				demos::demo_moment_t  place   = demo.m_moments.back( );
				command.m_tick                = tick;
				place.m_tick                  = tick;
				place.m_position.m_x          = static_cast< float >( tick - 600 );
				demo.m_commands.push_back( command );
				demo.m_moments.push_back( place );
			}

			demo.m_on_ground.assign( static_cast< std::size_t >( run_end ), true );

			return demo;
		}

		// it carries the cube from one place and tick to another.
		void add_carry( replay_demo_t& demo, std::int32_t from, const vector_t& at, std::int32_t to, std::int32_t rests,
		                const vector_t& rest ) {
			press_use( demo, from - 2 );
			press_use( demo, to - 2 );
			demo.m_outcomes.push_back( outcome( from, outcome_kind_t::pickup, "", cube, at ) );
			demo.m_outcomes.push_back( outcome( to, outcome_kind_t::drop, "", cube, rest ) );

			partner_held_t held{ };
			held.m_entity = cube;
			held.m_from   = from;
			held.m_to     = to;
			held.m_path.push_back( moment( from, at ) );

			for( std::int32_t tick = from + 10; tick < to; ++tick )
				held.m_path.push_back( moment( tick, { static_cast< float >( tick - 600 ) + 40.0f, 0.0f, 40.0f } ) );

			demo.m_held.push_back( held );

			partner_drop_t drop{ };
			drop.m_entity = cube;
			drop.m_from   = to;
			drop.m_to     = rests;
			drop.m_check  = rests + 10;
			drop.m_path   = { held.m_path.back( ), moment( rests - 5, rest ), moment( rests, rest ) };
			demo.m_drops.push_back( drop );
		}

		replay_demo_t cube_run( ) {
			replay_demo_t demo = long_run( );
			add_carry( demo, taken, lies_at, let_go, at_rest, rests_at );

			return demo;
		}

		// ---- and its game -----------------------------------------------------------------

		// the game takes and drops what is near, as its use key or the client's lines say.
		struct cube_rig_t : hold_rig_t {
			std::int32_t  m_now{ 999 };  // our server's last tick
			std::int32_t  m_ends{ };
			std::int32_t  m_hand{ -1 };  // what it holds
			std::size_t   m_read{ };     // of the client's lines
			std::uint32_t m_buttons{ };
			std::int32_t  m_presses{ };      // of use, by its commands
			vector_t      m_was_held_at{ };  // the runner's cube, the last time they had it

			explicit cube_rig_t( replay_demo_t demo = cube_run( ) ) : hold_rig_t( std::move( demo ), true, true ) {
				portal_world( *this, { 0.0f, 2000.0f, 0.0f }, { 1000.0f, 2000.0f, 0.0f }, true );
				set( 1, "m_hAttachedObject", -1 );
				set( 2, "m_hAttachedObject", -1 );
				put_cube( cube, lies_at );
				m_runner.m_position = { 3000.0f, 3000.0f, 0.0f };
				m_replay.set_recovers( true );
				m_replay.start( 1000 );
			}

			void put_cube( std::int32_t index, const vector_t& at ) {
				server_entity_t made{ };
				made.m_class    = "prop_weighted_cube";
				made.m_position = at;
				made.m_weapon   = -1;
				put_entity( *this, index, made );
			}

			void dissolve( std::int32_t index ) {
				put_entity( *this, index, { } );

				if( m_hand == index )
					hold( -1 );
			}

			void hold( std::int32_t index ) {
				m_hand = index;
				set( 1, "m_hAttachedObject", index );
			}

			void runner_takes( std::int32_t index ) {
				set( 2, "m_hAttachedObject", index );
			}

			vector_t in_hand( ) const {
				return { m_moved_to.m_x + 40.0f, m_moved_to.m_y, 40.0f };
			}

			// the nearest cube to a place that nobody holds.
			void grab( const vector_t& place ) {
				std::int64_t runners{ -1 };
				read_field( this, 2, "m_hAttachedObject", runners );

				for( const std::int32_t index : { cube, next_cube } ) {
					const bool free = entity_exists( index ) && index != runners;

					if( m_hand < 0 && free && apart( m_entities[ index ].m_position, place ) < 90.0f )
						hold( index );
				}
			}

			// what the client had the game do since the last tick.
			void read_lines( ) {
				for( ; m_read < m_signals.size( ); ++m_read ) {
					if( m_signals[ m_read ].find( "ForceDropPhysObjects" ) != std::string::npos )
						hold( -1 );
					else if( m_signals[ m_read ].find( "\"Use\"" ) != std::string::npos )
						grab( in_hand( ) );
				}
			}

			void tick( ) {
				++m_now;

				const std::uint32_t buttons = command( m_now ).m_buttons;
				const bool          uses    = ( buttons & ~m_buttons & sdk::IN_USE ) != 0;
				m_buttons                   = buttons;
				m_presses += uses ? 1 : 0;

				if( uses && m_hand >= 0 )
					hold( -1 );
				else if( uses )
					grab( in_hand( ) );

				player_state_t player{ };
				player.m_position = m_now == 1000 ? vector_t{ } : m_moved_to;
				player.m_grounded = true;
				player.m_known    = true;
				m_replay.set_watched( m_runner );
				m_ends += m_replay.follow( m_now, player ) == follow_t::ended ? 1 : 0;
				read_lines( );

				if( m_hand >= 0 )
					m_entities[ m_hand ].m_position = in_hand( );
			}

			void play( std::int32_t ticks ) {
				for( std::int32_t count = 0; count < ticks; ++count )
					tick( );
			}

			// until its track is at a tick; false when that takes longer than a number of ticks.
			bool play_to( std::int32_t track, std::int32_t most = 2000 ) {
				for( std::int32_t count = 0; count < most; ++count ) {
					if( m_replay.whole_tick( ) == track && m_replay.way_back( ).m_phase == way_phase_t::none )
						return true;

					tick( );
				}

				return false;
			}

			std::int32_t tries( ) const {
				return static_cast< std::int32_t >( m_replay.way_counts( ).m_tries );
			}

			bool stands_for( body_reason_t reason, std::int32_t track ) const {
				return m_replay.stand( ) == reason && m_replay.whole_tick( ) == track;
			}

			std::size_t lines_with( const char* text ) const {
				return static_cast< std::size_t >(
				    std::count_if( m_signals.begin( ), m_signals.end( ),
				                   [ & ]( const std::string& line ) { return line.find( text ) != std::string::npos; } ) );
			}
		};

		bool expect( bool passed, const char* what ) {
			if( !passed )
				std::printf( "    lost cube: %s\n", what );

			return passed;
		}

		bool expect_number( std::int32_t got, std::int32_t wanted, const char* what ) {
			if( got != wanted )
				std::printf( "    lost cube: %s: %d, not %d\n", what, got, wanted );

			return got == wanted;
		}

		bool finishes( cube_rig_t& rig, const char* what ) {
			rig.play( 1200 );

			return expect( rig.m_ends == 1, what );
		}

		// ---- a lost cube -------------------------------------------------------------------

		// its cube dissolves in its hands, and the next one comes under another index 300 ticks later.
		bool test_next_cube( ) {
			cube_rig_t rig;
			rig.play_to( 680 );
			const bool        had   = rig.m_hand == cube;
			const std::size_t relay = rig.lines_with( "AddOutput" );
			rig.dissolve( cube );
			rig.play( 300 );
			const bool waits = rig.stands_for( body_reason_t::object, waits_at );
			rig.put_cube( next_cube, lies_at );
			rig.play_to( 700 );
			const bool takes = rig.m_hand == next_cube;
			const auto again = static_cast< std::int32_t >( rig.lines_with( "AddOutput" ) - relay );

			return expect( had, "it doesn't take the first one" ) && expect( waits, "it doesn't stand for the next one" ) &&
			       expect( takes, "it doesn't take the next one" ) && finishes( rig, "it doesn't finish" ) &&
			       expect_number( rig.tries( ), 1, "its tries" ) && expect_number( again, 1, "the next one's relays" ) &&
			       expect( apart( rig.m_entities[ next_cube ].m_position, rests_at ) < 1.0f, "it doesn't put the next one down there" );
		}

		// it sets off once it was gone for long enough, and not for one that comes to its end in the run by then.
		bool test_lost_when( ) {
			cube_rig_t rig;
			rig.play_to( 680 );
			rig.dissolve( cube );
			rig.play( lost_ticks - 1 );
			const bool stays = rig.tries( ) == 0;
			rig.play( 1 );
			const bool goes = rig.tries( ) == 1;

			cube_rig_t ends;
			ends.play_to( at_rest - lost_ticks );
			ends.dissolve( cube );
			ends.play( 900 );

			cube_rig_t falls;
			falls.play_to( at_rest - lost_ticks - 5 );
			falls.dissolve( cube );
			falls.play( 100 );

			return expect( stays, "it goes back too soon" ) && expect( goes, "it doesn't go back in time" ) &&
			       expect( ends.tries( ) == 0 && ends.m_ends == 1, "it goes back for what the run lost itself" ) &&
			       expect_number( falls.tries( ), 1, "for one lost on its way down it went back" );
		}

		// a map with a cube of its own and the template a dropper makes its cubes from.
		demos::map_io_t one_dropper( ) {
			demos::map_io_entity_t made;
			made.m_class_name = "point_template";
			made.m_values     = { { "Template01", "dropper_box" } };

			demos::map_io_entity_t placed;
			placed.m_class_name  = "prop_weighted_cube";
			placed.m_target_name = "painted_cube";

			demos::map_io_t io;
			io.m_entities = { made, placed };

			return io;
		}

		// the run in that map, its cube of a name. the map's own have none in some of the records' demos (Lasers).
		replay_demo_t named_run( const char* name ) {
			replay_demo_t demo = cube_run( );

			for( partner_held_t& held : demo.m_held )
				std::snprintf( held.m_name, sizeof( held.m_name ), "%s", name );

			recorded_partner::find_only_ones( one_dropper( ), demo.m_held );

			return demo;
		}

		// what it catches is gone from its flight before it is there: it goes back for the next one.
		bool test_missed_catch( ) {
			replay_demo_t   demo = cube_run( );
			partner_held_t& held = demo.m_held[ 0 ];
			copy_text( held.m_name, sizeof( held.m_name ), "ball" );

			for( std::int32_t tick = taken - 30; tick < taken; ++tick )
				held.m_coming.push_back( moment( tick, { lies_at.m_x, static_cast< float >( taken - tick ) * 10.0f, 40.0f } ) );

			cube_rig_t rig( demo );
			rig.m_entities[ cube ].m_name = "ball";
			rig.play_to( taken - 10 );
			rig.dissolve( cube );
			rig.play( 200 );

			return expect_number( rig.tries( ), 1, "tries for one that was gone before it caught it" );
		}

		// what the map has only once doesn't come again: it goes on without it. it goes back for a dropper's, and waits.
		bool test_only_one( ) {
			bool passed = true;

			for( const char* name : { "", "painted_cube", "Dropper_box" } ) {
				const bool only = std::strcmp( name, "Dropper_box" ) != 0;
				cube_rig_t rig( named_run( name ) );
				rig.play_to( 680 );
				rig.dissolve( cube );
				rig.play( 3000 );

				passed = expect_number( rig.tries( ), only ? 0 : 1, "for one that is gone it went back" ) &&
				         expect( ( rig.m_ends == 1 ) == only, "it waits for the only one, or not for a dropper's" ) && passed;
			}

			return passed;
		}

		// nor does it wait for the only one when it goes back for something else, or when that was gone before it came.
		bool test_gone_for_good( ) {
			bool passed = true;

			for( const char* name : { "", "painted_cube" } ) {
				cube_rig_t back( named_run( name ) );
				back.play_to( 680 );
				back.dissolve( cube );
				back.play( 5 );
				const bool goes = back.m_replay.go_back( 620 );
				back.play( 1500 );

				replay_demo_t demo       = named_run( name );
				demo.m_held[ 0 ].m_moved = 610;
				cube_rig_t before( demo );
				before.dissolve( cube );
				before.play( 1000 );

				passed = expect( goes && back.m_ends == 1, "it waits for the only one a second time" ) &&
				         expect( before.m_ends == 1, "it waits for the only one, gone before it came" ) && passed;
			}

			return passed;
		}

		// off, nothing of this happens.
		bool test_off( ) {
			cube_rig_t rig;
			rig.m_replay.set_recovers( false );
			rig.play_to( 680 );
			rig.dissolve( cube );
			rig.play( 1000 );

			return expect( rig.m_ends == 1 && rig.tries( ) == 0 && rig.m_fades == 0, "off, it goes back" );
		}

		// lost each time: a few tries, then one after each rest.
		bool test_lost_again( ) {
			replay_demo_t demo = cube_run( );
			press_use( demo, 618 );
			demo.m_outcomes.insert( demo.m_outcomes.begin( ), outcome( 620, outcome_kind_t::use, "", button ) );
			cube_rig_t   rig( demo );
			std::int32_t targets[ 4 ]{ };

			for( std::int32_t& target : targets ) {
				rig.play_to( 680 );
				rig.dissolve( cube );
				rig.play( lost_ticks + 5 );
				target = rig.m_replay.way_back( ).m_target;
				rig.play( 165 );
				rig.put_cube( cube, lies_at );
			}

			rig.play_to( 680 );
			rig.dissolve( cube );
			const std::int32_t before = rig.tries( );
			rig.play( 200 );
			const bool rests = rig.m_replay.way_back( ).m_phase == way_phase_t::rests && rig.m_shown &&
			                   rig.m_replay.way_back( ).m_target == taken - 12;
			rig.play( rest_ticks - 180 );
			const std::int32_t soon = rig.tries( );
			rig.play( 60 );

			return expect_number( targets[ 1 ], taken - 12, "its second try goes to" ) &&
			       expect_number( targets[ 2 ], 620 - 12, "its third one" ) && expect_number( before, 4, "its first tries" ) &&
			       expect( rests, "after those it doesn't rest where it waits for the next one" ) &&
			       expect_number( soon, 4, "before its rest is over" ) && expect_number( rig.tries( ), 5, "after its rest" );
		}

		// a neighbour of the place its carry ends at isn't what it lost: a stranger there, or another object of the run's.
		bool test_neighbours( ) {
			std::int32_t tries[ 2 ]{ };

			for( std::int32_t kind = 0; kind < 2; ++kind ) {
				cube_rig_t rig;
				rig.play_to( 680 );
				rig.put_cube( 50, offset_by( rests_at, { kind == 0 ? 60.0f : 20.0f, 0.0f, 0.0f } ) );
				rig.dissolve( cube );
				rig.play( 100 );
				tries[ kind ] = rig.tries( );
			}

			// it carried the other one there itself, before this one came.
			const vector_t beside = offset_by( rests_at, { 30.0f, 0.0f, 0.0f } );
			replay_demo_t  demo   = long_run( );
			add_carry( demo, 608, { 60.0f, 0.0f, 40.0f }, 618, 624, beside );
			demo.m_outcomes[ 0 ].m_entity = demo.m_outcomes[ 1 ].m_entity = next_cube;
			demo.m_held[ 0 ].m_entity = demo.m_drops[ 0 ].m_entity = next_cube;
			add_carry( demo, taken, lies_at, let_go, at_rest, rests_at );
			cube_rig_t rig( demo );
			rig.dissolve( cube );
			rig.put_cube( next_cube, { 60.0f, 0.0f, 40.0f } );
			rig.play_to( 632 );
			rig.put_cube( cube, lies_at );
			rig.play_to( 680 );
			const bool had = rig.m_hand == cube && apart( rig.m_entities[ next_cube ].m_position, beside ) < 1.0f;
			rig.dissolve( cube );
			rig.play( 100 );

			return expect_number( tries[ 0 ], 1, "with a cube on the next button" ) &&
			       expect_number( tries[ 1 ], 0, "with a cube in its place" ) && expect( had, "it doesn't carry both" ) &&
			       expect_number( rig.tries( ), 1, "with its other cube beside its place" );
		}

		// the way brought the object twice: the next one starts where the first carry took it.
		bool test_first_carry( ) {
			const vector_t second{ 480.0f, 0.0f, 0.0f };
			replay_demo_t  demo                      = cube_run( );
			demo.m_drops[ 0 ].m_path[ 1 ].m_position = { 300.0f, 0.0f, 0.0f };
			demo.m_drops[ 0 ].m_path[ 2 ].m_position = { 300.0f, 0.0f, 0.0f };
			add_carry( demo, 860, { 300.0f, 0.0f, 0.0f }, 1000, 1040, second );

			cube_rig_t rig( demo );
			rig.play_to( 900 );
			const bool had = rig.m_hand == cube;
			rig.dissolve( cube );
			rig.play( 200 );
			const bool waits = rig.stands_for( body_reason_t::object, waits_at );
			rig.put_cube( next_cube, lies_at );

			return expect( had, "it doesn't carry it on" ) && expect( waits, "it waits at the second pickup" ) &&
			       finishes( rig, "it doesn't finish" ) &&
			       expect( apart( rig.m_entities[ next_cube ].m_position, second ) < 1.0f, "it doesn't bring it all the way" );
		}

		// never past the respawn of its run: what it did before that it can't do again.
		bool test_after_respawn( ) {
			replay_demo_t demo = cube_run( );
			demo.m_deaths      = { 700 };
			cube_rig_t rig( demo );
			rig.play_to( 720 );
			rig.dissolve( cube );
			rig.play( 900 );

			return expect( rig.tries( ) == 0 && rig.m_ends == 1, "it goes back past its respawn" );
		}

		// ---- the dropper's next one --------------------------------------------------------------

		// in the run the cube falls 200 units from 600 to its pickup.
		replay_demo_t dropper_run( ) {
			replay_demo_t  demo = cube_run( );
			partner_fall_t fall{ };
			fall.m_entity = cube;

			for( std::int32_t tick = 600; tick <= taken; ++tick )
				fall.m_path.push_back(
				    moment( tick, { lies_at.m_x, lies_at.m_y, lies_at.m_z + static_cast< float >( taken - tick ) * 5.0f } ) );

			demo.m_falls = { fall };

			return demo;
		}

		// it goes on in step with the next one, from its last floor, and not before that is as far down.
		bool test_falls_in_step( ) {
			cube_rig_t rig( dropper_run( ) );
			rig.play_to( 680 );
			rig.dissolve( cube );
			rig.play( 200 );
			const bool waits = rig.stands_for( body_reason_t::object, waits_at );

			// the game lets it fall from up there.
			const float top = lies_at.m_z + 200.0f;
			rig.put_cube( next_cube, { lies_at.m_x, lies_at.m_y, top } );
			rig.play( 1 );
			bool in_step = true;
			bool moved   = false;

			for( std::int32_t count = 1; count <= 45; ++count ) {
				const float before = rig.m_entities[ next_cube ].m_position.m_z;
				rig.play( 1 );

				// up to where the client has it fall as the run's did.
				if( !moved && rig.m_entities[ next_cube ].m_position.m_z == before )
					rig.m_entities[ next_cube ].m_position.m_z -= 5.0f;
				else
					moved = true;

				const float  down = ( top - rig.m_entities[ next_cube ].m_position.m_z ) / 5.0f;
				const double on   = rig.m_replay.track( ) - 600.0;
				in_step           = in_step && ( on <= waits_at - 600.0 || rig.m_hand == next_cube || down >= on - 3.0 );
			}

			return expect( waits, "it doesn't stand for the dropper" ) &&
			       expect( in_step, "it goes on before the next one is as far down" ) &&
			       expect( rig.m_hand == next_cube, "it doesn't take the one that fell" ) && finishes( rig, "it doesn't finish" );
		}

		// one that falls while it is still on its way there waits for it, as far up as the run's was then.
		bool test_waits_on_its_way( ) {
			cube_rig_t rig( dropper_run( ) );
			rig.play_to( 680 );
			rig.dissolve( cube );
			rig.m_replay.hold( 610, 400 );
			rig.m_replay.go_back( 605 );
			rig.play( 5 );
			rig.put_cube( next_cube, { lies_at.m_x, lies_at.m_y, lies_at.m_z + 200.0f } );

			for( std::int32_t count = 0; count < 60; ++count ) {
				if( count < 20 )
					rig.m_entities[ next_cube ].m_position.m_z -= 5.0f;

				rig.play( 1 );
			}

			const float up = rig.m_entities[ next_cube ].m_position.m_z - lies_at.m_z;

			return expect_number( rig.m_replay.whole_tick( ), 610, "it isn't on its way" ) &&
			       expect( up > 100.0f && up < 200.0f, "the next one falls down without it" );
		}

		// the dropper gives one at its button's press alone: it presses that again, but not while the runner has a cube.
		bool test_dropper_button( ) {
			replay_demo_t demo = dropper_run( );
			press_use( demo, 608 );
			demo.m_outcomes.insert( demo.m_outcomes.begin( ), outcome( 610, outcome_kind_t::use, "", button ) );
			demo.m_falls[ 0 ].m_path.erase( demo.m_falls[ 0 ].m_path.begin( ), demo.m_falls[ 0 ].m_path.begin( ) + 15 );
			std::int32_t tries[ 2 ]{ };

			for( std::int32_t has = 0; has < 2; ++has ) {
				cube_rig_t rig( demo );
				rig.m_entities[ button ].m_class = "prop_button";
				rig.play_to( 680 );
				rig.dissolve( cube );

				if( has == 1 ) {
					rig.put_cube( 50, { 900.0f, 900.0f, 0.0f } );
					rig.runner_takes( 50 );
				}

				rig.play( cue_after + 300 );
				tries[ has ] = rig.tries( );
			}

			return expect_number( tries[ 0 ], 2, "for a dropper with a button" ) &&
			       expect_number( tries[ 1 ], 1, "while the runner has a cube" );
		}

		// ---- the runner's ------------------------------------------------------------------------

		// the runner has the next one, or put it down elsewhere: it is theirs, and the partner goes on without.
		bool test_runner_has_it( ) {
			const vector_t theirs{ 900.0f, 900.0f, 0.0f };

			for( const bool holds : { true, false } ) {
				cube_rig_t rig;
				rig.play_to( 680 );
				rig.play( 1 );

				// they take it out of its hands.
				rig.hold( -1 );
				rig.runner_takes( cube );
				rig.m_entities[ cube ].m_position = theirs;
				rig.play( 5 );

				if( !holds )
					rig.runner_takes( -1 );

				rig.m_replay.go_back( 620 );
				rig.play( 900 );

				if( !expect( apart( rig.m_entities[ cube ].m_position, theirs ) == 0.0f, "the runner's cube is moved" ) ||
				    !expect( rig.m_hand < 0, "the runner's cube is taken" ) ||
				    !expect( rig.m_ends == 1 && rig.tries( ) == 0, "it goes back for the runner's cube" ) )
					return false;
			}

			return true;
		}

		// they take it out of its hands and put it down, and its run carries it on and drops it.
		bool test_runner_took_it( ) {
			const vector_t theirs{ 900.0f, 900.0f, 0.0f };
			cube_rig_t     rig;
			rig.play_to( 680 );
			rig.hold( -1 );
			rig.runner_takes( cube );
			rig.play( 5 );
			rig.runner_takes( -1 );
			rig.m_entities[ cube ].m_position = theirs;
			rig.play( 900 );

			return expect( apart( rig.m_entities[ cube ].m_position, theirs ) == 0.0f, "what they took is taken back" ) &&
			       expect( rig.m_ends == 1 && rig.tries( ) == 0, "it goes back for what they took" );
		}

		// its run presses use with the cube in hand, and lets go of it. ours has empty hands by then, so either press
		// would take the cube back: out of their hands, or from beside it.
		bool test_presses_without_it( ) {
			replay_demo_t demo = cube_run( );
			press_use( demo, 720 );

			// the second key stays down until after the drop.
			for( std::int32_t tick = let_go - 2; tick < let_go + 5; ++tick )
				press_use( demo, tick );

			for( const bool puts_down : { false, true } ) {
				cube_rig_t rig( demo );
				rig.play_to( 680 );
				rig.hold( -1 );
				rig.runner_takes( cube );
				rig.play( 5 );

				if( puts_down )
					rig.runner_takes( -1 );

				// it stays near the partner, whose run goes on with it in hand.
				const std::int32_t before = rig.m_presses;

				for( std::int32_t tick = 0; tick < 300; ++tick ) {
					rig.m_entities[ cube ].m_position = rig.in_hand( );
					rig.play( 1 );
				}

				if( !expect_number( rig.m_presses - before, 0, "its presses without what they took" ) ||
				    !expect( rig.m_hand < 0, "what they took is back in its hands" ) )
					return false;
			}

			return true;
		}

		// the first time too: they hold the one it is about to pick up. its run pressed once more just after.
		bool test_runner_first( ) {
			replay_demo_t demo = cube_run( );
			press_use( demo, taken + 3 );
			cube_rig_t rig( demo );
			rig.runner_takes( cube );
			rig.play( 900 );

			return expect( apart( rig.m_entities[ cube ].m_position, lies_at ) == 0.0f, "what they hold is moved" ) &&
			       expect( rig.m_hand < 0 && rig.lines_with( "\"Use\"" ) == 0, "what they hold is taken from them" ) &&
			       expect_number( rig.m_presses, 0, "its presses for what they hold" ) &&
			       expect( rig.m_ends == 1 && rig.tries( ) == 0, "it goes back for what they hold" );
		}

		// the run's runner threw it: it waits for one who still holds it, and catches that throw by its own press.
		bool test_runner_throws( ) {
			demos::taken_t theirs{ };
			theirs.m_entity  = cube;
			theirs.m_tick    = 620;
			theirs.m_dropped = waits_at - 5;

			replay_demo_t demo = cube_run( );
			demo.m_taken       = { theirs };
			build_links( demo, nullptr, nullptr );

			for( const bool recovers : { false, true } ) {
				cube_rig_t rig( demo );
				rig.m_replay.set_recovers( recovers );
				rig.m_replay.start( 1000 );
				rig.runner_takes( cube );
				rig.play( 300 );

				if( !expect_number( rig.m_replay.whole_tick( ), waits_at, "where it waits for the throw" ) ||
				    !expect_number( rig.m_presses, 0, "its presses before the throw" ) )
					return false;

				rig.runner_takes( -1 );
				rig.play( 20 );

				if( !expect( rig.m_hand == cube && rig.lines_with( "\"Use\"" ) == 0, "it doesn't catch the throw itself" ) )
					return false;
			}

			return true;
		}

		// how often it is given what the runner holds at a place, which the run's runner let go of at a tick.
		std::size_t handed( std::int32_t dropped, const vector_t& at ) {
			demos::taken_t theirs{ };
			theirs.m_entity  = cube;
			theirs.m_tick    = 620;
			theirs.m_dropped = dropped;

			replay_demo_t demo = cube_run( );
			demo.m_taken       = { theirs };
			cube_rig_t rig( demo );
			rig.runner_takes( cube );
			rig.m_entities[ cube ].m_position = at;
			rig.play( 900 );

			return rig.lines_with( "\"Use\"" );
		}

		// the run's partner took it out of their hands: so does ours, but not what they let go of before, nor elsewhere.
		bool test_runner_hands_over( ) {
			const vector_t far_off{ 900.0f, 900.0f, 0.0f };

			return expect_number( static_cast< std::int32_t >( handed( taken + 1, lies_at ) ), 1, "it doesn't take what they hand over" ) &&
			       expect( handed( -1, lies_at ) == 1, "it doesn't take what they never let go of" ) &&
			       expect( handed( taken - 2, lies_at ) == 1, "it doesn't take what the demos show let go of a packet early" ) &&
			       expect( handed( taken - 5, lies_at ) == 0, "it takes what they had put down by then" ) &&
			       expect( handed( taken + 1, far_off ) == 0, "it takes it from far off" );
		}

		// and once more as it plays that pickup a second time, if they hold it out there again.
		bool test_hands_over_again( ) {
			demos::taken_t theirs{ };
			theirs.m_entity  = cube;
			theirs.m_tick    = 620;
			theirs.m_dropped = taken + 1;

			replay_demo_t demo = cube_run( );
			demo.m_taken       = { theirs };
			std::size_t given[ 2 ]{ };

			for( const bool there : { false, true } ) {
				cube_rig_t rig( demo );
				rig.runner_takes( cube );
				rig.play_to( 680 );
				const std::size_t first = rig.lines_with( "\"Use\"" );
				rig.m_replay.go_back( 605 );
				rig.play( 5 );
				rig.m_entities[ cube ].m_position = there ? lies_at : vector_t{ 900.0f, 900.0f, 0.0f };
				rig.play( 900 );
				given[ there ? 1 : 0 ] = rig.lines_with( "\"Use\"" ) - first;

				if( !expect( rig.m_ends == 1, "it stands for what they hold" ) )
					return false;
			}

			return expect( given[ 1 ] == 1, "it doesn't take what they hand over a second time" ) &&
			       expect( given[ 0 ] == 0, "it takes it from far off the second time" );
		}

		// they bring it to where it is picked up.
		bool test_runner_brings( ) {
			cube_rig_t rig;
			rig.play_to( 680 );
			rig.dissolve( cube );
			rig.play( 200 );
			rig.put_cube( next_cube, { 900.0f, 900.0f, 0.0f } );
			rig.runner_takes( next_cube );
			rig.play( 100 );
			const bool waits                       = rig.stands_for( body_reason_t::object, waits_at );
			rig.m_entities[ next_cube ].m_position = lies_at;
			rig.play( 5 );
			const bool holds = rig.m_replay.whole_tick( ) == waits_at;
			rig.runner_takes( -1 );
			rig.play_to( 700 );

			return expect( waits, "it doesn't wait while they have it" ) &&
			       expect( holds, "it goes on while they still hold it" ) &&
			       expect( rig.m_hand == next_cube, "it doesn't take what they brought" );
		}

		// in the run they bring it. put down not quite there it is still for the partner, whichever of ours it is, and
		// further off it is waited for.
		bool test_runner_gives( ) {
			replay_demo_t demo       = cube_run( );
			demo.m_held[ 0 ].m_moved = 630;
			demos::taken_t theirs{ };
			theirs.m_entity  = cube;
			theirs.m_tick    = 605;
			theirs.m_dropped = 625;
			demo.m_taken     = { theirs };

			for( const std::int32_t index : { cube, next_cube } ) {
				cube_rig_t rig( demo );
				rig.dissolve( cube );
				rig.put_cube( index, { 900.0f, 900.0f, 0.0f } );
				rig.runner_takes( index );
				rig.play( 20 );
				rig.runner_takes( -1 );
				rig.play( 300 );
				const bool waits                   = rig.stands_for( body_reason_t::object, waits_at );
				rig.m_entities[ index ].m_position = offset_by( lies_at, { 0.0f, 150.0f, 0.0f } );
				rig.play_to( 700 );

				if( !expect( waits, "it doesn't wait for what they put down far off" ) ||
				    !expect( rig.m_hand == index, "it doesn't take what they put down nearby" ) )
					return false;
			}

			return true;
		}

		// the first time it stands for a cube that lay there in the run, and going back isn't needed: they are only late.
		bool test_not_there_yet( ) {
			replay_demo_t demo       = cube_run( );
			demo.m_held[ 0 ].m_moved = 610;
			cube_rig_t late( demo );
			late.dissolve( cube );
			late.play( 3000 );
			const bool waits = late.stands_for( body_reason_t::object, waits_at ) && late.tries( ) == 0;
			late.put_cube( next_cube, lies_at );
			late.play_to( 700 );

			// one that still moved then isn't asked for.
			demo.m_held[ 0 ].m_moved = taken;
			cube_rig_t comes( demo );
			comes.dissolve( cube );
			comes.play( 1000 );

			return expect( waits, "it doesn't stand for one that isn't there yet" ) &&
			       expect( late.m_hand == next_cube, "it doesn't take it once it is" ) &&
			       expect( comes.m_ends == 1 && comes.tries( ) == 0, "it stands for one the run had yet to get" );
		}

		// ---- its own work that is gone ---------------------------------------------------------------

		// it shoots its first portal at 700, uses the button at 720 and stands at the bridge it needs from 900 on.
		constexpr std::int32_t shot{ 700 };
		constexpr std::int32_t pressed{ 720 };
		constexpr std::int32_t stuck{ 900 };
		constexpr vector_t     portal_at{ 0.0f, 500.0f, 0.0f };

		replay_demo_t work_run( std::int32_t closes = -1, std::int32_t comes_up = -1 ) {
			replay_demo_t demo = cube_run( );

			for( demos::demo_usercmd_t& command : demo.m_commands ) {
				if( command.m_tick == shot - 2 )
					command.m_command.m_buttons |= sdk::IN_ATTACK;
			}

			press_use( demo, pressed - 2 );
			partner_outcome_t portal = outcome( shot, outcome_kind_t::portal, "", -1, portal_at );
			portal.m_portal          = 1;
			demo.m_outcomes          = { portal, outcome( pressed, outcome_kind_t::use, "", button ) };
			demo.m_held.clear( );
			demo.m_drops.clear( );
			demo.m_gates               = { gate( "blue portal 1", gate_kind_t::portal, shot, closes, portal_at, 1 ) };
			demo.m_gates[ 0 ].m_portal = 1;
			demo.m_presses             = { press( pressed, true, "", button ) };

			if( comes_up >= 0 )
				demo.m_presses.push_back( press( comes_up, false, "", button ) );

			return demo;
		}

		// its way is shut from a tick of its track on.
		struct work_rig_t : cube_rig_t {
			bool m_shut{ true };

			explicit work_rig_t( replay_demo_t demo ) : cube_rig_t( shut_at( std::move( demo ) ) ) {
				m_entities[ 5 ].m_class      = "prop_testchamber_door";
				m_entities[ button ].m_class = "prop_button";
				set( button, "m_nSequence", 0 );
			}

			// a door that opened for it after its last act.
			static replay_demo_t shut_at( replay_demo_t demo ) {
				demos::gate_t door = gate( "door", gate_kind_t::door, 770, -1, { }, 0 );
				door.m_entity      = 5;
				demo.m_gates.push_back( door );
				demo.m_gate_changes = { change( 770, 5, "door", gate_prop_t::sequence, 1, 1 ) };

				recorded_partner::body_item_t item{ };
				item.m_kind       = recorded_partner::body_item_kind_t::gate;
				item.m_tick       = stuck;
				item.m_until      = stuck + 20;
				item.m_gates[ 0 ] = static_cast< std::int32_t >( demo.m_gates.size( ) ) - 1;
				item.m_state      = 0;
				demo.m_items      = { item };

				return demo;
			}

			void play( std::int32_t ticks ) {
				for( std::int32_t count = 0; count < ticks; ++count ) {
					m_in_way = m_shut && m_replay.whole_tick( ) >= stuck ? 5 : -1;

					// its button goes down as it uses it.
					if( m_replay.whole_tick( ) == pressed )
						set( button, "m_nSequence", 2 );

					tick( );
				}
			}
		};

		// how often it goes back from there, and the first tick it went back to.
		struct went_t {
			std::int32_t m_soon;    // before it stood there long enough
			std::int32_t m_after;   // just after
			std::int32_t m_target;  // where to
		};

		template < typename world_t >
		went_t goes_back( replay_demo_t demo, world_t undo ) {
			work_rig_t rig( std::move( demo ) );
			rig.play( stuck - 600 + 20 );
			undo( rig );
			rig.play( cue_after - 40 );
			went_t went{ rig.tries( ), 0, -1 };
			rig.play( 60 );
			went.m_after  = rig.tries( );
			went.m_target = rig.m_replay.way_back( ).m_target;

			return went;
		}

		bool expect_went( const went_t& got, std::int32_t after, std::int32_t target, const char* what ) {
			if( got.m_soon == 0 && got.m_after == after && got.m_target == target )
				return true;

			std::printf( "    lost cube: %s: went back %d times, then %d, to %d\n", what, got.m_soon, got.m_after, got.m_target );

			return false;
		}

		// what it stands for is only gone when the run still had it then: the last one of it is done again.
		bool test_undone( ) {
			const auto none   = []( work_rig_t& ) {};
			const auto portal = []( work_rig_t& rig ) { rig.m_entities[ 22 ].m_placed = false; };
			const auto up     = []( work_rig_t& rig ) { rig.set( button, "m_nSequence", 0 ); };

			return expect_went( goes_back( work_run( ), none ), 0, -1, "for the runner's part" ) &&
			       expect_went( goes_back( work_run( ), portal ), 1, shot - 2 - 12, "for its portal" ) &&
			       expect_went( goes_back( work_run( 850 ), portal ), 0, -1, "for a portal the run had closed" ) &&
			       expect_went( goes_back( work_run( ), up ), 1, pressed - 2 - 12, "for its button" ) &&
			       expect_went( goes_back( work_run( -1, 850 ), up ), 0, -1, "for a button the run had let run out" ) &&
			       expect_went( goes_back( work_run( -1, 950 ), up ), 1, pressed - 2 - 12, "for its timed button" );
		}

		// its shot went elsewhere and its portal was put at the run's place, where it still stands: nothing is gone.
		bool test_undone_misplaced( ) {
			work_rig_t rig( work_run( ) );
			rig.play( shot - 600 );
			rig.m_replay.portal( { 0, 0, { 0.0f, 700.0f, 0.0f }, rig.m_now } );
			rig.play( stuck - shot + 20 );
			const bool placed = rig.lines_with( "NewLocation" ) == 1;
			rig.play( cue_after + 60 );
			const std::int32_t waits      = rig.tries( );
			rig.m_entities[ 22 ].m_placed = false;
			rig.play( 60 );

			return expect( placed, "its misplaced portal isn't placed" ) &&
			       expect_number( waits, 0, "for a portal that was put at its place" ) &&
			       expect_number( rig.tries( ), 1, "once that one is gone" );
		}

		// the door opened from it, so a door that opened long after it is another's.
		bool test_other_door( ) {
			replay_demo_t demo = work_rig_t::shut_at( work_run( -1, 950 ) );
			cube_rig_t    plain( demo );
			demo.m_gate_changes[ 0 ].m_tick = 890;
			demo.m_gates.back( ).m_open     = 890;
			cube_rig_t other( demo );
			demo.m_items[ 0 ].m_state_end = 960;
			cube_rig_t shuts( demo );

			// what doesn't run out counts for that one too: it may need both.
			replay_demo_t lasting              = work_rig_t::shut_at( work_run( ) );
			lasting.m_gate_changes[ 0 ].m_tick = 890;
			lasting.m_gates.back( ).m_open     = 890;
			cube_rig_t lever( lasting );

			for( cube_rig_t* one : { &plain, &other, &shuts, &lever } ) {
				one->m_entities[ 5 ].m_class      = "prop_testchamber_door";
				one->m_entities[ button ].m_class = "prop_button";
				one->set( button, "m_nSequence", 0 );
				one->play_to( stuck - 10 );
				one->m_in_way = 5;
				one->play( cue_after + 60 );
			}

			return expect_number( plain.tries( ), 1, "for a door that opened from it" ) &&
			       expect_number( other.tries( ), 0, "for a door that opened later" ) &&
			       expect_number( shuts.tries( ), 1, "for a door that shut as its button ran out" ) &&
			       expect_number( lever.tries( ), 1, "for a door that opened later than its lever" );
		}

		// its way goes through a pair at 900, the runner's or its own, that isn't there.
		replay_demo_t pair_run( std::int32_t owner, std::int32_t comes_up ) {
			replay_demo_t demo = work_run( -1, comes_up );
			demo.m_gates.push_back( gate( "pair 1", gate_kind_t::portal, 850, -1, { 0.0f, 3000.0f, 0.0f }, owner ) );
			demo.m_gates.push_back( gate( "pair 2", gate_kind_t::portal, 850, -1, { 900.0f, 3000.0f, 0.0f }, owner ) );
			demo.m_gates[ 1 ].m_portal = 1;
			demo.m_gates[ 2 ].m_portal = 2;

			recorded_partner::body_item_t trip{ };
			trip.m_kind       = recorded_partner::body_item_kind_t::trip;
			trip.m_tick       = stuck;
			trip.m_until      = stuck;
			trip.m_gates[ 0 ] = 1;
			trip.m_gates[ 1 ] = 2;
			demo.m_items      = { trip };

			return demo;
		}

		// the runner is late with their pair, and its button runs out meanwhile: that is no work of its.
		bool test_runners_pair( ) {
			std::int32_t tries[ 3 ]{ };
			bool         stands = true;

			for( std::int32_t kind = 0; kind < 3; ++kind ) {
				cube_rig_t rig( pair_run( kind == 0 ? 2 : 1, kind == 0 ? 1100 : -1 ) );
				rig.m_entities[ button ].m_class = "prop_button";
				rig.set( button, "m_nSequence", 0 );
				rig.play_to( stuck - 10 );

				// its own portal is no part of the runner's pair, and with its own pair only its portals count, not its lever.
				rig.m_entities[ 22 ].m_placed = kind == 1;
				rig.play( 100 );
				stands = stands && rig.stands_for( body_reason_t::portals, stuck - 1 );
				rig.play( cue_after );
				tries[ kind ] = rig.tries( );
			}

			return expect( stands, "it doesn't stand for the pair" ) &&
			       expect_number( tries[ 0 ], 0, "for the runner's pair" ) &&
			       expect_number( tries[ 1 ], 0, "for its own pair, with its lever up" ) &&
			       expect_number( tries[ 2 ], 1, "for its own pair, with its portal gone" );
		}

		// what it stands on next moved as its button went down, or later, or is the runner.
		bool test_missing_floor( ) {
			std::int32_t tries[ 4 ]{ };
			bool         stands = true;

			for( std::int32_t kind = 0; kind < 4; ++kind ) {
				replay_demo_t                 demo  = work_rig_t::shut_at( work_run( -1, kind == 3 ? -1 : 1100 ) );
				recorded_partner::body_item_t floor = demo.m_items[ 0 ];
				floor.m_kind                        = recorded_partner::body_item_kind_t::floor;
				floor.m_gates[ 0 ]                  = -1;
				floor.m_state                       = kind < 2 ? 0 : -1;
				floor.m_on_runner                   = kind == 3;
				demo.m_items                        = { floor };
				demo.m_gate_changes[ 0 ].m_kind     = gate_kind_t::mover;
				demo.m_gate_changes[ 0 ].m_tick     = kind == 1 ? 890 : 770;

				cube_rig_t rig( demo );
				rig.m_entities[ button ].m_class = "prop_button";
				rig.set( button, "m_nSequence", 0 );
				rig.play_to( stuck - 10 );
				rig.m_floor = false;
				rig.play( 100 );
				stands = stands && rig.stands_for( body_reason_t::floor, stuck - 1 );
				rig.play( cue_after );
				tries[ kind ] = rig.tries( );
			}

			return expect( stands, "it doesn't stand for its floor" ) &&
			       expect_number( tries[ 0 ], 1, "for a floor its button moved" ) &&
			       expect_number( tries[ 1 ], 0, "for a floor that moved later" ) &&
			       expect_number( tries[ 2 ], 0, "for a floor the run says nothing of" ) &&
			       expect_number( tries[ 3 ], 0, "for the runner to stand on" );
		}

		// what it stood at a link, or before it went back, isn't part of the 10 seconds.
		bool test_alone_anew( ) {
			replay_demo_t demo                      = work_run( );
			demo.m_links                            = { link_at( link_kind_t::gate, stuck ) };
			demo.m_links[ 0 ].m_gates[ 0 ].m_entity = 8;
			copy_text( demo.m_links[ 0 ].m_gates[ 0 ].m_name, "fizzler" );
			work_rig_t rig( demo );
			rig.m_entities[ 8 ].m_class = "trigger_portal_cleanser";
			rig.m_entities[ 8 ].m_name  = "fizzler";
			rig.set( 8, "m_nSequence", 0 );
			rig.play( stuck - 600 + 20 );
			rig.m_entities[ 22 ].m_placed = false;
			rig.play( cue_after + 100 );
			const bool links = rig.m_replay.blocked_link( ) == 0 && rig.m_replay.stand( ) == body_reason_t::door;
			rig.set( 8, "m_nSequence", 1 );
			rig.play( cue_after - 60 );
			const bool         alone = rig.m_replay.blocked_link( ) < 0;
			const std::int32_t soon  = rig.tries( );
			rig.play( 90 );

			// its way is free for a moment in between.
			work_rig_t frees( work_run( ) );
			frees.play( stuck - 600 + 20 );
			frees.m_entities[ 22 ].m_placed = false;
			frees.play( 400 );
			frees.m_shut = false;
			frees.play( 2 );
			frees.m_shut = true;
			frees.play( cue_after - 60 );

			return expect( links && alone, "it doesn't stand at the link first" ) &&
			       expect( frees.stands_for( body_reason_t::door, frees.m_replay.whole_tick( ) ) && frees.tries( ) == 0,
			               "it doesn't count anew once it went on" ) &&
			       expect_number( soon, 0, "sooner than 10 s after its link" ) &&
			       expect_number( rig.tries( ), 1, "10 s after its link" );
		}

		// back at the dropper it gives the next cube its time before it presses the dropper's button again.
		bool test_waits_before_button( ) {
			replay_demo_t demo = dropper_run( );
			press_use( demo, 608 );
			demo.m_outcomes.insert( demo.m_outcomes.begin( ), outcome( 610, outcome_kind_t::use, "", button ) );
			demo.m_falls[ 0 ].m_path.erase( demo.m_falls[ 0 ].m_path.begin( ), demo.m_falls[ 0 ].m_path.begin( ) + 15 );

			// in the air before the pickup: it goes back to the very tick it waits on.
			constexpr std::int32_t last_floor{ 620 };
			std::fill( demo.m_on_ground.begin( ) + last_floor + 1, demo.m_on_ground.begin( ) + taken, false );
			work_rig_t rig( demo );
			rig.play( stuck - 600 + 20 );
			rig.dissolve( cube );
			rig.play( cue_after + 60 );
			const bool waits = rig.stands_for( body_reason_t::object, last_floor );
			rig.play( cue_after - 60 );
			const std::int32_t soon = rig.tries( );
			rig.play( 100 );

			return expect( waits, "it doesn't stand for the next cube" ) &&
			       expect_number( soon, 1, "before the next cube had its time" ) &&
			       expect_number( rig.tries( ), 2, "after that" );
		}

		// two tries from the same place, two from an act of its further back, then it rests until something changes.
		bool test_undone_tries( ) {
			work_rig_t rig( work_run( ) );
			rig.play( stuck - 600 + 20 );
			std::int32_t targets[ 5 ]{ };

			for( std::int32_t& target : targets ) {
				rig.set( button, "m_nSequence", 0 );
				rig.play( 10 );

				while( rig.m_replay.way_back( ).m_phase == way_phase_t::none && rig.m_now < 20000 )
					rig.play( 1 );

				target = rig.m_replay.way_back( ).m_target;

				// it stands there again.
				rig.play( 60 );

				if( rig.m_replay.way_back( ).m_phase != way_phase_t::rests )
					rig.play( 400 );
			}

			const bool         rests = rig.m_replay.way_back( ).m_phase == way_phase_t::rests && rig.m_shown;
			const std::int32_t four  = rig.tries( );
			rig.play( 900 );
			const bool still                = rig.m_replay.way_back( ).m_phase == way_phase_t::rests;
			rig.m_entities[ 21 ].m_position = { 500.0f, 2500.0f, 0.0f };
			rig.play( 5 );
			const std::int32_t five = rig.tries( );
			rig.m_shut              = false;
			rig.play( 1500 );

			constexpr std::int32_t near{ pressed - 2 - 12 };
			constexpr std::int32_t further{ shot - 12 };

			return expect_number( targets[ 0 ], near, "its first try goes to" ) &&
			       expect_number( targets[ 1 ], near, "its second one" ) &&
			       expect_number( targets[ 2 ], further, "its third one" ) &&
			       expect_number( targets[ 3 ], further, "its fourth one" ) &&
			       expect_number( targets[ 4 ], near, "its rest" ) && expect( rests && still, "it doesn't rest" ) &&
			       expect_number( four, 4, "its tries before that" ) &&
			       expect_number( five, 5, "after a portal was placed" ) &&
			       expect( rig.m_ends == 1, "it doesn't finish once its way is free" );
		}

		// a group's two buttons: it uses the one at 720 and the other at 800, which has to be within 300 ticks.
		constexpr std::int32_t second{ 800 };

		// it waits before the second one for so long: how often it goes back, where to, and how often it used the first.
		struct group_t {
			std::int32_t m_tries;
			std::int32_t m_target;
			std::int32_t m_uses;
			bool         m_ends;
		};

		group_t waits_between( std::int32_t ticks, bool recovers ) {
			replay_demo_t demo = work_run( -1, pressed + 10 );
			press_use( demo, second - 2 );
			demo.m_outcomes.push_back( outcome( second, outcome_kind_t::use, "", button + 1 ) );
			demo.m_press_spans = { { pressed, second, 300, second - 1 } };

			cube_rig_t rig( demo );
			rig.m_entities[ button ].m_class     = "prop_button";
			rig.m_entities[ button + 1 ].m_class = "prop_button";
			rig.m_replay.set_recovers( recovers );
			rig.m_replay.hold( second - 1, ticks );

			group_t got{ 0, -1, 0, false };

			for( std::int32_t count = 0; count < 2000; ++count ) {
				const bool held = ( rig.m_buttons & sdk::IN_USE ) != 0;
				rig.tick( );

				const std::int32_t at   = rig.m_replay.whole_tick( );
				const bool         uses = !held && ( rig.m_buttons & sdk::IN_USE ) != 0;
				got.m_uses += uses && at > pressed - 10 && at < pressed + 10 ? 1 : 0;

				if( rig.m_replay.way_back( ).m_target >= 0 )
					got.m_target = rig.m_replay.way_back( ).m_target;
			}

			got.m_tries = rig.tries( );
			got.m_ends  = rig.m_ends == 1;

			return got;
		}

		// its first button ran out while it waited before the second one, for the player: it uses that again first.
		bool test_ran_out( ) {
			const group_t soon = waits_between( 200, true );
			const group_t late = waits_between( 400, true );
			const group_t off  = waits_between( 400, false );

			return expect_number( soon.m_tries, 0, "for a button that still counts" ) &&
			       expect_number( soon.m_uses, 1, "and uses it" ) &&
			       expect_number( late.m_tries, 1, "for a button that ran out" ) &&
			       expect_number( late.m_target, pressed - 2 - 12, "for that it goes to" ) &&
			       expect_number( late.m_uses, 2, "and uses it" ) &&
			       expect( soon.m_ends && late.m_ends && off.m_ends, "it doesn't finish with its two buttons" ) &&
			       expect_number( off.m_tries, 0, "one that may not go back" );
		}

		// at rest, its door opens: it tries at once.
		bool test_rest_ends( ) {
			work_rig_t   rig( work_run( ) );
			clock_save_t save{ };
			rig.play( stuck - 600 + 20 );
			rig.set( button, "m_nSequence", 0 );
			rig.m_replay.save_clock( save );
			save.m_recovery.m_goals[ 0 ] = { rig.m_replay.whole_tick( ), 4 };
			save.m_recovery.m_goal_count = 1;
			save.m_recovery.m_redo_until = stuck + 50;
			rig.m_replay.load_clock( save );
			rig.play( cue_after + 100 );
			const bool rests = rig.m_replay.way_back( ).m_phase == way_phase_t::rests;

			// the runner walks by there first.
			rig.m_runner.m_known = true;
			rig.m_in_way         = 2;
			rig.tick( );
			rig.tick( );
			const std::int32_t by = rig.tries( );
			rig.m_in_way          = -1;
			rig.tick( );
			rig.tick( );

			return expect( rests, "it doesn't rest" ) && expect_number( by, 0, "as the runner walks by" ) &&
			       expect_number( rig.tries( ), 1, "once its door is open" );
		}

		// the cube it had put down is knocked off, taken by the runner, or gone: a dropper's, and the map's only one.
		bool test_undone_cube( ) {
			std::int32_t   tries[ 5 ]{ };
			const vector_t away{ 500.0f, 700.0f, 0.0f };

			for( std::int32_t kind = 0; kind < 5; ++kind ) {
				work_rig_t rig( named_run( kind == 4 ? "" : "Dropper_box" ) );
				rig.play( stuck - 600 + 20 );

				if( kind == 1 )
					rig.m_entities[ cube ].m_position = away;

				if( kind == 2 )
					rig.runner_takes( cube );

				if( kind >= 3 )
					rig.dissolve( cube );

				rig.play( cue_after + 20 );
				tries[ kind ] = rig.tries( );

				if( kind != 1 )
					continue;

				// it brings that one back there.
				rig.m_shut = false;
				rig.play( 900 );

				if( !expect( apart( rig.m_entities[ cube ].m_position, rests_at ) < 1.0f, "it doesn't put it there again" ) )
					return false;
			}

			return expect_number( tries[ 0 ], 0, "for a cube where it left it" ) &&
			       expect_number( tries[ 1 ], 1, "for a cube that was knocked off" ) &&
			       expect_number( tries[ 2 ], 0, "for a cube the runner has" ) &&
			       expect_number( tries[ 3 ], 1, "for a cube that is gone" ) &&
			       expect_number( tries[ 4 ], 0, "for the map's only one that is gone" );
		}

		// ---- savestates --------------------------------------------------------------------

		// saved a number of ticks after its cube was lost, and loaded after it went on.
		bool loads_at( std::int32_t ticks, const char* what ) {
			cube_rig_t rig;
			rig.play_to( 680 );
			rig.dissolve( cube );
			rig.play( ticks );

			clock_save_t save{ };
			rig.m_replay.save_clock( save );
			const std::vector< server_entity_t > entities = rig.m_entities;
			const std::int32_t                   now      = rig.m_now;
			rig.put_cube( next_cube, lies_at );
			rig.play( 200 );
			rig.m_replay.load_clock( save );
			rig.m_entities = entities;
			rig.m_now      = now;
			rig.hold( -1 );
			rig.play( 200 );
			const bool waits = rig.stands_for( body_reason_t::object, waits_at );
			rig.put_cube( next_cube, lies_at );
			rig.play( 1200 );

			return expect( waits && rig.m_ends == 1 && rig.m_shown, what ) &&
			       expect( apart( rig.m_entities[ next_cube ].m_position, rests_at ) < 1.0f, what );
		}

		// what it had waited before a save counts for nothing at another server tick.
		bool loads_anew( ) {
			cube_rig_t rig;
			rig.play_to( 680 );
			rig.dissolve( cube );
			rig.play( 10 );
			clock_save_t save{ };
			rig.m_replay.save_clock( save );
			rig.play( 100 );
			rig.m_replay.load_clock( save );
			rig.m_now += 5000;
			rig.play( 5 );

			return expect( rig.m_replay.way_back( ).m_phase == way_phase_t::none, "loaded much later, it goes back at once" );
		}

		// a savestate of another run of the map: its carries aren't this one's.
		bool loads_anothers( ) {
			replay_demo_t demo = cube_run( );
			add_carry( demo, 860, rests_at, 1000, 1040, { 480.0f, 0.0f, 0.0f } );
			cube_rig_t rig( demo );
			rig.play_to( 900 );
			rig.dissolve( cube );
			rig.play( 5 );
			clock_save_t save{ };
			clock_save_t after{ };
			rig.m_replay.save_clock( save );

			cube_rig_t other;
			other.play( 10 );
			other.m_replay.load_clock( save );
			other.m_replay.save_clock( after );

			return expect_number( save.m_recovery.m_lost.m_held, 1, "what it lost as it was saved" ) &&
			       expect_number( after.m_recovery.m_lost.m_held, -1, "what it lost in another run" );
		}

		bool test_savestates( ) {
			return loads_anothers( ) && loads_anew( ) && loads_at( 10, "saved as its cube is lost" ) && loads_at( 60, "saved on its way" ) &&
			       loads_at( 150, "saved as it stands for the next one" );
		}

		constexpr test_t tests[]{
		    { "partner lost cube next one", test_next_cube },
		    { "partner lost cube when", test_lost_when },
		    { "partner lost cube off", test_off },
		    { "partner lost cube missed catch", test_missed_catch },
		    { "partner lost cube only one", test_only_one },
		    { "partner lost cube gone for good", test_gone_for_good },
		    { "partner lost cube again", test_lost_again },
		    { "partner lost cube first carry", test_first_carry },
		    { "partner lost cube after respawn", test_after_respawn },
		    { "partner lost cube falls in step", test_falls_in_step },
		    { "partner lost cube dropper button", test_dropper_button },
		    { "partner lost cube runner has it", test_runner_has_it },
		    { "partner lost cube runner hands over", test_runner_hands_over },
		    { "partner lost cube hands over again", test_hands_over_again },
		    { "partner lost cube runner took it", test_runner_took_it },
		    { "partner lost cube waits on its way", test_waits_on_its_way },
		    { "partner lost cube presses without it", test_presses_without_it },
		    { "partner lost cube runner first", test_runner_first },
		    { "partner lost cube runner throws", test_runner_throws },
		    { "partner lost cube runner brings", test_runner_brings },
		    { "partner lost cube not there yet", test_not_there_yet },
		    { "partner undone work", test_undone },
		    { "partner undone work misplaced", test_undone_misplaced },
		    { "partner undone work other door", test_other_door },
		    { "partner undone work tries", test_undone_tries },
		    { "partner undone work cube", test_undone_cube },
		    { "partner lost cube savestates", test_savestates },
		    { "partner lost cube neighbours", test_neighbours },
		    { "partner lost cube runner gives", test_runner_gives },
		    { "partner undone work runner's pair", test_runners_pair },
		    { "partner undone work alone anew", test_alone_anew },
		    { "partner undone work missing floor", test_missing_floor },
		    { "partner undone work waits before button", test_waits_before_button },
		    { "partner undone work rest ends", test_rest_ends },
		    { "partner undone work ran out", test_ran_out },
		};
	}

	// tests of a lost object and of its own work undone go here, in this file only.
	const add_tests_t add{ tests };
}
