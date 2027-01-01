#include "run_timeline.h"

#include "elements/graph_element.h"
#include "recorded_partner/run_path.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <utility>

namespace p2sr::takeover {
	namespace {
		// the least speed a curve's top stands for, so that walking doesn't look like flying.
		constexpr float lowest_top{ 300.0f };

		float speed_at( const recorded_partner::replay_demo_t& demo, std::int32_t tick ) {
			recorded_partner::path_t place{ };
			recorded_partner::path_at( demo.m_moments, tick, place );

			return std::hypot( place.m_velocity.m_x, place.m_velocity.m_y, place.m_velocity.m_z );
		}

		std::string speed_curve( const std::vector< float >& speeds ) {
			const std::size_t count = std::min( speeds.size( ), max_curve );
			std::string       curve;

			if( count < 2 )
				return curve;

			const float top = std::max( *std::max_element( speeds.begin( ), speeds.end( ) ), lowest_top );

			// each point is the mean of the ticks it stands for.
			for( std::size_t index = 0; index < count; ++index ) {
				const auto  first = speeds.begin( ) + static_cast< std::ptrdiff_t >( index * speeds.size( ) / count );
				const auto  last  = speeds.begin( ) + static_cast< std::ptrdiff_t >( ( index + 1 ) * speeds.size( ) / count );
				const float mean  = std::accumulate( first, last, 0.0f ) / static_cast< float >( last - first );

				curve += graph_point( mean / top );
			}

			return curve;
		}

		bool happens_later( std::int32_t ticks, const run_point_t& point ) noexcept {
			return ticks < point.m_ticks;
		}
	}

	run_timeline_t read_timeline( const recorded_partner::replay_demo_t& demo, std::int32_t final_ticks,
	                              std::vector< run_point_t > points ) {
		run_timeline_t timeline{ };
		timeline.m_ticks  = std::max( final_ticks, 0 );
		timeline.m_points = std::move( points );

		// a demo cut short: the run can't be played further than that.
		const std::int32_t last_input = demo.m_commands.empty( ) ? 0 : demo.m_commands.back( ).m_tick - demo.m_run_start;
		timeline.m_latest             = std::max( std::min( timeline.m_ticks, last_input ) - end_ticks, 0 );

		timeline.m_speeds.reserve( static_cast< std::size_t >( timeline.m_ticks ) + 1 );

		for( std::int32_t ticks = 0; ticks <= timeline.m_ticks; ++ticks )
			timeline.m_speeds.push_back( speed_at( demo, demo.m_run_start + ticks ) );

		timeline.m_curve = speed_curve( timeline.m_speeds );
		return timeline;
	}

	const run_point_t* point_by( const run_timeline_t& timeline, std::int32_t ticks ) noexcept {
		const std::vector< run_point_t >& points = timeline.m_points;
		const auto                        later  = std::upper_bound( points.begin( ), points.end( ), ticks, happens_later );

		return later == points.begin( ) ? nullptr : &*( later - 1 );
	}

	const run_point_t* point_after( const run_timeline_t& timeline, std::int32_t ticks ) noexcept {
		const std::vector< run_point_t >& points = timeline.m_points;
		const auto                        later  = std::upper_bound( points.begin( ), points.end( ), ticks, happens_later );

		return later == points.end( ) ? nullptr : &*later;
	}
}
