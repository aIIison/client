#pragma once

#include "game_state.h"

#include <array>
#include <cstddef>
#include <cstdint>

// what the demos' timing messages are measured with: the game's speed against the real time, and how long a pause lasts.
// both are fed once a frame and allocate nothing.
namespace p2sr::demos {
	// ticks the game simulated, and the real time they took.
	struct tick_span_t {
		std::int32_t m_after;  // the tick it starts at
		std::int32_t m_ticks;
		double       m_seconds;
	};

	// the game's time against the real time: 1 is as it should be, below it the game ran slow.
	inline double speed_of( const tick_span_t& span, float interval ) noexcept {
		return span.m_ticks * static_cast< double >( interval ) / span.m_seconds;
	}

	// a stretch of play at another speed: all of it, and the window that was furthest off.
	struct speed_departure_t {
		tick_span_t m_whole;
		tick_span_t m_worst;
	};

	// the game's speed while it is played. SourceAutoRecord looks at one window of 30 ticks after the other. here a window
	// starts in every frame, so what it would report is found wherever its windows lie.
	class SpeedMeter {
	public:
		// the limits are SourceAutoRecord's: a speed on one of them is still fine.
		static constexpr std::int32_t warm_up_ticks{ 60 };
		static constexpr std::int32_t window_ticks{ 30 };
		static constexpr double       slowest{ 0.9 };
		static constexpr double       fastest{ 1.1 };

		// measures anew, from a file's start on. the level is being played since that tick.
		void start( std::int32_t level_tick ) noexcept;

		// a new level, or one that started over: its first ticks aren't measured.
		void level_started( std::int32_t level_tick ) noexcept;

		// a frame of play: the tick it is at, and the real time since the last frame. true when a departure ended: it is
		// in departure.
		bool play( std::int32_t tick, double seconds, float interval, speed_departure_t& departure ) noexcept;

		// a pause or a load: the next window starts after it. true when that ended a departure.
		bool interrupt( speed_departure_t& departure ) noexcept;

		// all that was measured since start( ), and in how many departures.
		const tick_span_t& total( ) const noexcept {
			return m_total;
		}

		std::uint32_t departures( ) const noexcept {
			return m_departures;
		}

	private:
		// a frame that brought a new tick, on the meter's own clock.
		struct sample_t {
			std::int32_t m_tick;
			double       m_seconds;
		};

		void        begin_window( std::int32_t tick ) noexcept;
		void        add_sample( std::int32_t tick ) noexcept;
		tick_span_t window( ) const noexcept;
		bool        judge( const tick_span_t& window, float interval, speed_departure_t& departure ) noexcept;
		bool        end_departure( speed_departure_t& departure ) noexcept;

		// the ticks from one window back on, each once. none: no window is open.
		std::array< sample_t, window_ticks + 2 > m_samples{ };
		std::size_t                              m_sample_count{ };
		double                                   m_seconds{ };
		std::int32_t                             m_measured_from{ };  // the first tick after the warm-up

		// a departure going: which way, and since when.
		int               m_direction{ };  // -1 slow, 1 fast, 0 none
		sample_t          m_since{ };
		speed_departure_t m_departure{ };

		tick_span_t   m_total{ };
		std::uint32_t m_departures{ };
	};

	// what the game and the fullgame timer count up during a pause.
	struct pause_counts_t {
		std::uint32_t m_idle_ticks;  // server ticks that simulated nothing
		std::int32_t  m_credited;    // ticks the timer counted for pauses in its run
	};

	// a pause, or the part of it that is in one demo.
	struct pause_part_t {
		std::int32_t  m_tick{ };  // where the game stood
		double        m_seconds{ };
		std::uint32_t m_idle_ticks{ };
		std::int32_t  m_credited{ };
		bool          m_policy{ };     // the timer's rules count a pause here, whatever it came to
		bool          m_fullgame{ };   // a fullgame run was going
		bool          m_challenge{ };  // a chamber's attempt was going
		bool          m_earlier{ };    // it was on already when the part starts
		const char*   m_cause{ };      // null: not known
		coop_role_t   m_role{ };       // which side this is
		bool          m_server{ };     // the server is in this process: its idle ticks are known
	};

	class PauseMeter {
	public:
		// the real time since the last frame, and where the counts are now. called on every frame of a level.
		void frame( double seconds, const pause_counts_t& counts ) noexcept;

		// a pause was seen. earlier: it was on already as the level came in.
		void begin( std::int32_t tick, bool earlier ) noexcept;
		void end( ) noexcept;

		// the pause goes on in another demo: what comes now is a part of its own.
		void split( ) noexcept;

		bool going( ) const noexcept {
			return m_going;
		}

		// the part so far. what isn't counted here (the clocks, the cause and the side) is the caller's to fill in.
		pause_part_t& part( ) noexcept {
			return m_part;
		}

	private:
		bool           m_going{ };
		pause_part_t   m_part{ };
		pause_counts_t m_last{ };
		pause_counts_t m_added{ };  // by the last frame
	};
}
