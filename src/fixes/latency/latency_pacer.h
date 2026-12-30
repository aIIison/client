#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	// how the Vulkan layer saw a frame end, in seconds of the steady clock.
	struct paced_frame_t {
		std::uint64_t m_frame{ };
		double        m_submitted{ };  // its last commands went to the GPU
		double        m_finished{ };   // the GPU had drawn it
		double        m_shown{ };      // vsync: the display took it. 0 for a frame that doesn't wait for the display
	};

	// when the display takes frames under vsync. the driver's word for it comes up to 2 ms late, by a different amount
	// each time, so the earliest reports say where the refreshes are.
	class DisplayClock {
	public:
		// the display's refresh rate as the system rounds it, in Hz; 0 while it isn't known. another one starts over.
		void set_rate( std::int32_t rate ) noexcept;

		// a frame was reported as shown.
		void shown( double reported ) noexcept;

		// the time between two refreshes; 0 while it isn't known.
		double period( ) const noexcept {
			return m_period;
		}

		// the refresh that took the last frame, and whether the one before that went by without a new frame.
		double refresh( ) const noexcept {
			return m_refresh;
		}

		bool skipped( ) const noexcept {
			return m_skipped;
		}

	private:
		// the system's rate is a whole number, so the period is measured: first after this many seconds, then after
		// twice as long each time. one this far from the system's rate is none: the frames came at their own pace.
		static constexpr double first_look{ 0.25 };
		static constexpr double most_off{ 0.02 };

		// a report this much before a refresh, in refreshes, still is that one's.
		static constexpr double early_room{ 0.25 };

		// how fast the refresh follows a report that is early or late, and how far from it one starts over, in
		// refreshes.
		static constexpr double follow_early{ 0.5 };
		static constexpr double follow_late{ 0.02 };
		static constexpr double lost{ 0.4 };

		void measure( double reported, double refreshes ) noexcept;

		std::int32_t m_rate{ };
		double       m_period{ };
		double       m_refresh{ };
		bool         m_skipped{ };

		// the measurement: where it started, its refreshes so far, and how long it is at the next look.
		double m_measured_from{ };
		double m_measured{ };
		double m_look{ };
	};

	// what frames wait their turn for: the GPU or the display.
	class FrameQueue {
	public:
		// how much of a frame's error the next lead takes. a late one costs frame rate, an early one only a little
		// latency.
		static constexpr double early_gain{ 0.03 };
		static constexpr double late_gain{ 0.5 };

		// how much each frame moves the averages.
		static constexpr double average_weight{ 1.0 / 16.0 };

		// it is free for the next frame then, and for one more each interval.
		void set_turns( double free, double interval ) noexcept {
			m_free     = free;
			m_interval = interval;
		}

		// a frame was ready this long after its start and this long before its turn.
		void arrived( double travel, double spare, double margin ) noexcept;

		// when the frame after this many others should start; 0 while nothing is known.
		double start( std::uint64_t others ) const noexcept {
			return m_lead < 0.0 ? 0.0 : m_free + static_cast< double >( others ) * m_interval - m_lead;
		}

		double interval( ) const noexcept {
			return m_interval;
		}

		// how long before its turn a frame starts; below 0 while that isn't known.
		double lead( ) const noexcept {
			return m_lead;
		}

	private:
		double m_free{ };
		double m_interval{ };
		double m_lead{ -1.0 };
		double m_travel{ };
	};

	// what the pacing has to go by.
	enum class pacer_state_t : std::uint8_t {
		off,
		waiting,  // no frames have ended yet that say when the next one should start
		usable,   // some have, whether or not there is anything to wait for
		lost,     // some had, and no more came
	};

	const char* pacer_state_name( pacer_state_t state ) noexcept;

	// Low latency's pacing (docs/re/latency.md): a frame that reaches the GPU or the display early only waits there, with
	// input that gets older. so each frame starts just early enough to arrive when the one ahead of it is out of the way.
	// a game that nothing holds back is never paced. plain code; the frame limiter applies it, on the game thread.
	class LatencyPacer {
	public:
		// how long before the GPU is free a frame should reach it.
		static constexpr double gpu_margin{ 0.0001 };

		// the same for the display, where a late frame costs a whole refresh: each one that is late makes it longer, and
		// it shortens again over some 2000 frames.
		static constexpr double least_display_margin{ 0.002 };
		static constexpr double late_step{ 0.001 };
		static constexpr double margin_frames{ 2000.0 };

		// with more refreshes than this going by without a new frame, the display waits for the frames.
		static constexpr double most_skips{ 0.05 };
		static constexpr double skips_weight{ 1.0 / 64.0 };

		// frames further apart than this (a load, a minimized window) start over.
		static constexpr double stale_after{ 0.25 };

		// the display's refresh rate as the system rounds it, in Hz; 0 while it isn't known.
		void set_rate( std::int32_t rate ) noexcept {
			m_clock.set_rate( rate );
		}

		// whether it is in use. the frames before that don't count for state( ).
		void set_on( bool on ) noexcept {
			if( on && !m_on )
				m_was_usable = false;

			m_on = on;
		}

		// for a demo's report.
		pacer_state_t state( double now ) const noexcept;

		// a frame starts and reads its input, which the game was ready to do at `ready`. ticks: the game simulates in
		// it, which takes longer.
		void started( std::uint64_t frame, double ready, double at, bool ticks ) noexcept;

		// one reached its end.
		void finished( const paced_frame_t& frame ) noexcept;

		// when this frame may start; 0: at once. the game simulates again in the first frame from next_tick on (0: not
		// known): the frames up to that one start earlier, so that its longer way holds nothing up.
		double start( std::uint64_t frame, double now, double next_tick ) const noexcept;

	private:
		static constexpr std::size_t kept_starts{ 32 };

		// the game simulates 60 times a second.
		static constexpr double shortest_tick{ 1.0 / 60.0 };

		struct start_t {
			std::uint64_t m_frame;
			double        m_at;
			bool          m_ticks;
		};

		// whether start( ) has something to go by.
		bool usable( double now ) const noexcept {
			return now - m_last.m_finished <= stale_after && m_gpu.lead( ) >= 0.0;
		}

		void reached_gpu( const paced_frame_t& frame, const start_t* start ) noexcept;
		void reached_display( const paced_frame_t& frame, const start_t* start ) noexcept;

		std::array< start_t, kept_starts > m_starts{ };
		paced_frame_t                      m_last{ };
		FrameQueue                         m_gpu;
		FrameQueue                         m_display;
		DisplayClock                       m_clock;
		double                             m_display_margin{ least_display_margin };
		double                             m_skips{ };
		bool                               m_on{ };
		bool                               m_was_usable{ };  // since it was switched on

		// how long the game thread is busy with a frame, and how much longer with one that simulates.
		double m_busy{ };
		double m_tick_cost{ };
	};

}
