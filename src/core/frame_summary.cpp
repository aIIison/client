#include "frame_summary.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace p2sr {

	double slowest_frames_fps( const std::vector< double >& sorted_frame_ms, double share ) noexcept {
		if( sorted_frame_ms.empty( ) )
			return 0.0;

		const std::size_t count = std::max< std::size_t >(
		    1, static_cast< std::size_t >( static_cast< double >( sorted_frame_ms.size( ) ) * share ) );
		const double total = std::accumulate( sorted_frame_ms.end( ) - static_cast< std::ptrdiff_t >( count ),
		                                      sorted_frame_ms.end( ), 0.0 );

		return total > 0.0 ? 1000.0 * static_cast< double >( count ) / total : 0.0;
	}

	double percentile( const std::vector< double >& sorted, double fraction ) noexcept {
		if( sorted.empty( ) )
			return 0.0;

		const double      rank = std::ceil( fraction * static_cast< double >( sorted.size( ) ) );
		const std::size_t index =
		    rank < 1.0 ? 0 : std::min< std::size_t >( sorted.size( ) - 1, static_cast< std::size_t >( rank ) - 1 );

		return sorted[ index ];
	}

	namespace {
		// p50, p90, p99 and max of times in ms, sorted here; zeros for none.
		void spread( std::vector< double >& times, double& p50, double& p90, double& p99, double& max ) {
			if( times.empty( ) )
				return;

			std::sort( times.begin( ), times.end( ) );
			p50 = percentile( times, 0.5 );
			p90 = percentile( times, 0.9 );
			p99 = percentile( times, 0.99 );
			max = times.back( );
		}
	}

	frame_summary_t summarize_frames( std::vector< double > frame_ms, std::vector< double > latency_ms,
	                                  std::vector< double >          display_ms,
	                                  const std::vector< unsigned >& mouse_messages ) {
		frame_summary_t summary;
		summary.m_frames = frame_ms.size( );

		if( !frame_ms.empty( ) ) {
			std::sort( frame_ms.begin( ), frame_ms.end( ) );
			const double count = static_cast< double >( frame_ms.size( ) );
			const double total = std::accumulate( frame_ms.begin( ), frame_ms.end( ), 0.0 );
			const double mean  = total / count;
			double       sum_of_squares{ };

			for( const double frame : frame_ms )
				sum_of_squares += ( frame - mean ) * ( frame - mean );

			summary.m_average_fps = total > 0.0 ? 1000.0 * count / total : 0.0;
			summary.m_low_1_fps   = slowest_frames_fps( frame_ms, 0.01 );
			summary.m_low_01_fps  = slowest_frames_fps( frame_ms, 0.001 );
			summary.m_frame_sd_ms = std::sqrt( sum_of_squares / count );
		}

		summary.m_latency_frames = latency_ms.size( );
		spread( latency_ms, summary.m_latency_p50_ms, summary.m_latency_p90_ms, summary.m_latency_p99_ms,
		        summary.m_latency_max_ms );
		summary.m_display_frames = display_ms.size( );
		spread( display_ms, summary.m_display_p50_ms, summary.m_display_p90_ms, summary.m_display_p99_ms,
		        summary.m_display_max_ms );

		summary.m_mouse_frames = mouse_messages.size( );

		if( !mouse_messages.empty( ) ) {
			const double total      = std::accumulate( mouse_messages.begin( ), mouse_messages.end( ), 0.0 );
			summary.m_mouse_average = total / static_cast< double >( mouse_messages.size( ) );
			summary.m_mouse_max     = *std::max_element( mouse_messages.begin( ), mouse_messages.end( ) );
		}

		return summary;
	}

}
