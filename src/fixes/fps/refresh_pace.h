#pragma once

#include "qpc.h"

#include <algorithm>

namespace p2sr {

	// picks the frames that redraw something shown N times a second: those nearest to N a second, evenly spaced. both
	// sides count from the frame's start, so a frame that got to its drawing late, like one with a game tick, doesn't
	// move the next redraw.
	class RefreshPace {
	public:
		// a frame starts.
		void frame( Qpc::tick_t now ) noexcept {
			// a load or a hitch says little about the frames after it.
			const Qpc::tick_t length = std::min( now - m_start, Qpc::ticks( 50.0 ) );

			m_length += ( length - m_length ) / 16;
			m_start = now;
		}

		// when this frame started: what to pass to due( ) for something drawn in it.
		Qpc::tick_t start( ) const noexcept {
			return m_start;
		}

		// whether this frame redraws what was drawn in the frame that started at drawn. always before the first frame.
		// ahead: the same for the next frame, as far as anyone can tell.
		bool due( Qpc::tick_t drawn, Qpc::tick_t interval, bool ahead = false ) const noexcept {
			// waiting one more frame would miss the interval by more than redrawing now. a bit over half a frame, as
			// half would be a coin toss at 1.5 times the rate (180 fps for 120 redraws).
			const Qpc::tick_t early = m_length * 6 / 10;
			const Qpc::tick_t start = ahead ? m_start + m_length : m_start;

			return !m_start || start - drawn + early >= interval;
		}

	private:
		Qpc::tick_t m_start{ };
		Qpc::tick_t m_length{ };  // smoothed
	};

}
