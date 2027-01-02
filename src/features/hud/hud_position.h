#pragma once

#include "hud_readout_element.h"

#include <cstdint>

// where the player is: their feet or their eye.
namespace p2sr::hud {
	class PositionElement : public HudElement< PositionElement, ReadoutElement > {
	public:
		PositionElement( );

	private:
		bool read( const player_state_t& player, vector_t& value ) override;

		std::int32_t m_point{ };  // its option
	};
}
