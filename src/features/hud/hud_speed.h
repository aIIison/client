#pragma once

#include "hud_element.h"

#include <cstdint>

// the speed, its horizontal and vertical parts, and a meter.
namespace p2sr::hud {
	struct speed_t {
		std::int32_t m_total;  // units per second, rounded
		std::int32_t m_horizontal;
		std::int32_t m_vertical;
	};

	speed_t speed_of( const vector_t& velocity ) noexcept;

	// how much of the meter that is, in percent.
	std::int32_t meter_fill( const vector_t& velocity, std::int32_t full ) noexcept;

	class SpeedElement : public HudElement< SpeedElement > {
	public:
		SpeedElement( );

	private:
		void update( const hud_frame_t& frame ) override;

		speed_t      m_speed{ };
		std::int32_t m_fill{ };

		// its options.
		std::int32_t m_meter{ };
		std::int32_t m_shows_horizontal{ };
		std::int32_t m_shows_vertical{ };
		std::int32_t m_meter_full{ };
	};
}
