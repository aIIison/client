#pragma once

#include <cstddef>
#include <vector>

namespace p2sr {

	// what p2sr_trace 0 prints about the trace it ends (#1161): the frame
	// rate, its lows and spread, and how old the input was when its frame
	// was presented.
	struct frame_summary_t {
		std::size_t m_frames{ };
		double      m_average_fps{ };
		double      m_low_1_fps{ };    // the average rate of the slowest 1% of frames
		double      m_low_01_fps{ };   // the same for the slowest 0.1%
		double      m_frame_sd_ms{ };  // the frame times' standard deviation

		// input to present: from the frame's last input read to its present
		// returning. only frames paired with a present count.
		std::size_t m_latency_frames{ };
		double      m_latency_p50_ms{ };
		double      m_latency_p90_ms{ };
		double      m_latency_p99_ms{ };
		double      m_latency_max_ms{ };

		// main thread mouse messages per frame; m_mouse_frames is 0 where
		// they aren't counted (Linux).
		std::size_t m_mouse_frames{ };
		double      m_mouse_average{ };
		unsigned    m_mouse_max{ };
	};

	// the average rate of the slowest share of frames (0.01 for the 1%
	// low): at least one frame. frame_ms sorted from fastest to slowest.
	double slowest_frames_fps( const std::vector< double >& sorted_frame_ms, double share ) noexcept;

	// the nearest-rank percentile (0.99 for p99) of sorted values; 0 for none.
	double percentile( const std::vector< double >& sorted, double fraction ) noexcept;

	// frame times in ms; input to present in ms, one per paired frame; mouse
	// messages, one per counted frame. any may be empty. the vectors are
	// taken by value: they are sorted here.
	frame_summary_t summarize_frames( std::vector< double > frame_ms, std::vector< double > latency_ms, const std::vector< unsigned >& mouse_messages );

}
