#include "demo_files/demo_robot_track.h"
#include "demo_files/map_io.h"
#include "partner_gates_support.h"
#include "recorded_partner/way_ground.h"
#include "recorded_partner/way_search.h"
#include "test_support.h"
#include "tests.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

// the ground a run used and a way on foot over it (docs/recorded_partner.md, "On foot").
namespace p2sr::tests {
	namespace {
		using recorded_partner::body_world_t;
		using recorded_partner::piece_t;
		using recorded_partner::pieces_a_tick;
		using recorded_partner::search_most;
		using recorded_partner::search_t;
		using recorded_partner::walk_most;
		using recorded_partner::way_box_t;
		using recorded_partner::way_ground_t;
		using recorded_partner::way_place_t;
		using recorded_partner::way_search_t;

		constexpr std::int32_t partner{ 1 };
		constexpr std::int32_t runner{ 2 };
		constexpr std::int32_t door{ 30 };
		constexpr std::int32_t cube{ 31 };

		constexpr solid_t wide_floor{ 0, { -3000.0f, -3000.0f, -64.0f }, { 3000.0f, 3000.0f, 0.0f } };

		bool expect( bool passed, const char* what ) {
			if( !passed )
				std::printf( "    way: %s\n", what );

			return passed;
		}

		// ---- the ground of a run --------------------------------------------------------------

		// a robot goes along x, 4 units a tick from the run's 0, and stands every tenth tick only.
		replay_demo_t hopping_run( std::int32_t ticks, float height ) {
			replay_demo_t demo{ };
			demo.m_robot = robot_t::blue;
			demo.m_on_ground.assign( static_cast< std::size_t >( ticks ), false );

			for( std::int32_t tick = 0; tick < ticks; ++tick ) {
				const bool stands = tick % 10 == 0;
				const auto x      = static_cast< float >( 4 * tick );
				demo.m_moments.push_back( { tick, { x, 0.0f, stands ? 0.0f : height }, { }, { }, 0, 0, tick } );
				demo.m_on_ground[ static_cast< std::size_t >( tick ) ] = stands;
			}

			return demo;
		}

		// the ground of what the partner did, the runner's track and the map's entities where given.
		way_ground_t ground_of( replay_demo_t demo, const demos::robot_track_t* theirs = nullptr,
		                        const demos::map_io_t* io = nullptr, const demos::robot_track_t& own = { } ) {
			build_ways( demo, &own, theirs, io );
			return demo.m_ways;
		}

		// a place of the ground is within a cell of there.
		bool trodden( const way_ground_t& ground, const vector_t& at ) {
			return std::any_of( ground.m_places.begin( ), ground.m_places.end( ), [ & ]( const way_place_t& place ) {
				return across( place.m_at, at ) <= 32.0f && std::fabs( place.m_floor - at.m_z ) < 1.0f;
			} );
		}

		bool test_under_hops( ) {
			const way_ground_t low  = ground_of( hopping_run( 200, 45.0f ) );
			const way_ground_t high = ground_of( hopping_run( 200, 70.0f ) );
			bool               all  = true;

			for( float x = 0.0f; x < 780.0f; x += 32.0f )
				all = all && trodden( low, { x, 0.0f, 0.0f } );

			return expect( all, "a hop has no ground under it" ) &&
			       expect( low.m_places.size( ) == 25, "not one place a cell" ) &&
			       expect( low.m_pairs > low.m_places.size( ), "no pairs of places" ) &&
			       expect( high.m_places.size( ) == 20, "ground 70 units under a robot counts" );
		}

		// neither where it is dead, nor in a funnel, nor in the air before a portal.
		bool test_left_out( ) {
			replay_demo_t demo = hopping_run( 200, 45.0f );
			demo.m_on_ground.assign( 200, true );
			demo.m_deaths = { 50 };

			for( std::int32_t tick = 60; tick < 200; ++tick )
				demo.m_moments[ static_cast< std::size_t >( tick ) ].m_position.m_x += 8000.0f;

			demos::robot_track_t own{ };
			own.m_funnels = { { 100, 40 }, { 150, -1 } };

			// it takes off at 180 and goes through one at 190.
			std::fill( demo.m_on_ground.begin( ) + 181, demo.m_on_ground.end( ), false );

			for( std::int32_t tick = 190; tick < 200; ++tick )
				demo.m_moments[ static_cast< std::size_t >( tick ) ].m_position.m_x += 8000.0f;

			const way_ground_t ground = ground_of( demo, nullptr, nullptr, own );

			return expect( trodden( ground, { 180.0f, 0.0f, 0.0f } ), "it was there alive" ) &&
			       expect( !trodden( ground, { 234.0f, 0.0f, 0.0f } ), "ground where it was dead" ) &&
			       expect( trodden( ground, { 8300.0f, 0.0f, 0.0f } ), "none after its respawn" ) &&
			       expect( !trodden( ground, { 8500.0f, 0.0f, 0.0f } ), "ground in a funnel" ) &&
			       expect( !trodden( ground, { 16780.0f, 0.0f, 0.0f } ), "ground behind a portal it flew out of" );
		}

		demos::robot_track_t runner_track( std::int32_t from, std::int32_t to ) {
			demos::robot_track_t track{ };
			track.m_grounds = { { 0, 0 } };

			for( std::int32_t tick = from; tick < to; ++tick )
				track.m_moments.push_back( { tick, { static_cast< float >( 4 * tick ), 0.0f, 0.0f }, { }, false } );

			return track;
		}

		demos::map_io_entity_t brush( const char* class_name, float x ) {
			demos::map_io_entity_t entity{ };
			entity.m_class_name = class_name;
			entity.m_box        = true;
			entity.m_mins       = { x, -100.0f, 0.0f };
			entity.m_maxs       = { x + 8.0f, 100.0f, 128.0f };

			return entity;
		}

		bool test_boxes( ) {
			demos::map_io_t io{ };
			io.m_entities = { brush( "trigger_portal_cleanser", 0.0f ), brush( "func_brush", 100.0f ),
			                  brush( "trigger_catapult", 200.0f ) };

			const way_ground_t ground = ground_of( hopping_run( 20, 45.0f ), nullptr, &io );

			return expect( ground.m_boxes.size( ) == 2, "not the fizzler and the faith plate" ) &&
			       expect( ground.m_boxes[ 1 ].m_mins.m_x == 200.0f, "another box than the faith plate's" );
		}

		// ---- a game of boxes ------------------------------------------------------------------

		struct game_t {
			std::vector< solid_t > m_solids{ wide_floor };
			vector_t               m_portal{ 0.0f, 0.0f, -9000.0f };  // one of a linked pair
			bool                   m_answers{ true };
			std::int32_t           m_held{ -1 };
			std::int32_t           m_runner_held{ -1 };
			std::int32_t           m_dissolves{ -1 };

			static bool sweep_past( void* context, const vector_t& from, const vector_t& to, const vector_t& mins,
			                        const vector_t& maxs, const std::int32_t* past, std::size_t count, sweep_t& out ) {
				const game_t& game = *static_cast< game_t* >( context );
				sweep_listed( game.m_solids, from, to, mins, maxs, past, count, false, out );

				return game.m_answers;
			}

			static bool portal_near( void* context, const vector_t& place, float reach ) {
				return apart( static_cast< game_t* >( context )->m_portal, place ) <= reach;
			}

			static bool dissolves( void* context, std::int32_t entity ) {
				return static_cast< game_t* >( context )->m_dissolves == entity;
			}

			body_world_t world( ) {
				body_world_t world{ };
				world.m_context       = this;
				world.m_sweep_past    = sweep_past;
				world.m_portal_near   = portal_near;
				world.m_runner_entity = runner;
				world.m_held_entity   = m_held;
				world.m_runner_held   = m_runner_held;
				world.m_dissolves     = dissolves;

				return world;
			}
		};

		solid_t robot( std::int32_t entity, float x ) {
			return { entity, { x - 16.0f, -16.0f, 0.0f }, { x + 16.0f, 16.0f, 72.0f } };
		}

		// a wall across the way at 28 to 36, of the world's or an entity's, from a height up.
		solid_t wall( std::int32_t entity, float from = 0.0f, float to = 200.0f ) {
			return { entity, { 28.0f, -200.0f, from }, { 36.0f, 200.0f, to } };
		}

		// a floor from one x to another.
		solid_t floor_part( std::int32_t entity, float from, float to, float height = 0.0f ) {
			return { entity, { from, -200.0f, height - 64.0f }, { to, 200.0f, height } };
		}

		// the piece from 0 to 64, up or down by so much.
		piece_t piece_in( game_t game, float rise = 0.0f, const way_ground_t& ground = { } ) {
			const body_world_t world = game.world( );

			return way_piece( ground, world, { }, { 60.0f, 0.0f, rise } );
		}

		// one that ends nearer than the partner is wide.
		piece_t short_piece_in( game_t game ) {
			return way_piece( { }, game.world( ), { }, { 24.0f, 0.0f, 0.0f } );
		}

		piece_t with( std::vector< solid_t > solids, bool floor = true, float rise = 0.0f ) {
			game_t game;

			if( !floor )
				game.m_solids.clear( );

			game.m_solids.insert( game.m_solids.end( ), solids.begin( ), solids.end( ) );

			return piece_in( game, rise );
		}

		bool test_piece_free( ) {
			return expect( with( { } ) == piece_t::free, "an open floor isn't free" ) &&
			       expect( with( { robot( partner, 0.0f ) } ) == piece_t::free, "it is in its own way" ) &&
			       expect( with( { wall( 0, 0.0f, 17.0f ) } ) == piece_t::free, "a step is in its way" ) &&
			       expect( with( { wall( 0, 60.0f ) } ) == piece_t::ducked, "it doesn't crouch" ) &&
			       expect( with( { wall( 0, 30.0f ) } ) == piece_t::blocked, "it goes where nobody fits" );
		}

		bool test_piece_solid( ) {
			game_t silent;
			silent.m_answers = false;

			return expect( with( { wall( 0 ) } ) == piece_t::blocked, "through a wall" ) &&
			       expect( with( { wall( 0, 19.0f, 24.0f ) } ) == piece_t::blocked, "through a low wall" ) &&
			       expect( with( { wall( door ) } ) == piece_t::blocked, "through a shut door" ) &&
			       expect( piece_in( silent ) == piece_t::blocked, "without an answer" );
		}

		// the robots and what the partner holds aren't in the way, but what is behind them is.
		bool test_piece_behind( ) {
			game_t holds;
			holds.m_held = cube;
			holds.m_solids.push_back( robot( partner, 0.0f ) );
			holds.m_solids.push_back( { cube, { 20.0f, -20.0f, 20.0f }, { 60.0f, 20.0f, 60.0f } } );
			game_t lies      = holds;
			lies.m_held      = -1;
			game_t gone      = lies;
			gone.m_dissolves = cube;

			return expect( with( { robot( partner, 0.0f ), robot( runner, 60.0f ) } ) == piece_t::free,
			               "the runner is in the way" ) &&
			       expect( with( { robot( partner, 0.0f ), robot( runner, 20.0f ), wall( door ) } ) == piece_t::blocked,
			               "through a door behind the runner" ) &&
			       expect( piece_in( holds ) == piece_t::free, "what it holds is in the way" ) &&
			       expect( piece_in( gone ) == piece_t::free, "what is left of a cube is in the way" ) &&
			       expect( piece_in( lies ) == piece_t::blocked, "through a cube" );
		}

		// several of them at once, and a door is still in the way behind all of them.
		bool test_piece_several( ) {
			game_t crowd;
			crowd.m_held        = cube;
			crowd.m_runner_held = cube + 1;
			crowd.m_dissolves   = cube + 2;
			crowd.m_solids.push_back( robot( partner, 0.0f ) );
			crowd.m_solids.push_back( robot( runner, 50.0f ) );

			for( std::int32_t held = cube; held < cube + 3; ++held )
				crowd.m_solids.push_back( { held, { 10.0f, -20.0f, 20.0f }, { 50.0f, 20.0f, 60.0f } } );

			game_t behind = crowd;
			behind.m_solids.push_back( { door, { 38.0f, -200.0f, 0.0f }, { 39.0f, 200.0f, 200.0f } } );

			return expect( piece_in( crowd ) == piece_t::free, "the runner and what they both hold are in the way" ) &&
			       expect( piece_in( behind ) == piece_t::blocked, "through a door behind all of them" ) &&
			       expect( short_piece_in( crowd ) == piece_t::free, "a short piece isn't free" ) &&
			       expect( short_piece_in( behind ) == piece_t::blocked, "through a door just ahead of it" );
		}

		// what is on the floor between the ends is stepped over with the head over it too, and never both up and down.
		bool test_piece_uneven( ) {
			const solid_t kerb = wall( 0, 0.0f, 16.0f );
			const solid_t dip  = floor_part( 0, 45.0f, 300.0f, -16.0f );

			return expect( with( { kerb, wall( 0, 80.0f ) } ) == piece_t::ducked, "its head goes through a lintel" ) &&
			       expect( with( { kerb, wall( 0, 50.0f ) } ) == piece_t::blocked, "it fits between a kerb and a lintel" ) &&
			       expect( with( { floor_part( 0, -200.0f, 28.0f ), kerb, dip }, false, -16.0f ) == piece_t::blocked,
			               "up a step and down two" );
		}

		bool test_piece_floor( ) {
			// a gap it can fall into, one it can't, a bridge or a lift over it, and a floor it can't step to.
			const solid_t before = floor_part( 0, -200.0f, 10.0f );
			const solid_t after  = floor_part( 0, 60.0f, 300.0f );

			return expect( with( { before, after }, false ) == piece_t::blocked, "over a gap" ) &&
			       expect( with( { before, floor_part( 0, 35.0f, 300.0f ) }, false ) == piece_t::free,
			               "not over a gap it can't fall into" ) &&
			       expect( with( { before, after, floor_part( door, 10.0f, 60.0f ) }, false ) == piece_t::blocked,
			               "over a floor that isn't the world's" ) &&
			       expect( with( { before, floor_part( 0, 10.0f, 300.0f, 17.0f ) }, false, 17.0f ) == piece_t::free,
			               "not up a step" ) &&
			       expect( with( { before, floor_part( 0, 10.0f, 300.0f, 20.0f ) }, false, 20.0f ) == piece_t::blocked,
			               "up more than a step" ) &&
			       expect( with( { before, floor_part( 0, 10.0f, 300.0f, -20.0f ) }, false, -20.0f ) == piece_t::blocked,
			               "down more than a step" );
		}

		bool test_piece_portal( ) {
			game_t near;
			near.m_portal = { 30.0f, 60.0f, 56.0f };
			game_t far;
			far.m_portal = { 30.0f, 90.0f, 56.0f };

			return expect( piece_in( near ) == piece_t::blocked, "past a linked portal" ) &&
			       expect( piece_in( far ) == piece_t::free, "not past one that is far" );
		}

		bool test_piece_box( ) {
			way_ground_t ground{ };
			ground.m_boxes      = { { { 28.0f, -100.0f, 0.0f }, { 36.0f, 100.0f, 128.0f } } };
			way_ground_t beside = ground;
			beside.m_boxes      = { { { 28.0f, 17.0f, 0.0f }, { 36.0f, 100.0f, 128.0f } } };

			return expect( piece_in( { }, 0.0f, ground ) == piece_t::blocked, "through a fizzler" ) &&
			       expect( piece_in( { }, 0.0f, beside ) == piece_t::free, "not past a fizzler" );
		}

		// ---- a way over it --------------------------------------------------------------------

		// places every so many units over a stretch of floor.
		way_ground_t field( float length, float width, std::int32_t tick = -1, float every = 32.0f ) {
			way_ground_t ground{ };

			for( float x = 0.0f; x <= length; x += every ) {
				for( float y = 0.0f; y <= width; y += every )
					ground.m_places.push_back( { { x, y, 0.0f }, 0.0f, tick } );
			}

			for( const way_place_t& from : ground.m_places )
				ground.m_pairs += static_cast< std::size_t >( std::count_if(
				    ground.m_places.begin( ), ground.m_places.end( ),
				    [ & ]( const way_place_t& to ) { return in_reach( from.m_at, to ); } ) );

			return ground;
		}

		struct looked_t {
			search_t     m_found{ search_t::none };
			std::int32_t m_ticks{ };
			std::int32_t m_most{ };       // pieces in a tick
			bool         m_allocated{ };  // while it looked
			way_search_t m_search;
		};

		looked_t look( const way_ground_t& ground, game_t game, const vector_t& to, std::int32_t until = 0 ) {
			looked_t looked;
			reserve_search( ground, looked.m_search );

			const auto* nodes   = looked.m_search.m_nodes.data( );
			const auto* tries   = looked.m_search.m_tries.data( );
			const auto* corners = looked.m_search.m_corners.data( );
			const bool  begun   = begin_search( ground, { }, to, until, looked.m_search );
			looked.m_found      = begun ? search_t::looks : search_t::none;

			while( looked.m_found == search_t::looks && looked.m_ticks < 1000 ) {
				const std::int32_t before = looked.m_search.m_pieces;
				looked.m_found            = search_on( ground, game.world( ), looked.m_search );
				looked.m_most             = std::max( looked.m_most, looked.m_search.m_pieces - before );
				++looked.m_ticks;
			}

			looked.m_allocated = nodes != looked.m_search.m_nodes.data( ) || tries != looked.m_search.m_tries.data( ) ||
			                     corners != looked.m_search.m_corners.data( );

			return looked;
		}

		// round a wall, not through it: from the start to the goal in pieces no longer than one may be.
		bool test_round( ) {
			game_t game;
			game.m_solids.push_back( { 0, { 90.0f, -200.0f, 0.0f }, { 110.0f, 150.0f, 200.0f } } );
			const looked_t looked  = look( field( 256.0f, 256.0f ), game, { 200.0f, 0.0f, 0.0f } );
			const auto&    corners = looked.m_search.m_corners;

			if( !expect( looked.m_found == search_t::found && !corners.empty( ), "no way round a wall" ) )
				return false;

			float most = 0.0f;
			float side = 0.0f;

			for( std::size_t index = 1; index < corners.size( ); ++index ) {
				most = std::max( most, apart( corners[ index - 1 ].m_at, corners[ index ].m_at ) );
				side = std::max( side, corners[ index ].m_at.m_y );
			}

			return expect( apart( corners.front( ).m_at, { } ) == 0.0f, "not from where it is" ) &&
			       expect( apart( corners.back( ).m_at, { 200.0f, 0.0f, 0.0f } ) == 0.0f, "not to where it goes" ) &&
			       expect( most <= 64.0f && side >= 166.0f, "it cuts the corner" ) &&
			       expect( !looked.m_allocated, "it allocates" );
		}

		// the places lie in the air: the way is on the floor under them.
		bool test_puts_down( ) {
			way_ground_t ground = field( 256.0f, 0.0f );

			for( way_place_t& place : ground.m_places )
				place.m_at.m_z = 45.0f;

			const looked_t looked = look( ground, { }, { 200.0f, 0.0f, 0.0f } );
			bool           low    = looked.m_found == search_t::found;

			for( const auto& corner : looked.m_search.m_corners )
				low = low && std::fabs( corner.m_at.m_z ) < 0.1f;

			return expect( low, "it walks in the air" );
		}

		bool test_limits( ) {
			// the goal is behind a wall, with more ground before it than it may look at.
			game_t shut;
			shut.m_solids.push_back( { 0, { 700.0f, -3000.0f, 0.0f }, { 710.0f, 3000.0f, 200.0f } } );
			game_t block;
			block.m_solids.push_back( { 0, { 280.0f, 280.0f, 0.0f }, { 320.0f, 320.0f, 200.0f } } );
			const looked_t wide  = look( field( 700.0f, 700.0f, -1, 12.0f ), block, { 300.0f, 300.0f, 0.0f } );
			const looked_t small = look( field( 256.0f, 0.0f ), shut, { 740.0f, 0.0f, 0.0f } );

			// it takes a tick more for each corner.
			const looked_t near = look( field( 1600.0f, 0.0f ), { }, { 780.0f, 0.0f, 0.0f } );
			const looked_t far  = look( field( 1600.0f, 0.0f ), { }, { 880.0f, 0.0f, 0.0f } );

			return expect( wide.m_found == search_t::none && wide.m_ticks == search_most, "it looks for too long" ) &&
			       expect( wide.m_most == pieces_a_tick, "it tries too many pieces a tick" ) &&
			       expect( small.m_found == search_t::none && small.m_ticks == 1, "it looks on with nothing left" ) &&
			       expect( near.m_found == search_t::found && walk_ticks( near.m_search ) <= walk_most,
			               "no way 780 units long" ) &&
			       expect( far.m_found == search_t::none, "a walk of over 5 seconds" );
		}

		// only ground the run used by then, and only from the world's floor.
		bool test_grounds( ) {
			const way_ground_t later = field( 256.0f, 0.0f, 700 );
			game_t             lift;
			lift.m_solids = { floor_part( door, -40.0f, -2.0f ), floor_part( 0, -2.0f, 400.0f ) };

			return expect( look( later, { }, { 200.0f, 0.0f, 0.0f }, 699 ).m_found == search_t::none,
			               "over ground the runner used later" ) &&
			       expect( look( later, { }, { 200.0f, 0.0f, 0.0f }, 700 ).m_found == search_t::found,
			               "not over ground they had used" ) &&
			       expect( look( field( 256.0f, 0.0f ), lift, { 200.0f, 0.0f, 0.0f } ).m_found == search_t::none,
			               "from a floor that isn't the world's" );
		}

		// a robot's ground by the run: the runner's is known by its first tick there.
		bool test_runner_ground( ) {
			const demos::robot_track_t theirs = runner_track( 300, 400 );
			const way_ground_t         ground = ground_of( hopping_run( 20, 0.0f ), &theirs );
			const auto                 last   = ground.m_places.back( );

			return expect( trodden( ground, { 1400.0f, 0.0f, 0.0f } ), "no ground of the runner's" ) &&
			       expect( ground.m_places.front( ).m_tick == -1, "the partner's isn't its own" ) &&
			       expect( last.m_tick >= 390, "the runner's has no tick" );
		}

		constexpr test_t tests[]{
		    { "partner way under hops", test_under_hops },
		    { "partner way left out", test_left_out },
		    { "partner way boxes", test_boxes },
		    { "partner way runner ground", test_runner_ground },
		    { "partner way piece free", test_piece_free },
		    { "partner way piece solid", test_piece_solid },
		    { "partner way piece behind", test_piece_behind },
		    { "partner way piece several", test_piece_several },
		    { "partner way piece uneven", test_piece_uneven },
		    { "partner way piece floor", test_piece_floor },
		    { "partner way piece portal", test_piece_portal },
		    { "partner way piece box", test_piece_box },
		    { "partner way round", test_round },
		    { "partner way puts down", test_puts_down },
		    { "partner way limits", test_limits },
		    { "partner way grounds", test_grounds },
		};
	}

	// partner way tests go here, in this file only.
	test_table_t partner_way_tests( ) noexcept {
		return make_table( tests );
	}
}
