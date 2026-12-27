#include "partner_gates_support.h"
#include "recorded_partner/recovery.h"
#include "recorded_partner/way_back.h"
#include "recorded_partner/way_search.h"
#include "test_partner_run.h"
#include "test_support.h"
#include "tests.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <utility>
#include <vector>

// a partner that walks back to its run (docs/recorded_partner.md, "On foot").
namespace p2sr::tests {
	namespace {
		using recorded_partner::body_item_kind_t;
		using recorded_partner::body_item_t;
		using recorded_partner::clock_save_t;
		using recorded_partner::follow_t;
		using recorded_partner::room_ticks;
		using recorded_partner::trip_most;
		using recorded_partner::view_apart;
		using recorded_partner::walk_turn;
		using recorded_partner::way_phase_t;

		constexpr std::int32_t light_bridge{ 12 };
		constexpr std::int32_t door{ 30 };
		constexpr std::int32_t cube{ 31 };

		// it goes 2 units a tick along x from 600 to 999, jumps at 750 and is let go of at 760.
		constexpr std::int32_t run_end{ 1000 };
		constexpr std::int32_t takeoff{ 750 };
		constexpr double       let_go_at{ 759.0 };
		constexpr vector_t     target_at{ 300.0f, 0.0f, 0.0f };
		constexpr vector_t     fell_to{ 500.0f, 0.0f, 0.0f };

		constexpr std::int32_t set_off_by{ 1300 };
		constexpr std::int32_t over_by{ 3000 };

		constexpr solid_t the_floor{ 0, { -3000.0f, -3000.0f, -64.0f }, { 3000.0f, 3000.0f, 0.0f } };

		solid_t wall_at( std::int32_t entity, float x ) {
			return { entity, { x, -400.0f, 0.0f }, { x + 8.0f, 400.0f, 200.0f } };
		}

		replay_demo_t long_run( ) {
			replay_demo_t demo = walking_run( );
			demo.m_robot       = robot_t::blue;

			for( std::int32_t tick = 600; tick < run_end; ++tick ) {
				if( tick >= 700 ) {
					demo.m_commands.push_back( demo.m_commands.back( ) );
					demo.m_moments.push_back( demo.m_moments.back( ) );
				}

				demos::demo_usercmd_t& command = demo.m_commands[ static_cast< std::size_t >( tick - 600 ) ];
				demos::demo_moment_t&  moment  = demo.m_moments[ static_cast< std::size_t >( tick - 600 ) ];
				command.m_tick                 = tick;
				command.m_command.m_buttons    = 0;
				command.m_command.m_angles     = { 10.0f, 30.0f, 0.0f };
				moment.m_tick                  = tick;
				moment.m_position              = { 2.0f * static_cast< float >( tick - 600 ), 0.0f, 0.0f };
				moment.m_velocity              = { 120.0f, 0.0f, 0.0f };
				moment.m_angles                = command.m_command.m_angles;
			}

			demo.m_on_ground.assign( static_cast< std::size_t >( run_end ), true );
			std::fill( demo.m_on_ground.begin( ) + takeoff + 1, demo.m_on_ground.begin( ) + takeoff + 30, false );
			demo.m_flights.push_back( { takeoff, takeoff + 30, 0, 0 } );

			return demo;
		}

		// with the ground it used, unless it is to have none.
		replay_demo_t with_ground( replay_demo_t demo, bool ground = true ) {
			const demos::robot_track_t own{ };

			if( ground )
				build_ways( demo, &own, nullptr, nullptr );

			return demo;
		}

		// a light bridge stops it in the air once, and it falls to the floor further along its run.
		struct walk_rig_t : hold_rig_t {
			std::int32_t m_now{ 999 };
			bool         m_blocks{ true };
			bool         m_ended{ };
			bool         m_failed{ };
			bool         m_upright{ };       // the game hasn't got it crouched yet
			float        m_step{ };          // the longest step it was seen to make on its way
			float        m_turn{ };          // and turn, in degrees
			float        m_nearest{ 1e6f };  // how near to the runner it walked, across

			explicit walk_rig_t( replay_demo_t demo = with_ground( long_run( ) ) )
			    : hold_rig_t( std::move( demo ), true, true ) {
				portal_world( *this, { 0.0f, 2000.0f, 0.0f }, { 1000.0f, 2000.0f, 0.0f }, true );
				m_entities[ light_bridge ].m_class = "projected_wall_entity";
				m_solids                           = { the_floor };
				m_loose.m_position                 = fell_to;
				m_loose.m_grounded                 = true;
				set( 1, "m_hAttachedObject", -1 );
				set( 2, "m_hAttachedObject", -1 );
				m_replay.set_recovers( true );
				m_replay.start( 1000 );
			}

			way_phase_t phase( ) const {
				return m_replay.way_back( ).m_phase;
			}

			bool fell( ) const {
				return m_replay.fell( ) != body_reason_t::none;
			}

			void tick( ) {
				++m_now;

				player_state_t player{ };
				player.m_position = m_moved_to;

				if( fell( ) && phase( ) == way_phase_t::none )
					player = m_loose;

				player.m_known  = true;
				player.m_ducked = !m_upright && ( command( m_now ).m_buttons & sdk::IN_DUCK ) != 0;

				const double beyond = m_replay.track( ) - let_go_at;
				m_in_way            = m_blocks && beyond >= 0.0 && beyond <= 2.0 ? light_bridge : -1;
				m_replay.set_watched( m_runner );

				const way_phase_t before = phase( );
				const vector_t    from   = m_moved_to;
				const vector_t    looked = command( m_now ).m_angles;
				const follow_t    did    = m_replay.follow( m_now, player );
				m_ended                  = m_ended || did == follow_t::ended;
				m_failed                 = m_failed || did == follow_t::failed;

				if( !on_foot( before ) || m_failed )
					return;

				m_step = std::max( m_step, apart( from, m_moved_to ) );
				m_turn = std::max( m_turn, view_apart( looked, command( m_now ).m_angles ) );

				if( m_runner.m_known )
					m_nearest = std::min( m_nearest, across( m_moved_to, m_runner.m_position ) );
			}

			void play( std::int32_t ticks ) {
				for( std::int32_t count = 0; count < ticks; ++count )
					tick( );
			}

			bool play_to( way_phase_t wanted, std::int32_t last ) {
				while( m_now < last ) {
					tick( );

					if( phase( ) == wanted )
						return true;
				}

				return false;
			}

			// on foot, until it is as far along x.
			bool walk_to( float x ) {
				play_to( way_phase_t::walks, set_off_by );

				while( phase( ) == way_phase_t::walks && m_moved_to.m_x > x )
					tick( );

				return phase( ) == way_phase_t::walks;
			}

			std::uint32_t walks( ) const {
				return m_replay.way_counts( ).m_walks;
			}
		};

		bool expect( bool passed, const char* what ) {
			if( !passed )
				std::printf( "    walk: %s\n", what );

			return passed;
		}

		// its run goes on from there to its end, and nobody saw it jump.
		bool finishes( walk_rig_t& rig, const char* what ) {
			rig.m_blocks = false;
			rig.play_to( way_phase_t::none, over_by );
			rig.play( over_by );

			return expect( rig.m_ended && !rig.m_failed && rig.m_shown && rig.phase( ) == way_phase_t::none, what ) &&
			       expect( !rig.m_pops, "it is teleported while seen" );
		}

		// ---- the walk ------------------------------------------------------------------------

		bool test_walks( ) {
			walk_rig_t rig;
			const bool walks = rig.walk_to( target_at.m_x );
			const bool waits = rig.m_replay.track( ) == 760.0;
			rig.m_blocks     = false;
			rig.play_to( way_phase_t::none, over_by );
			const bool there = apart( rig.m_moved_to, target_at ) <= 4.0f;
			const bool back  = rig.m_replay.track( ) <= takeoff + 1.0 && !rig.fell( );

			return expect( walks && rig.walks( ) == 1, "it doesn't walk" ) &&
			       expect( waits, "its clock goes back before it is there" ) &&
			       expect( there && back, "it doesn't take up its run there" ) &&
			       expect( rig.m_fades == 0, "it fades all the same" ) &&
			       expect( rig.m_step <= 3.0f, "a step of over 3 units" ) &&
			       expect( rig.m_step >= 2.9f, "it is slower than a walk" ) &&
			       expect( rig.m_turn <= walk_turn + 0.01f, "it turns too fast" ) && finishes( rig, "it doesn't end" );
		}

		// it takes up its run looking as that did, with the speed of a walk until then.
		bool test_gently( ) {
			walk_rig_t rig;
			rig.walk_to( 400.0f );
			const vector_t speed = rig.m_velocity;
			const vector_t looks = rig.command( rig.m_now ).m_angles;
			rig.walk_to( target_at.m_x );
			rig.m_blocks = false;

			while( rig.phase( ) == way_phase_t::walks )
				rig.tick( );

			const vector_t there = rig.command( rig.m_now + 1 ).m_angles;

			return expect( speed.m_x < -170.0f && speed.m_x >= -175.1f, "it doesn't move at walking speed" ) &&
			       expect( view_apart( looks, { 0.0f, 180.0f, 0.0f } ) < 1.0f, "it doesn't look where it goes" ) &&
			       expect( view_apart( there, { 10.0f, 30.0f, 0.0f } ) < 1.0f, "its view jumps as it plays on" );
		}

		// the cube that dissolved in its hands drifts on where it stands.
		bool test_dissolved( ) {
			walk_rig_t rig;
			rig.m_solids.push_back( { cube, { 480.0f, -20.0f, 20.0f }, { 520.0f, 20.0f, 60.0f } } );
			rig.set( cube, "m_CollisionGroup", 16 );

			walk_rig_t lies;
			lies.m_solids.push_back( { cube, { 480.0f, -20.0f, 20.0f }, { 520.0f, 20.0f, 60.0f } } );
			lies.set( cube, "m_CollisionGroup", 0 );

			return expect( rig.walk_to( 420.0f ), "what is left of its cube holds it" ) &&
			       expect( !lies.walk_to( 420.0f ), "it walks through a cube" );
		}

		// over a kerb it is on it, not in it, and back on the floor after that.
		bool test_kerb( ) {
			walk_rig_t rig;
			rig.m_solids.push_back( { 0, { 396.0f, -400.0f, 0.0f }, { 404.0f, 400.0f, 16.0f } } );
			bool right = rig.walk_to( 450.0f );

			while( right && rig.phase( ) == way_phase_t::walks && rig.m_moved_to.m_x > 350.0f ) {
				rig.tick( );
				const bool on_it = std::fabs( rig.m_moved_to.m_x - 400.0f ) < 20.0f;
				right            = std::fabs( rig.m_moved_to.m_z - ( on_it ? 16.0f : 0.0f ) ) < 0.1f;
				right            = right && rig.m_velocity.m_z == 0.0f;
			}

			return expect( right && rig.phase( ) == way_phase_t::walks, "it walks through a kerb" ) &&
			       finishes( rig, "it doesn't end after a kerb" );
		}

		// the first piece is low, and it still stands: it doesn't go before it is down.
		bool test_crouches_first( ) {
			walk_rig_t rig;
			rig.m_solids.push_back( { 0, { 420.0f, -400.0f, 50.0f }, { 480.0f, 400.0f, 200.0f } } );
			rig.m_upright    = true;
			const bool walks = rig.play_to( way_phase_t::walks, set_off_by );
			rig.play( 10 );
			const bool waits = apart( rig.m_moved_to, fell_to ) == 0.0f;
			const bool ducks = ( rig.command( rig.m_now + 1 ).m_buttons & sdk::IN_DUCK ) != 0;
			rig.m_upright    = false;
			rig.play( 10 );

			return expect( walks && waits, "it walks into a low passage upright" ) &&
			       expect( ducks, "it doesn't crouch for a low passage" ) &&
			       expect( rig.m_moved_to.m_x < 480.0f, "it doesn't go on crouched" ) &&
			       finishes( rig, "it doesn't end after a low passage" ) && expect( rig.m_fades == 0, "it fades there" );
		}

		// ---- the fade instead ----------------------------------------------------------------

		bool test_no_way( ) {
			walk_rig_t shut;
			shut.m_solids.push_back( wall_at( 0, 400.0f ) );
			shut.play_to( way_phase_t::fades_out, set_off_by );

			walk_rig_t bare( with_ground( long_run( ), false ) );
			bare.play_to( way_phase_t::fades_out, set_off_by );

			return expect( shut.walks( ) == 0 && shut.m_fades == 1, "it doesn't fade with a wall in its way" ) &&
			       expect( bare.walks( ) == 0 && bare.m_fades == 1, "it doesn't fade without ground" ) &&
			       finishes( shut, "it doesn't get past a wall" ) && finishes( bare, "it doesn't get back without ground" );
		}

		// something on its way changes: it fades from where it is.
		template < typename change_t >
		bool fades_from_there( change_t change, const char* what ) {
			walk_rig_t rig;
			const bool walks = rig.walk_to( 420.0f );
			change( rig );
			const bool fades = rig.play_to( way_phase_t::fades_out, rig.m_now + 40 );
			const bool there = rig.m_moved_to.m_x > 360.0f && !rig.m_shown;

			return expect( walks && fades && there, what ) && finishes( rig, "it doesn't get back after a change" );
		}

		bool test_changes( ) {
			return fades_from_there( []( walk_rig_t& rig ) { rig.m_solids.push_back( wall_at( door, 370.0f ) ); },
			                         "it walks through a door that shut" ) &&
			       fades_from_there(
			           []( walk_rig_t& rig ) {
				           rig.m_solids = { { 0, { -3000.0f, -3000.0f, -64.0f }, { 340.0f, 3000.0f, 0.0f } },
				                            { 0, { 400.0f, -3000.0f, -64.0f }, { 3000.0f, 3000.0f, 0.0f } } };
			           },
			           "it walks over a floor that went" ) &&
			       fades_from_there( []( walk_rig_t& rig ) { rig.m_entities[ 20 ].m_position = { 370.0f, 40.0f, 56.0f }; },
			                         "it walks past a portal that came" ) &&
			       fades_from_there( []( walk_rig_t& rig ) { rig.m_trace = false; }, "it walks without an answer" );
		}

		// ---- the runner in its way -----------------------------------------------------------

		void stand( walk_rig_t& rig, const vector_t& at ) {
			rig.m_runner.m_known    = true;
			rig.m_runner.m_grounded = true;
			rig.m_runner.m_position = at;
		}

		bool test_lets_by( ) {
			walk_rig_t rig;
			rig.walk_to( 450.0f );
			stand( rig, { 380.0f, 0.0f, 0.0f } );
			rig.play( 40 );
			const vector_t waits_at = rig.m_moved_to;
			const vector_t speed    = rig.m_velocity;
			rig.play( 20 );
			const bool waits = rig.phase( ) == way_phase_t::walks && apart( waits_at, rig.m_moved_to ) == 0.0f;
			stand( rig, { 380.0f, 500.0f, 0.0f } );

			return expect( waits && apart( speed, { } ) == 0.0f, "it doesn't wait for the runner" ) &&
			       expect( rig.m_nearest >= 32.0f && rig.m_nearest <= 36.0f, "it doesn't stop at the runner" ) &&
			       finishes( rig, "it doesn't walk on" ) && expect( rig.m_fades == 0, "it fades for one who goes on" );
		}

		solid_t cube_at( float x ) {
			return { cube, { x - 18.0f, -18.0f, 20.0f }, { x + 18.0f, 18.0f, 56.0f } };
		}

		// with a cube in its own hands too, which is between them.
		bool test_waits_holding( ) {
			walk_rig_t rig;
			rig.walk_to( 450.0f );
			rig.set( 1, "m_hAttachedObject", cube );
			rig.m_solids.push_back( cube_at( rig.m_moved_to.m_x - 40.0f ) );
			rig.m_solids.push_back( { 2, { 364.0f, -16.0f, 0.0f }, { 396.0f, 16.0f, 72.0f } } );
			stand( rig, { 380.0f, 0.0f, 0.0f } );
			rig.play( 50 );

			return expect( rig.phase( ) == way_phase_t::walks, "it doesn't wait with a cube in its hands" ) &&
			       expect( rig.m_nearest >= 32.0f && rig.m_nearest <= 36.0f, "it stops elsewhere with a cube" );
		}

		// the runner stands beside its way, and only what they hold is in it.
		bool test_waits_for_held( ) {
			walk_rig_t rig;
			rig.walk_to( 450.0f );
			stand( rig, { 380.0f, 60.0f, 0.0f } );
			rig.set( 2, "m_hAttachedObject", cube );
			rig.m_solids.push_back( cube_at( 380.0f ) );
			rig.play( 40 );
			const bool waits = rig.phase( ) == way_phase_t::walks && rig.m_moved_to.m_x >= 414.0f;
			const bool near  = rig.m_moved_to.m_x <= 418.0f;
			rig.m_solids.pop_back( );
			rig.set( 2, "m_hAttachedObject", -1 );

			return expect( waits, "it doesn't wait for the runner's cube" ) && expect( near, "it waits too far off" ) &&
			       finishes( rig, "it doesn't walk on after a cube" ) && expect( rig.m_fades == 0, "it fades for a cube" );
		}

		// they stand in it already, behind it: it walks out of them.
		bool test_walks_out( ) {
			walk_rig_t rig;
			rig.walk_to( 450.0f );
			stand( rig, rig.m_moved_to );
			rig.m_runner.m_position.m_x += 10.0f;
			const vector_t from = rig.m_moved_to;
			rig.play( 20 );

			return expect( from.m_x - rig.m_moved_to.m_x > 50.0f, "a runner behind it holds it" );
		}

		bool test_runner_stays( ) {
			walk_rig_t rig;
			rig.walk_to( 450.0f );
			stand( rig, { 380.0f, 0.0f, 0.0f } );
			rig.play( 12 + room_ticks );
			const bool still = rig.phase( ) == way_phase_t::walks;
			const bool fades = rig.play_to( way_phase_t::fades_out, rig.m_now + 8 );

			return expect( still, "it doesn't wait a second" ) && expect( fades, "it waits for good" ) &&
			       finishes( rig, "it doesn't get back past the runner" );
		}

		// they step in its way again and again: the whole way has its limit too.
		bool test_whole_way( ) {
			walk_rig_t rig;
			rig.walk_to( 490.0f );
			const std::int32_t began = rig.m_replay.way_back( ).m_began;

			while( rig.phase( ) == way_phase_t::walks && rig.m_now < over_by ) {
				const bool in_way = rig.m_now % 55 < 50;
				stand( rig, in_way ? vector_t{ rig.m_moved_to.m_x - 34.0f, 0.0f, 0.0f } : vector_t{ 0.0f, 900.0f, 0.0f } );
				rig.tick( );
			}

			return expect( rig.phase( ) == way_phase_t::fades_out && rig.m_now - began == trip_most,
			               "its way takes longer than 10 seconds" ) &&
			       finishes( rig, "it doesn't get back after 10 seconds" );
		}

		// ---- where it goes to is gone --------------------------------------------------------

		// what it needs under it from one tick of its run to another, ours a part of the floor by itself.
		void add_floor( replay_demo_t& demo, std::int32_t first, std::int32_t last ) {
			body_item_t item{ };
			item.m_kind  = body_item_kind_t::floor;
			item.m_tick  = first;
			item.m_until = last;
			demo.m_items.push_back( item );
		}

		solid_t part_at( std::int32_t entity, float x ) {
			return { entity, { x - 39.0f, -50.0f, -64.0f }, { x + 1.0f, 50.0f, 0.0f } };
		}

		// each time it comes there, the ground for that is gone: on to the next, twice on foot, then by the fade.
		bool test_moves_on( ) {
			replay_demo_t demo = long_run( );

			for( std::int32_t part = 3; part >= 0; --part )
				add_floor( demo, takeoff - 20 * part - 19, takeoff - 20 * part );

			walk_rig_t rig( with_ground( demo ) );

			for( std::int32_t part = 0; part < 4; ++part )
				rig.m_solids.push_back( part_at( door + part, target_at.m_x - 40.0f * static_cast< float >( part ) ) );

			const std::vector< solid_t > whole = rig.m_solids;

			std::vector< std::int32_t > targets;

			while( rig.m_now < over_by && rig.phase( ) != way_phase_t::fades_out ) {
				rig.tick( );
				const std::int32_t target = rig.m_replay.way_back( ).m_target;
				const bool         walks  = rig.phase( ) == way_phase_t::walks;

				if( walks && ( targets.empty( ) || targets.back( ) != target ) )
					targets.push_back( target );

				// the part it comes to goes.
				if( walks && !targets.empty( ) && rig.m_solids.size( ) > 1 &&
				    rig.m_moved_to.m_x < rig.m_solids[ 1 ].m_maxs.m_x + 20.0f )
					rig.m_solids.erase( rig.m_solids.begin( ) + 1 );
			}

			const bool falls = targets.size( ) == 3 && targets[ 0 ] == takeoff && targets[ 1 ] < targets[ 0 ] &&
			                   targets[ 2 ] < targets[ 1 ];

			if( !expect( falls, "it doesn't walk on twice" ) )
				return false;

			// its run goes over all of them.
			rig.m_solids = whole;

			return expect( rig.walks( ) == 3 && rig.m_fades == 1, "it doesn't fade the third time" ) &&
			       expect( rig.m_replay.way_back( ).m_target < targets.back( ), "it fades to where it can't go on" ) &&
			       finishes( rig, "it doesn't get back" );
		}

		// ---- cut short -----------------------------------------------------------------------

		bool shown_after( walk_rig_t& rig, const char* what ) {
			return expect( rig.m_shown && rig.phase( ) == way_phase_t::none, what );
		}

		// it comes to a phase of its way; changes: something shuts on its walk, so it fades.
		bool rig_in( walk_rig_t& rig, way_phase_t wanted, bool changes ) {
			if( changes && rig.walk_to( 420.0f ) )
				rig.m_solids.push_back( wall_at( door, 370.0f ) );

			return rig.play_to( wanted, over_by );
		}

		// how a way ends before it is over: a release, another start, a savestate's load, a game that refuses it.
		enum class ends_by_t {
			release,
			start,
			load,
			refusal
		};

		void end_by( walk_rig_t& rig, ends_by_t ends_by, const clock_save_t& save ) {
			switch( ends_by ) {
			case ends_by_t::release:
				rig.m_replay.release( );
				break;

			case ends_by_t::start:
				rig.m_replay.start( 5000 );
				break;

			case ends_by_t::load:
				rig.m_replay.load_clock( save );
				break;

			case ends_by_t::refusal:
				rig.m_refuses = true;

				while( !rig.m_failed && rig.m_now < over_by )
					rig.tick( );

				break;
			}
		}

		// whatever ends it leaves it seen and off its way.
		bool cut_short( way_phase_t phase, bool changes, ends_by_t ends_by ) {
			const auto   rig = std::make_unique< walk_rig_t >( );
			clock_save_t save;
			rig->play( 40 );
			rig->m_replay.save_clock( save );
			const bool came = rig_in( *rig, phase, changes );
			end_by( *rig, ends_by, save );

			const bool loaded = ends_by != ends_by_t::load || ( rig->m_replay.track( ) == 639.0 && !rig->fell( ) );

			return expect( came, "it doesn't come to a phase" ) && expect( loaded, "not where the savestate has it" ) &&
			       expect( ends_by != ends_by_t::refusal || rig->m_failed, "a refused placement goes on" ) &&
			       expect( rig->m_shown && rig->phase( ) == way_phase_t::none, "it isn't seen, or still on its way" );
		}

		bool test_cut_short( ) {
			constexpr ends_by_t   ends[]{ ends_by_t::release, ends_by_t::start, ends_by_t::load, ends_by_t::refusal };
			constexpr way_phase_t phases[]{ way_phase_t::looks, way_phase_t::walks, way_phase_t::fades_out,
			                                way_phase_t::unseen, way_phase_t::fades_in };

			for( const way_phase_t phase : phases ) {
				for( const ends_by_t ends_by : ends ) {
					if( !cut_short( phase, !on_foot( phase ), ends_by ) )
						return false;
				}
			}

			return true;
		}

		// a savestate made on foot has it where it fell: it sets off again, and its run comes to its end.
		bool saved_in( way_phase_t wanted, std::int32_t later, std::int32_t until ) {
			const auto   made = std::make_unique< walk_rig_t >( );
			walk_rig_t&  rig  = *made;
			clock_save_t save;
			rig.play_to( wanted, set_off_by );
			rig.play( later );
			rig.m_replay.save_clock( save );
			const vector_t at = rig.m_moved_to;
			rig.play( until );
			rig.m_replay.load_clock( save );
			rig.m_loose.m_position = at;
			const bool fell        = rig.fell( ) && rig.m_replay.track( ) == 760.0;
			const bool walks       = rig.play_to( way_phase_t::walks, rig.m_now + 100 );
			const bool ends        = finishes( rig, "its run doesn't end after a load" );

			return expect( !save.m_unseen, "saved as unseen on foot" ) && expect( fell, "it isn't where it fell" ) &&
			       expect( walks, "it doesn't walk after a load" ) && ends;
		}

		bool test_savestates( ) {
			return saved_in( way_phase_t::looks, 0, 5 ) && saved_in( way_phase_t::walks, 20, 5 ) &&
			       saved_in( way_phase_t::walks, 20, 300 );
		}

		constexpr test_t tests[]{
		    { "partner walk walks", test_walks },
		    { "partner walk gently", test_gently },
		    { "partner walk dissolved", test_dissolved },
		    { "partner walk kerb", test_kerb },
		    { "partner walk crouches first", test_crouches_first },
		    { "partner walk no way", test_no_way },
		    { "partner walk changes", test_changes },
		    { "partner walk lets by", test_lets_by },
		    { "partner walk waits holding", test_waits_holding },
		    { "partner walk waits for held", test_waits_for_held },
		    { "partner walk walks out", test_walks_out },
		    { "partner walk runner stays", test_runner_stays },
		    { "partner walk whole way", test_whole_way },
		    { "partner walk moves on", test_moves_on },
		    { "partner walk cut short", test_cut_short },
		    { "partner walk savestates", test_savestates },
		};
	}

	// partner walk tests go here, in this file only.
	test_table_t partner_walk_tests( ) noexcept {
		return make_table( tests );
	}
}
