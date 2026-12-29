#include "run/route.h"

#include "vector_maths.h"
#include "run/ghost.h"

#include <algorithm>
#include <cmath>

// a run's way: its samples as a path, its bends rounded, and the path thinned to corners.
namespace p2sr::route_line {
	namespace {
		// slower than this, in units a second, the run stands still: its line doesn't get shorter while it waits.
		constexpr float standing_speed{ 15.0f };

		// how far apart the path's points are at least, in units: about two ticks of walking.
		constexpr float path_spacing{ 4.0f };

		// how often the path's bends are rounded: a step up or a landing becomes a curve about 60 units long.
		constexpr int smooth_rounds{ 25 };

		// how far, in units, a point may lie off the line that leaves it out.
		constexpr float finest_line{ 0.5f };
		constexpr float coarsest_line{ 24.0f };

		// the most of the path's points one piece spans, about 64 units of walking: a ribbon's fade is even on the
		// screen, so on a long one it would look too short.
		constexpr std::size_t longest_piece{ 16 };

		// the most corners within the line: it has one piece more than corners, and each of its two fades cuts one.
		constexpr std::size_t max_corners{ max_shapes - 3 };

		// a step far longer than the run's way so far makes it: a portal trip.
		bool portal_trip( const ghost::sample_t& before, const ghost::sample_t& from,
		                  const ghost::sample_t& to ) noexcept {
			const auto  ticks    = static_cast< float >( to.m_tick - from.m_tick );
			const float too_long = 40.0f + 24.0f * ticks;
			if( apart( from.m_position, to.m_position ) < too_long )
				return false;

			// where it would be had it gone on as before.
			const auto     ticks_before = static_cast< float >( std::max( from.m_tick - before.m_tick, 1 ) );
			const vector_t expected     = between( before.m_position, from.m_position, 1.0f + ticks / ticks_before );

			return apart( expected, to.m_position ) >= too_long;
		}

		// the path with its points spacing units apart. false when the run is too long for that.
		bool fill_path( const ghost::sample_t* samples, std::size_t count, float spacing, route_t& route ) {
			route.m_path.clear( );
			route.m_line_ticks.clear( );
			route.m_portal_exits.clear( );

			std::int32_t ticks{ };
			bool         came_out{ };

			for( std::size_t index = 0; index < count; ++index ) {
				const ghost::sample_t& sample = samples[ index ];

				// what the run did since the sample before.
				if( index > 0 ) {
					const ghost::sample_t& last    = samples[ index - 1 ];
					const std::int32_t     elapsed = sample.m_tick - last.m_tick;
					const float            slow    = standing_speed / ticks_per_second * static_cast< float >( elapsed );

					if( apart( last.m_position, sample.m_position ) > slow )
						ticks += elapsed;

					came_out = came_out || portal_trip( samples[ index > 1 ? index - 2 : 0 ], last, sample );
				}

				// far enough from the last point?
				if( !route.m_path.empty( ) ) {
					const timer::path_point_t& last = route.m_path.back( );
					if( !( apart( last.m_position, sample.m_position ) >= spacing ) )
						continue;

					// a slow drift is a way too.
					ticks = std::max( ticks, route.m_line_ticks.back( ) + 1 );
				}

				if( route.m_path.size( ) == timer::max_path_points )
					return false;

				if( came_out )
					route.m_portal_exits.push_back( route.m_path.size( ) );

				route.m_path.push_back( { sample.m_tick, sample.m_position } );
				route.m_line_ticks.push_back( ticks );
				came_out = false;
			}

			return true;
		}

		// moves a point halfway to the middle of its two neighbours.
		void ease_point( route_t& route, std::size_t index ) noexcept {
			const vector_t middle = between( route.m_path[ index - 1 ].m_position, route.m_path[ index + 1 ].m_position,
			                                 0.5f );
			vector_t&      place  = route.m_path[ index ].m_position;

			place = between( place, middle, 0.5f );
		}

		// rounds the bends of the path from first up to end; its two ends stay.
		void round_bends( route_t& route, std::size_t first, std::size_t end ) noexcept {
			for( int round = 0; round < smooth_rounds; ++round ) {
				// there and back, so that no bend is drawn one way.
				for( std::size_t index = first + 1; index + 1 < end; ++index )
					ease_point( route, index );

				for( std::size_t index = end - 1; index > first + 1; --index )
					ease_point( route, index - 1 );
			}
		}

		// how far a place is from the line between two others.
		float off_line( const vector_t& at, const vector_t& from, const vector_t& to ) noexcept {
			const vector_t way{ to.m_x - from.m_x, to.m_y - from.m_y, to.m_z - from.m_z };
			const float    length = way.m_x * way.m_x + way.m_y * way.m_y + way.m_z * way.m_z;
			if( length <= 0.0f )
				return apart( at, from );

			// the nearest place on the line.
			const float along = ( at.m_x - from.m_x ) * way.m_x + ( at.m_y - from.m_y ) * way.m_y +
			                    ( at.m_z - from.m_z ) * way.m_z;
			const float share = std::clamp( along / length, 0.0f, 1.0f );

			return apart( at, between( from, to, share ) );
		}

		// whether the points between two of the path lie on the line from one to the other.
		bool straight( const route_t& route, std::size_t from, std::size_t to, float tolerance ) noexcept {
			for( std::size_t index = from + 1; index < to; ++index ) {
				const float off = off_line( route.m_path[ index ].m_position, route.m_path[ from ].m_position,
				                            route.m_path[ to ].m_position );
				if( off > tolerance )
					return false;
			}

			return true;
		}

		void add_corner( route_t& route, std::size_t index, bool after_portal ) {
			corner_t corner{ };
			corner.m_tick         = static_cast< float >( route.m_line_ticks[ index ] );
			corner.m_position     = route.m_path[ index ].m_position;
			corner.m_after_portal = after_portal;

			route.m_corners.push_back( corner );
		}

		// the corners of the path from first up to end, which no portal trip breaks.
		void add_stretch( route_t& route, std::size_t first, std::size_t end, float tolerance ) {
			add_corner( route, first, first > 0 );

			while( first + 1 < end ) {
				// as far as it goes straight on.
				std::size_t last = first + 1;

				while( last + 1 < end && last - first < longest_piece && straight( route, first, last + 1, tolerance ) )
					++last;

				add_corner( route, last, false );
				first = last;
			}
		}

		// where the stretch after a number of portal trips ends: at the next trip, or with the path.
		std::size_t stretch_end( const route_t& route, std::size_t trips ) noexcept {
			return trips < route.m_portal_exits.size( ) ? route.m_portal_exits[ trips ] : route.m_path.size( );
		}

		void smooth_path( route_t& route ) noexcept {
			std::size_t first = 0;

			for( std::size_t trips = 0; trips <= route.m_portal_exits.size( ); ++trips ) {
				const std::size_t end = stretch_end( route, trips );
				round_bends( route, first, end );
				first = end;
			}
		}

		void find_corners( route_t& route, float tolerance ) {
			route.m_corners.clear( );
			std::size_t first = 0;

			for( std::size_t trips = 0; trips <= route.m_portal_exits.size( ); ++trips ) {
				const std::size_t end = stretch_end( route, trips );
				add_stretch( route, first, end, tolerance );
				first = end;
			}
		}

		// whether any part of the way, as long as the line is, has more corners than there are shapes for.
		bool too_many_corners( const route_t& route ) noexcept {
			for( std::size_t index = max_corners; index < route.m_corners.size( ); ++index ) {
				const float length = route.m_corners[ index ].m_tick - route.m_corners[ index - max_corners ].m_tick;
				if( length < ticks_behind + ticks_ahead )
					return true;
			}

			return false;
		}
	}

	void build_route( const ghost::sample_t* samples, std::size_t count, route_t& route ) {
		// a long run's points lie further apart.
		float spacing = path_spacing;

		while( !fill_path( samples, count, spacing, route ) )
			spacing *= 2.0f;

		if( route.m_path.empty( ) ) {
			route.m_corners.clear( );
			return;
		}

		smooth_path( route );

		// as fine as the shapes allow.
		float tolerance = finest_line;
		find_corners( route, tolerance );

		while( too_many_corners( route ) && tolerance < coarsest_line ) {
			tolerance *= 1.5f;
			find_corners( route, tolerance );
		}
	}

	std::size_t point_at( const route_t& route, std::int32_t tick ) noexcept {
		std::size_t point = 0;

		while( point + 1 < route.m_path.size( ) && route.m_path[ point + 1 ].m_ticks <= tick )
			++point;

		return point;
	}
}
