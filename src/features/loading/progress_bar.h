#pragma once

#include <cstddef>
#include <cstdint>

// the bar of the loading and boot screens (#1240). it can only move when
// the game thread calls back (the engine's progress calls, its start-up
// stages, frames), and those come seconds apart in some stages. between two
// stages it estimates: it keeps creeping from the stage reached towards the
// next one's percentage, slower the longer the stage lasts, never reaching
// it. it follows that estimate in steps of at most max_step, so a stage
// that comes late (after an engine stall) never makes it jump, and once the
// load is done it glides the rest of the way to 100 in finish_seconds, as
// long as the screen takes to fade (in steps of at most max_step too, so a
// slow frame takes longer). it never runs backwards. purely visual: nothing
// waits for it.
namespace p2sr::loading {
	// between stages the estimate covers 63% of the way to the next stage's
	// percentage in creep_seconds.
	inline constexpr float creep_seconds{ 0.5f };

	// the bar covers 95% of the way to the estimate in follow_seconds.
	inline constexpr float follow_seconds{ 0.1f };

	// the most the bar moves in one step, in percent, and how often it
	// steps at most: 60 times a second, and during a load only once the
	// last step was presented, so no present shows more than one step.
	inline constexpr float        max_step{ 5.0f };
	inline constexpr std::int64_t step_interval_us{ 16667 };

	// a present count for advance( ) that never holds a step back.
	inline constexpr std::uint32_t uncounted_presents{ 0xffffffffu };

	// a step after a longer pause (an engine stall) counts as this long.
	inline constexpr float max_step_seconds{ 0.05f };

	// the glide to 100 once the load is done: the screen's fade out.
	inline constexpr float finish_seconds{ 0.12f };

	// one step of the bar as presented: microseconds from the bar's start,
	// the bar from then on, and the stage then (the engine's, or -1).
	struct bar_sample_t {
		std::int32_t m_us;
		float        m_bar;
		std::int32_t m_stage;
	};

	// steps kept per bar for its log; later ones aren't.
	inline constexpr std::size_t max_bar_samples{ 1024 };

	// how smoothly a bar moved over its steps: the largest, and the longest
	// it stood still before it reached 100.
	struct bar_motion_t {
		float        m_max_step;
		std::int64_t m_max_still_us;
	};

	bar_motion_t bar_motion( const bar_sample_t* samples, std::size_t count ) noexcept;

	class ProgressBar {
	public:
		// a new bar at from, 0 to 100 (where a restart's cover left it).
		void start( float from, std::int64_t now_us ) noexcept;

		// a load chained to the last one carries on from where the bar is,
		// with the same samples.
		void carry_on( std::int64_t now_us ) noexcept;

		// the stage reached shows percent, the next one would show next. a
		// lower percent than the last changes nothing; the same one only
		// raises next.
		void reach( float percent, float next, std::int64_t now_us ) noexcept;

		// done: the rest of the way to 100 in finish_seconds from now.
		void finish( std::int64_t now_us ) noexcept;

		// whether a step may come at now.
		bool due( std::int64_t now_us ) const noexcept {
			return now_us - m_step_us >= step_interval_us && !full( );
		}

		// one step at now, at most one per step_interval_us; true when the
		// bar moved. presents counts the screen's presents so far (the
		// engine's and the client's): while it hasn't changed since the last
		// step, that step isn't on screen yet and the bar waits for it.
		// uncounted_presents (frames, which all present) never waits.
		bool advance( std::int64_t now_us, std::uint32_t presents = uncounted_presents ) noexcept;

		// the bar as it showed from now, for the log: each step.
		void sample( std::int64_t now_us, std::int32_t stage ) noexcept;

		float value( ) const noexcept {
			return m_value;
		}

		bool full( ) const noexcept {
			return m_value >= 100.0f;
		}

		const bar_sample_t* samples( ) const noexcept {
			return m_samples;
		}

		std::size_t sample_count( ) const noexcept {
			return m_sample_count;
		}

		bar_motion_t motion( ) const noexcept {
			return bar_motion( m_samples, m_sample_count );
		}

	private:
		float estimate( std::int64_t now_us ) const noexcept;

		float         m_value{ };
		float         m_floor{ };  // the stage reached
		float         m_next{ };   // the stage after it
		std::int64_t  m_start_us{ };
		std::int64_t  m_stage_us{ };                          // when the stage was reached
		std::int64_t  m_step_us{ };                           // the last step
		std::uint32_t m_step_presents{ uncounted_presents };  // the present count at it
		bool          m_finishing{ };
		float         m_finish_from{ };
		std::int64_t  m_finish_us{ };
		bar_sample_t  m_samples[ max_bar_samples ]{ };
		std::size_t   m_sample_count{ };
	};
}
