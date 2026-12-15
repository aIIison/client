#pragma once

namespace p2sr {

	// Low latency's pacing on every GPU (#1168), in the spirit of LatencyFleX:
	// when frames back up behind the GPU or the display, start each frame
	// later instead, before the game reads its input, so the frame reaches
	// DXVK just as there is room for it. the waiting moves from after the
	// input read (the game thread waits for the presenting thread, which waits
	// inside DXVK's Present) to before it, which takes that time out of the
	// delay between input and screen.
	//
	// it learns from DXVK's Present only (platform/present_timing.h): how long
	// each one held the presenting thread beyond DXVK's own cost, and how far
	// apart they returned. while Presents are held, frames start one bottleneck
	// interval apart plus enough to drain the backlog in about drain_frames;
	// while they aren't, the interval shrinks by release each frame, so the
	// pacing gives way as soon as the bottleneck does. a game that isn't
	// held back (CPU-bound, below the cap) is never paced: interval( ) stays 0.
	// the frame limiter applies it (frame_limiter.h): the next frame starts no
	// earlier than interval( ) after this one started. plain code, so the
	// tests drive it without the game. the game thread only.
	class LatencyPacer {
	public:
		// a Present held this much beyond DXVK's own cost means a backlog.
		static constexpr double backlog_threshold{ 0.0002 };
		// DXVK's own cost is never taken above this, so a Present that is held
		// on every frame (vsync from the first frame on) still counts as held.
		static constexpr double cost_limit{ 0.0003 };
		// how fast the cost estimate rises toward a slower Present (per Present).
		static constexpr double cost_rise{ 0.000001 };
		// held Presents in a row before pacing starts, so a lone slow Present
		// (a shader compile) doesn't pace anything.
		static constexpr int backlog_presents{ 2 };
		// how many frames a backlog is drained over.
		static constexpr double drain_frames{ 8.0 };
		// how much faster each frame may start while nothing is held.
		static constexpr double release{ 0.01 };
		// no pacing below this, and never more than this.
		static constexpr double min_interval{ 0.00005 };
		static constexpr double max_interval{ 0.1 };
		// Presents further apart than this (a load, a minimized window) start over.
		static constexpr double stale_after{ 0.25 };

		// one timed Present: how long DXVK held the presenting thread, and the
		// time since the previous timed Present returned (0 for the first).
		void present( double held, double since_previous ) noexcept;

		// the shortest time between two frame starts; 0 while not pacing.
		double interval( ) const noexcept {
			return m_interval;
		}

		// the bottleneck's interval as the Presents show it.
		double present_interval( ) const noexcept {
			return m_present_interval;
		}

		void reset( ) noexcept;

	private:
		double m_interval{ };
		double m_cost{ -1.0 };
		double m_present_interval{ };
		int    m_held_in_row{ };
	};

}
