#include "way_ground.h"

#include "recovery.h"
#include "run_demo.h"
#include "run_lookup.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <unordered_map>

// the ground both robots of a run used (docs/recorded_partner.md, "On foot"), found as the demo is loaded.
namespace p2sr::recorded_partner {
	namespace {
		// one moment of a robot's way.
		struct trod_t {
			std::int32_t m_tick;
			vector_t     m_at;
			bool         m_cut;       // it didn't walk here from the one before: a portal, a gap or a respawn
			bool         m_grounded;  // it stands on something
			bool         m_left_out;  // dead, or in a funnel
		};

		using trod_list_t = std::vector< trod_t >;

		// the places found so far, by their cells.
		struct cells_t {
			way_ground_t&                                    m_ground;
			std::unordered_map< std::uint64_t, std::size_t > m_known;
		};

		std::uint64_t cell_of( const vector_t& at, float floor ) noexcept {
			constexpr std::int64_t half{ 1 << 20 };

			const auto part = []( float value ) {
				return static_cast< std::uint64_t >( std::llround( std::floor( value / way_cell ) ) + half ) & 0x1fffffu;
			};

			// a floor's height wavers a little: a whole one lies in the middle of its cell.
			return part( at.m_x ) | part( at.m_y ) << 21 | part( floor + 0.5f * way_cell ) << 42;
		}

		// the partner's way.
		trod_list_t trod_by_partner( const replay_demo_t& demo, const demos::robot_track_t& track ) {
			trod_list_t list;
			list.reserve( demo.m_moments.size( ) );

			for( std::size_t index = 0; index < demo.m_moments.size( ); ++index ) {
				const demos::demo_moment_t& moment = demo.m_moments[ index ];
				trod_t                      one{ };
				one.m_tick     = moment.m_tick;
				one.m_at       = moment.m_position;
				one.m_cut      = index > 0 && !drawn_step( demo.m_moments[ index - 1 ], moment );
				one.m_grounded = on_ground_at( demo, moment.m_tick );
				one.m_left_out = rests_at( demo, moment.m_tick ) || dead_at( demo, moment.m_tick ) ||
				                 demos::funnel_at( track, moment.m_tick ) >= 0;
				list.push_back( one );
			}

			return list;
		}

		// a runner who died is dead until the first step after that which nobody walks.
		void leave_out_dead( const std::vector< std::int32_t >& deaths, trod_list_t& list ) noexcept {
			for( const std::int32_t death : deaths ) {
				for( std::size_t index = 0; index < list.size( ); ++index ) {
					trod_t& one = list[ index ];

					if( one.m_tick < death )
						continue;

					if( one.m_cut || one.m_tick > death + respawn_most )
						break;

					one.m_left_out = true;
				}
			}
		}

		// the runner's.
		trod_list_t trod_by_runner( const demos::robot_track_t& track ) {
			trod_list_t list;
			list.reserve( track.m_moments.size( ) );

			for( std::size_t index = 0; index < track.m_moments.size( ); ++index ) {
				const demos::track_moment_t& moment = track.m_moments[ index ];
				const demos::track_moment_t& before = track.m_moments[ index > 0 ? index - 1 : 0 ];
				trod_t                       one{ };
				one.m_tick = moment.m_tick;
				one.m_at   = moment.m_position;
				one.m_cut  = index > 0 &&
				            ( tripped( before, moment ) || moment.m_tick - before.m_tick > max_moment_gap );
				one.m_grounded = demos::ground_at( track, moment.m_tick + 1 ) != none;
				one.m_left_out = demos::funnel_at( track, moment.m_tick ) >= 0;
				list.push_back( one );
			}

			leave_out_dead( track.m_deaths, list );

			return list;
		}

		// the place joins its cell, whose lowest over the floor is kept.
		void add_place( const trod_t& one, float floor, bool by_runner, cells_t& cells ) {
			const std::uint64_t cell = cell_of( one.m_at, floor );
			const auto          kept = cells.m_known.find( cell );
			const way_place_t   made{ one.m_at, floor, by_runner ? one.m_tick : none };

			if( kept == cells.m_known.end( ) ) {
				if( cells.m_ground.m_places.size( ) >= most_places )
					return;

				cells.m_known.emplace( cell, cells.m_ground.m_places.size( ) );
				cells.m_ground.m_places.push_back( made );
				return;
			}

			way_place_t&       place = cells.m_ground.m_places[ kept->second ];
			const std::int32_t first = std::min( place.m_tick, made.m_tick );

			if( made.m_at.m_z - made.m_floor < place.m_at.m_z - place.m_floor )
				place = made;

			place.m_tick = first;
		}

		// the floors a robot left and came to, from one cut of its way to the next: those of a stretch in the air.
		void add_stretch( const trod_list_t& list, std::size_t first, std::size_t last, bool by_runner,
		                  cells_t& cells ) {
			std::size_t left = last;  // the last moment on the ground; last: none yet

			for( std::size_t index = first; index < last; ++index ) {
				const trod_t& one = list[ index ];

				if( one.m_grounded )
					left = index;

				// where does it come down?
				std::size_t came = index;

				while( came < last && !list[ came ].m_grounded )
					++came;

				if( one.m_left_out || ( left == last && came == last ) )
					continue;

				const float before = left < last ? list[ left ].m_at.m_z : list[ came ].m_at.m_z;
				const float after  = came < last ? list[ came ].m_at.m_z : before;
				const float floor  = std::min( before, after );
				const float over   = one.m_at.m_z - floor;

				if( over >= -1.0f && over <= hop_most )
					add_place( one, floor, by_runner, cells );
			}
		}

		void add_robot( const trod_list_t& list, bool by_runner, cells_t& cells ) {
			std::size_t first = 0;

			for( std::size_t index = 1; index <= list.size( ); ++index ) {
				if( index < list.size( ) && !list[ index ].m_cut )
					continue;

				add_stretch( list, first, index, by_runner, cells );
				first = index;
			}
		}

		void add_boxes( const demos::map_io_t& io, way_ground_t& ground ) {
			for( const demos::map_io_entity_t& entity : io.m_entities ) {
				const bool barred = equal_without_case( entity.m_class_name, "trigger_portal_cleanser" ) ||
				                    equal_without_case( entity.m_class_name, "trigger_catapult" );

				if( barred && entity.m_box )
					ground.m_boxes.push_back( { entity.m_mins, entity.m_maxs } );
			}
		}

		std::size_t pairs_in( const std::vector< way_place_t >& places ) noexcept {
			std::size_t pairs = 0;

			for( const way_place_t& from : places ) {
				const vector_t at{ from.m_at.m_x, from.m_at.m_y, from.m_floor };

				for( const way_place_t& to : places )
					pairs += in_reach( at, to ) ? 1u : 0u;
			}

			return pairs;
		}
	}

	bool in_reach( const vector_t& from, const way_place_t& to ) noexcept {
		return std::fabs( from.m_z - to.m_floor ) <= floor_error && across( from, to.m_at ) <= piece_most;
	}

	void build_ways( replay_demo_t& demo, const demos::robot_track_t* partner, const demos::robot_track_t* runner,
	                 const demos::map_io_t* io ) {
		demo.m_ways = { };
		cells_t cells{ demo.m_ways, {} };

		if( partner )
			add_robot( trod_by_partner( demo, *partner ), false, cells );

		if( runner )
			add_robot( trod_by_runner( *runner ), true, cells );

		if( io )
			add_boxes( *io, demo.m_ways );

		demo.m_ways.m_places.shrink_to_fit( );
		demo.m_ways.m_pairs = pairs_in( demo.m_ways.m_places );
	}

	std::size_t bytes_of( const way_ground_t& ground ) noexcept {
		return ground.m_places.capacity( ) * sizeof( way_place_t ) + ground.m_boxes.capacity( ) * sizeof( way_box_t );
	}
}
