#include "recorded_partner/partner_aside.h"
#include "recorded_partner/partner_body.h"
#include "recorded_partner/replay.h"
#include "tests.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

// the partner beside its path (docs/recorded_partner.md, "Beside its
// path"). the places, ticks and shifts are the board demos'; the tracks between
// them and the worlds are made here.
namespace p2sr::tests {
	namespace {
		using recorded_partner::apart;
		using recorded_partner::aside_state_t;
		using recorded_partner::aside_step;
		using recorded_partner::aside_step_t;
		using recorded_partner::ask_again;
		using recorded_partner::body_choice_t;
		using recorded_partner::body_item_kind_t;
		using recorded_partner::body_item_t;
		using recorded_partner::body_reason_t;
		using recorded_partner::body_step_t;
		using recorded_partner::body_world_t;
		using recorded_partner::build_body;
		using recorded_partner::go_aside;
		using recorded_partner::portal_shift;
		using recorded_partner::replay_demo_t;
		using recorded_partner::trip_t;
		using recorded_partner::walk_step;
		using recorded_partner::way_free;

		constexpr std::int32_t runner_entity{ 2 };

		bool near_to( const vector_t& one, const vector_t& other, float most = 0.06f ) {
			return apart( one, other ) <= most;
		}

		demos::gate_t portal( const vector_t& at, const vector_t& angles, std::int32_t open = 0 ) {
			demos::gate_t gate{ };
			gate.m_kind     = demos::gate_kind_t::portal;
			gate.m_owner    = 1;
			gate.m_open     = open;
			gate.m_close    = -1;
			gate.m_position = at;
			gate.m_angles   = angles;

			return gate;
		}

		bool test_portal_shift( ) {
			// where the run's portal was, how it faced, where ours is, and the shift that makes.
			struct case_t {
				vector_t m_recorded;
				vector_t m_angles;
				vector_t m_live;
				bool     m_there;
				vector_t m_shift;
			};

			const case_t cases[]{
			    { { 1868.3f, 256.0f, 163.0f },
			      { 0.0f, -90.0f, 0.0f },
			      { 1683.7f, 256.0f, 166.1f },
			      true,
			      { -184.6f, 0.0f, 0.0f } },  // Turret Warehouse
			    { { 896.0f, 419.2f, -264.0f },
			      { 0.0f, 180.0f, 0.0f },
			      { 896.0f, 494.7f, -232.3f },
			      true,
			      { 0.0f, 75.5f, 0.0f } },  // Team Retrieval
			    { { 512.0f, 1058.0f, -375.1f },
			      { 0.0f, 0.0f, 0.0f },
			      { 512.0f, 963.4f, -377.5f },
			      true,
			      { 0.0f, -94.6f, 0.0f } },  // Team Retrieval
			    { { 3040.0f, -1262.4f, -72.0f },
			      { 0.0f, 180.0f, 0.0f },
			      { 3040.0f, -1193.1f, -56.0f },
			      true,
			      { 0.0f, 69.3f, 0.0f } },  // Laser Crusher
			    { { 1920.0f, -1376.0f, 56.0f },
			      { 0.0f, 90.0f, 0.0f },
			      { 1947.0f, -1376.0f, 56.0f },
			      true,
			      {} },  // within reach
			    { { -478.0f, -1792.0f, -182.2f },
			      { 0.0f, 0.0f, 0.0f },
			      { -478.0f, -1728.0f, -184.0f },
			      true,
			      { 0.0f, 64.0f, 0.0f } },  // Funnel Catch
			    { { 0.0f, 0.0f, 0.0f },
			      { -90.0f, 0.0f, 0.0f },
			      { 200.0f, -50.0f, 1.0f },
			      true,
			      { 200.0f, -50.0f, 0.0f } },                                                         // a floor
			    { { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, { 9.0f, 100.0f, 0.0f }, false, {} },    // off the plane
			    { { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, { 0.0f, 100.0f, 112.0f }, false, {} },  // too high
			    { { 0.0f, 0.0f, 0.0f }, { -45.0f, 0.0f, 0.0f }, { 0.0f, 100.0f, 0.0f }, false, {} },  // slanted
			};

			// every case gives its answer and its shift.
			bool passed = true;

			for( const case_t& one : cases ) {
				vector_t   shift{ };
				const bool there = portal_shift( portal( one.m_recorded, one.m_angles ), one.m_live, shift );
				if( there == one.m_there && near_to( shift, one.m_shift ) )
					continue;

				std::printf( "    portal shift: %d by %.2f %.2f %.2f for %.1f %.1f %.1f\n", there, shift.m_x, shift.m_y,
				             shift.m_z, one.m_live.m_x, one.m_live.m_y, one.m_live.m_z );
				passed = false;
			}

			return passed;
		}

		// ---- trips ---------------------------------------------------------------------------

		// the partner's path: straight at an even pace from one point to the next, a
		// tick after the other; from one that trips it is through the portals.
		struct point_t {
			std::int32_t m_tick;
			vector_t     m_at;
		};

		replay_demo_t track( const std::vector< point_t >& points, const demos::gate_t& entry,
		                     const demos::gate_t& exit, std::int32_t air_from = -1, std::int32_t air_to = -1 ) {
			// the run's gates, and a place for each tick between the points.
			replay_demo_t demo;
			demo.m_robot     = robot_t::orange;
			demo.m_run_start = 0;
			demo.m_gates     = { entry, exit };

			for( std::size_t index = 0; index + 1 < points.size( ); ++index ) {
				const point_t &from = points[ index ], &to = points[ index + 1 ];
				for( std::int32_t tick = from.m_tick; tick < to.m_tick; ++tick ) {
					const float part = static_cast< float >( tick - from.m_tick ) /
					                   static_cast< float >( to.m_tick - from.m_tick );
					demo.m_moments.push_back( { tick,
					                            { from.m_at.m_x + ( to.m_at.m_x - from.m_at.m_x ) * part,
					                              from.m_at.m_y + ( to.m_at.m_y - from.m_at.m_y ) * part,
					                              from.m_at.m_z + ( to.m_at.m_z - from.m_at.m_z ) * part },
					                            { },
					                            { },
					                            0u,
					                            0u,
					                            tick } );
				}
			}

			// on the ground, but for the ticks it is in the air.
			demos::robot_track_t partner;
			partner.m_robot = robot_t::orange;
			partner.m_grounds.push_back( { 0, 0 } );

			if( air_from >= 0 ) {
				partner.m_grounds.push_back( { air_from + 2, -1 } );
				partner.m_grounds.push_back( { air_to + 1, 0 } );
			}

			build_body( demo, partner, nullptr );
			return demo;
		}

		const body_item_t* only_trip( const replay_demo_t& demo ) {
			const auto is_trip = []( const body_item_t& item ) { return item.m_kind == body_item_kind_t::trip; };
			const auto found   = std::find_if( demo.m_items.begin( ), demo.m_items.end( ), is_trip );

			return found == demo.m_items.end( ) ? nullptr : &*found;
		}

		// Team Retrieval, on foot through at 758.
		replay_demo_t team_retrieval( std::int32_t open = 0 ) {
			return track( { { 600, { 454.3f, 419.2f, -320.0f } },
			                { 752, { 879.9f, 419.2f, -320.0f } },
			                { 753, { 882.7f, 419.2f, -320.0f } },
			                { 758, { 896.0f, 419.2f, -320.0f } },
			                { 758, { 514.0f, 1058.0f, -431.0f } },
			                { 763, { 527.6f, 1058.0f, -431.0f } },
			                { 764, { 530.2f, 1058.0f, -431.0f } },
			                { 1000, { 1166.0f, 1058.0f, -431.0f } } },
			              portal( { 896.0f, 419.2f, -264.0f }, { 0.0f, 180.0f, 0.0f }, open ),
			              portal( { 512.0f, 1058.0f, -375.1f }, { }, open ) );
		}

		// Turret Warehouse, on foot through at 1266.
		replay_demo_t turret_warehouse( std::int32_t air_from = -1, std::int32_t air_to = -1 ) {
			return track( { { 1000, { 1868.3f, -2082.6f, 107.0f } },
			                { 1261, { 1868.3f, -1169.1f, 107.0f } },
			                { 1262, { 1868.3f, -1165.6f, 107.0f } },
			                { 1266, { 1868.3f, -1152.0f, 107.0f } },
			                { 1266, { 1868.3f, 254.8f, 107.0f } },
			                { 1268, { 1868.3f, 245.0f, 107.0f } },
			                { 1269, { 1868.3f, 235.1f, 107.0f } },
			                { 1500, { 1868.3f, -600.0f, 107.0f } } },
			              portal( { 1868.3f, -1152.0f, 163.0f }, { 0.0f, -90.0f, 0.0f } ),
			              portal( { 1868.3f, 256.0f, 163.0f }, { 0.0f, -90.0f, 0.0f } ), air_from, air_to );
		}

		// Laser Crusher, jumping at 852 through at 884 to a landing at 940.
		replay_demo_t laser_crusher( ) {
			return track( { { 700, { 2243.0f, -1262.4f, -128.0f } },
			                { 852, { 2851.0f, -1262.4f, -128.0f } },
			                { 880, { 3021.0f, -1262.4f, -110.0f } },
			                { 884, { 3040.0f, -1262.4f, -110.0f } },
			                { 884, { 2.0f, 0.0f, -36.0f } },
			                { 887, { 17.0f, 0.0f, -36.0f } },
			                { 940, { 282.0f, 0.0f, -56.0f } },
			                { 1100, { 922.0f, 0.0f, -56.0f } } },
			              portal( { 3040.0f, -1262.4f, -72.0f }, { 0.0f, 180.0f, 0.0f } ),
			              portal( { 0.0f, 0.0f, 0.0f }, { } ), 852, 940 );
		}

		bool test_clear_ticks( ) {
			// each run's trip: its tick, and the clear and standing ticks around it.
			const struct {
				replay_demo_t m_demo;
				std::int32_t  m_tick, m_clear, m_stand, m_clear_after;
			} cases[]{
			    { team_retrieval( ), 758, 752, 752, 764 },
			    { turret_warehouse( ), 1266, 1261, 1261, 1269 },
			    { laser_crusher( ), 884, 880, 852, 887 },
			};

			// every run has its one trip with those ticks.
			bool passed = true;

			for( const auto& one : cases ) {
				const body_item_t* trip = only_trip( one.m_demo );
				if( trip && trip->m_tick == one.m_tick && trip->m_clear == one.m_clear &&
				    trip->m_stand == one.m_stand && trip->m_clear_after == one.m_clear_after )
					continue;

				std::printf( "    clear ticks: trip %d clear %d stand %d after %d\n", trip ? trip->m_tick : -1,
				             trip ? trip->m_clear : -1, trip ? trip->m_stand : -1, trip ? trip->m_clear_after : -1 );
				passed = false;
			}

			return passed;
		}

		void press( replay_demo_t& demo, std::int32_t tick, std::uint32_t button ) {
			for( std::int32_t at = 0; at <= demo.m_moments.back( ).m_tick; ++at ) {
				demos::demo_usercmd_t command{ };
				command.m_tick              = at;
				command.m_command.m_buttons = at == tick ? button : 0u;
				demo.m_commands.push_back( command );
			}

			demo.m_acts = { tick - 1 };
		}

		// ---- steps -----------------------------------------------------------------------

		// the offset on each tick from first to last, and how many ticks it walked at each.
		struct played_t {
			std::vector< vector_t >     m_off;
			std::vector< std::int32_t > m_walked;
			bool                        m_even{ true };  // no step longer than walk_step but the trip's
		};

		played_t play( const replay_demo_t& demo, std::int32_t first, std::int32_t last, const vector_t& in,
		               const vector_t& out, vector_t off = { } ) {
			// play the ticks one server tick at a time, around the run's one trip.
			played_t played;
			played.m_off.resize( static_cast< std::size_t >( last ) + 1 );
			played.m_walked.resize( static_cast< std::size_t >( last ) + 1 );
			const body_item_t* item = only_trip( demo );

			std::int32_t spent = 0;
			for( std::int32_t tick = first; tick < last && spent < 5000; ++spent ) {
				trip_t trip{ };

				if( tick < item->m_tick )
					trip = { item, -1, in, out, true };
				else
					trip.m_until = item->m_clear_after;

				const aside_step_t step = aside_step( demo, tick, off, trip );
				played.m_even           = played.m_even &&
				                ( apart( step.m_off, off ) <= walk_step + 0.011f || tick + 1 == item->m_tick );
				off = step.m_off;

				// a walking step stays on its tick.
				if( step.m_walks ) {
					++played.m_walked[ static_cast< std::size_t >( tick ) ];
					continue;
				}

				played.m_off[ static_cast< std::size_t >( ++tick ) ] = off;
			}

			return played;
		}

		// the ticks a played run walked in all.
		std::int32_t walks( const played_t& played ) {
			std::int32_t all{ };

			for( const std::int32_t ticks : played.m_walked )
				all += ticks;

			return all;
		}

		bool test_aside_steps( ) {
			// what a played run is asked: is it off its path, and how long did it walk?
			const auto displaced = []( const vector_t& off ) { return apart( off, { } ) > 0.0f; };

			// from far before: as late as it can.
			const replay_demo_t team = team_retrieval( );
			const played_t      far  = play( team, 600, 760, { 0.0f, 75.5f, 0.0f }, { } );
			const bool          late = !displaced( far.m_off[ 726 ] ) && displaced( far.m_off[ 727 ] ) &&
			                  far.m_off[ 752 ].m_y == 75.5f && far.m_even && walks( far ) == 0 &&
			                  !displaced( far.m_off[ 758 ] );

			// from its place before the wall: it walks first.
			const played_t at    = play( team, 752, 760, { 0.0f, 75.5f, 0.0f }, { } );
			const bool     stood = at.m_walked[ 752 ] == 25 && walks( at ) == 25 && at.m_off[ 753 ].m_y == 75.5f &&
			                   at.m_even;

			// a use on the way is done on the path.
			replay_demo_t used = turret_warehouse( );

			// the trip and the use are later here, so the use is on the way.
			body_item_t* trip = used.m_items.data( ) + ( only_trip( used ) - used.m_items.data( ) );
			trip->m_clear = trip->m_stand = 975 + 261;
			used.m_acts                   = { 963 + 261 };
			const played_t use            = play( used, 1100, 1240, { 0.0f, -94.6f, 0.0f }, { } );
			const bool     acts           = !displaced( use.m_off[ 963 + 261 ] ) && use.m_walked[ 963 + 261 ] == 21 &&
			                  walks( use ) == 21 && near_to( use.m_off[ 975 + 261 ], { 0.0f, -94.6f, 0.0f }, 0.001f );

			// a jump drifts over while in the air.
			const played_t jump   = play( laser_crusher( ), 800, 890, { 0.0f, 69.3f, 0.0f }, { } );
			const bool     drifts = !displaced( jump.m_off[ 856 ] ) && displaced( jump.m_off[ 857 ] ) &&
			                    jump.m_off[ 880 ].m_y == 69.3f && walks( jump ) == 0 && jump.m_even;

			// a shift on the far side is there at once, and walked off after.
			const played_t out  = play( turret_warehouse( ), 1100, 1400, { }, { -184.6f, 0.0f, 0.0f } );
			const bool     back = !displaced( out.m_off[ 1265 ] ) && out.m_off[ 1266 ].m_x == -184.6f &&
			                  out.m_off[ 1269 ].m_x == -184.6f && displaced( out.m_off[ 1332 ] ) &&
			                  !displaced( out.m_off[ 1333 ] ) && walks( out ) == 0 && out.m_even;

			// no shift at all never leaves the path.
			const played_t none = play( turret_warehouse( ), 1100, 1400, { }, { } );

			const bool never = std::none_of( none.m_off.begin( ), none.m_off.end( ), displaced ) && walks( none ) == 0;
			if( !( late && stood && acts && drifts && back && never ) )
				std::printf( "    aside steps: late %d stood %d (%d) acts %d (%d) drifts %d back %d never %d\n", late,
				             stood, at.m_walked[ 752 ], acts, use.m_walked[ 1224 ], drifts, back, never );

			return late && stood && acts && drifts && back && never;
		}

		// ---- the way ---------------------------------------------------------------------

		// a game with a pair somewhere, a wall across y and floors.
		struct game_t {
			bool     m_there{ true };
			vector_t m_in{ }, m_out{ };
			float    m_wall_x{ 1e6f };                           // a wall across x, from there on
			float    m_wall_y{ 1e6f };                           // the body stops there
			float    m_floor_from{ -1e6f }, m_floor_to{ 1e6f };  // a floor from one x to another
			int      m_asked{ };                                 // the sweeps

			static bool sweep( void* context, const vector_t&, const vector_t& to, const vector_t&,
			                   const vector_t& maxs, const std::int32_t* only, std::size_t count, std::int32_t skip,
			                   sweep_t& out ) {
				game_t& game = *static_cast< game_t* >( context );
				++game.m_asked;
				out          = { };
				out.m_entity = 0;

				// a sweep for given entities hits nothing.
				if( only )
					return true;

				// a floor's slab is a unit high.
				if( maxs.m_z == 1.0f )
					out.m_hit = count == 1 || ( to.m_x > game.m_floor_from && to.m_x < game.m_floor_to );

				// else the body, against the walls.
				else
					out.m_hit = skip == 2 && ( to.m_y >= game.m_wall_y || to.m_x >= game.m_wall_x );

				return true;
			}

			static bool pair_serves( void* context, const demos::gate_t&, const demos::gate_t& ) {
				const game_t& game = *static_cast< game_t* >( context );
				return game.m_there && apart( game.m_in, { } ) == 0.0f && apart( game.m_out, { } ) == 0.0f;
			}

			static bool pair_shift( void* context, const demos::gate_t&, const demos::gate_t&, vector_t& in,
			                        vector_t& out ) {
				const game_t& game = *static_cast< game_t* >( context );
				in                 = game.m_in;
				out                = game.m_out;

				return game.m_there;
			}

			body_world_t world( ) {
				body_world_t world{ };
				world.m_context        = this;
				world.m_sweep          = sweep;
				world.m_pair_serves    = pair_serves;
				world.m_carrier_serves = []( void*, const demos::carrier_use_t&, std::int32_t ) { return true; };
				world.m_gate_open      = []( void*, const demos::gate_change_t&, std::int32_t ) { return true; };
				world.m_portal_near    = []( void*, const vector_t&, float ) { return false; };
				world.m_pair_shift     = pair_shift;
				world.m_runner_entity  = runner_entity;

				return world;
			}
		};

		bool free_at( const replay_demo_t& demo, game_t& game, std::int32_t tick ) {
			return way_free( demo, tick, { }, game.world( ) );
		}

		bool test_way_free( ) {
			// a pair a little beside the run's, and the question asked at a tick.
			const replay_demo_t team = team_retrieval( );
			game_t              game;
			game.m_in       = { 0.0f, 75.5f, 0.0f };
			const auto free = [ & ]( const replay_demo_t& demo, std::int32_t tick ) {
				return free_at( demo, game, tick );
			};

			// open, then with a wall across the way.
			const bool open = free( team, 700 ) && free( team, 752 );
			game.m_wall_y   = 470.0f;
			const bool wall = !free( team, 700 );

			// the wall the portal is on, met from where the body is in it.
			game.m_wall_y      = 1e6f;
			game.m_wall_x      = 881.0f;
			const bool hole_in = free( team, 700 );
			game               = { };

			// a landing beside the run's: at x 1868 less what is left of the shift.
			// the floor there, a hole in it, and a moving floor over the hole.
			replay_demo_t lands = turret_warehouse( 1200, 1300 );
			game.m_out          = { -184.6f, 0.0f, 0.0f };
			const bool ground   = free( lands, 1200 );
			game.m_floor_from   = 1800.0f;
			const bool  hole    = !free( lands, 1200 );
			body_item_t part{ };
			part.m_kind  = body_item_kind_t::floor;
			part.m_tick  = 1300;
			part.m_until = 1400;
			lands.m_items.push_back( part );
			const bool moving = free( lands, 1200 );

			// too far to drift in the air: 27 ticks before the wall. from the ground it walks first.
			game           = { };
			game.m_in      = { 0.0f, 624.0f, 0.0f };
			const bool far = !free( laser_crusher( ), 853 ) && free( laser_crusher( ), 852 );

			// a shot beside its path is no shot of the run's; a use may be.
			game               = { };
			game.m_out         = { -184.6f, 0.0f, 0.0f };
			replay_demo_t shot = turret_warehouse( 1200, 1300 );
			press( shot, 1279, sdk::IN_ATTACK );
			replay_demo_t use = turret_warehouse( 1200, 1300 );
			press( use, 1279, sdk::IN_USE );

			const bool shoots = !free( shot, 1200 ), uses = free( use, 1200 );
			if( !( open && wall && hole_in && ground && hole && moving && far && shoots && uses ) )
				std::printf( "    way free: open %d wall %d ground %d hole %d moving %d far %d shoots %d uses %d\n",
				             open, wall, ground, hole, moving, far, shoots, uses );

			return open && wall && hole_in && ground && hole && moving && far && shoots && uses;
		}

		// the partner from a tick on, a server tick at a time, as Replay::advance does it.
		struct partner_t {
			const replay_demo_t& m_demo;
			game_t&              m_game;
			std::int32_t         m_tick;
			std::int32_t         m_server{ };
			aside_state_t        m_state{ };
			body_step_t          m_step{ };
			bool                 m_way_free{ };

			void run( std::int32_t ticks ) {
				for( ; ticks > 0; --ticks, ++m_server ) {
					body_world_t world = m_game.world( );
					m_step             = go_aside( m_demo, m_tick, m_server, m_state, world );
					m_way_free         = world.m_way_free;

					if( m_step.m_reason == body_reason_t::aside || m_step.m_choice == body_choice_t::go )
						m_state.m_off = m_state.m_next;

					if( m_step.m_choice == body_choice_t::go )
						++m_tick;
				}
			}

			bool stands_at( std::int32_t tick ) const {
				return m_tick == tick && m_step.m_choice == body_choice_t::stand &&
				       m_step.m_reason == body_reason_t::portals && apart( m_state.m_off, { } ) == 0.0f;
			}
		};

		// what a run beside the path did.
		struct went_t {
			bool m_stands, m_waits, m_goes;
		};

		// a wall across the way: it stays on its path and stands clear of the portal's,
		// and asks again only after a while.
		went_t stands_at_a_wall( const replay_demo_t& team ) {
			went_t went{ };
			game_t game;
			game.m_in     = { 0.0f, 75.5f, 0.0f };
			game.m_wall_y = 470.0f;
			partner_t blocked{ team, game, 700 };
			blocked.run( 100 );
			went.m_stands = blocked.stands_at( 752 );

			// the wall goes: it asks again within ask_again ticks, no sooner.
			const std::int32_t asked = blocked.m_state.m_asked;
			game.m_wall_y            = 1e6f;
			blocked.run( asked + ask_again - blocked.m_server );
			went.m_waits = blocked.stands_at( 752 );
			blocked.run( 1 );
			went.m_goes = blocked.m_step.m_reason == body_reason_t::aside;

			return went;
		}

		// one that serves is nothing new.
		bool follows_as_ever( const replay_demo_t& team ) {
			game_t    served;
			partner_t on{ team, served, 700 };
			bool      as_ever = true;

			for( std::int32_t tick = 0; tick < 200; ++tick ) {
				on.run( 1 );
				as_ever = as_ever && !on.m_way_free && on.m_step.m_choice == body_choice_t::go &&
				          apart( on.m_state.m_off, { } ) == 0.0f;
			}

			return as_ever;
		}

		// the pair goes while the partner is beside its path: back, then it stands.
		bool comes_back( const replay_demo_t& team, game_t& gone ) {
			gone.m_in = { 0.0f, 75.5f, 0.0f };
			partner_t returns{ team, gone, 700 };

			while( returns.m_state.m_off.m_y < 40.0f )
				returns.run( 1 );

			gone.m_there = false;
			bool even    = true;

			for( std::int32_t tick = 0; tick < 60; ++tick ) {
				const float was = returns.m_state.m_off.m_y;
				returns.run( 1 );
				even = even && was - returns.m_state.m_off.m_y <= walk_step + 0.011f;
			}

			return even && returns.stands_at( 752 );
		}

		bool test_go_aside( ) {
			const replay_demo_t team = team_retrieval( );

			// a wall across the way, then gone.
			const auto [ stands, waits, goes ] = stands_at_a_wall( team );

			// a pair that moves is asked for at once.
			game_t game;
			game.m_in     = { 0.0f, 75.5f, 0.0f };
			game.m_wall_y = 470.0f;
			partner_t moves{ team, game, 752 };
			moves.run( 3 );
			const bool before = moves.stands_at( 752 );
			game.m_in         = { 0.0f, -70.0f, 0.0f };
			moves.run( 1 );
			const bool at_once = before && moves.m_step.m_reason == body_reason_t::aside;

			// through it and out.
			game.m_wall_y = 1e6f;
			moves.run( 40 );
			const bool through = moves.m_tick > 758 && apart( moves.m_state.m_off, { } ) == 0.0f;

			// a pair that serves, and one that goes.
			const bool as_ever = follows_as_ever( team );
			game_t     gone;
			const bool back = comes_back( team, gone );

			// one the run's pair came just in time for keeps going, up to the portal.
			const replay_demo_t late = team_retrieval( 750 );
			partner_t           up{ late, gone, 700 };
			up.run( 53 );

			const bool just = up.m_tick == 753 && up.m_step.m_choice == body_choice_t::go;
			if( !( stands && waits && goes && at_once && through && as_ever && back && just ) )
				std::printf(
				    "    go aside: stands %d waits %d goes %d at once %d through %d (%d) as ever %d back %d just %d\n",
				    stands, waits, goes, at_once, through, moves.m_tick, as_ever, back, just );

			return stands && waits && goes && at_once && through && as_ever && back && just;
		}

		constexpr test_t tests[]{
		    { "partner aside portal shift", test_portal_shift },
		    { "partner aside clear ticks", test_clear_ticks },
		    { "partner aside steps", test_aside_steps },
		    { "partner aside way free", test_way_free },
		    { "partner aside go", test_go_aside },
		};
	}

	// tests of the partner beside its path go here, in this file only.
	test_table_t partner_aside_tests( ) noexcept {
		return make_table( tests );
	}
}
