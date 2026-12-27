#pragma once

#include <cstdint>

// out of challenge mode no timer tells when a level's run started: seen from the hold on that start instead.
namespace p2sr::recorded_partner {
	class RunStartWatch {
	public:
		// each frame, with whether the run's start still waits and the tick it is held until. the tick it started at, on
		// the frame after it did; -1 on every other.
		std::int32_t sees( bool waits, std::int32_t tick, std::int32_t wanted ) noexcept {
			const std::int32_t before = m_seen;
			m_seen                    = tick;

			if( waits || !m_waited ) {
				m_waited = waits;
				return -1;
			}

			// a frame can cover more than one tick. a held start came on its tick.
			m_waited = false;
			m_tick   = wanted > before && wanted <= tick ? wanted : tick;

			return m_tick;
		}

		// the tick this level's run started at, also for an instant restart that comes back after it; -1 before.
		std::int32_t tick( ) const noexcept {
			return m_tick;
		}

		// a savestate was loaded.
		void loaded( ) noexcept {
			m_waited = false;
		}

	private:
		std::int32_t m_seen{ -1 };
		std::int32_t m_tick{ -1 };
		bool         m_waited{ };
	};
}
