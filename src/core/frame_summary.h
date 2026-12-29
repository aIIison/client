#pragma once

#include <cstddef>
#include <vector>

// what a frame trace comes down to: rates, lows and percentiles.
namespace p2sr {

	// what p2sr_trace 0 prints about the trace it ends: the frame rate, its lows and spread, and how old the input was
	// when its frame was presented.
	struct frame_summary_t {
		std::size_t m_frames{ };
		double      m_average_fps{ };
		double      m_low_1_fps{ };    // the average rate of the slowest 1% of frames
		double      m_low_01_fps{ };   // the same for the slowest 0.1%
		double      m_frame_sd_ms{ };  // the frame times' standard deviation

		// input to present: from the frame's last input read to its present returning. only frames paired with a
		// present count.
		std::size_t m_latency_frames{ };
		double      m_latency_p50_ms{ };
		double      m_latency_p90_ms{ };
		double      m_latency_p99_ms{ };
		double      m_latency_max_ms{ };

		// input to display: from the frame's last input read to the driver saying its present was shown
		// (VK_KHR_present_wait, through the client's Vulkan layer). only frames with a display time count.
		std::size_t m_display_frames{ };
		double      m_display_p50_ms{ };
		double      m_display_p90_ms{ };
		double      m_display_p99_ms{ };
		double      m_display_max_ms{ };

		// main thread mouse messages per frame; m_mouse_frames is 0 where they aren't counted (Linux).
		std::size_t m_mouse_frames{ };
		double      m_mouse_average{ };
		unsigned    m_mouse_max{ };
	};

	// the average rate of the slowest share of frames (0.01 for the 1% low): at least one frame. frame_ms sorted from
	// fastest to slowest.
	double slowest_frames_fps( const std::vector< double >& sorted_frame_ms, double share ) noexcept;

	// the nearest-rank percentile (0.99 for p99) of sorted values; 0 for none.
	double percentile( const std::vector< double >& sorted, double fraction ) noexcept;

	// frame times in ms; input to present and input to display in ms, one per frame that has it; mouse messages, one
	// per counted frame. any may be empty. the vectors are taken by value: they are sorted here.
	frame_summary_t summarize_frames( std::vector< double > frame_ms, std::vector< double > latency_ms,
	                                  std::vector< double > display_ms, const std::vector< unsigned >& mouse_messages );

}
