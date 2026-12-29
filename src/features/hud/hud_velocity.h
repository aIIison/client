#pragma once

#include "hud_readout_element.h"

// how fast the player moves along each axis.
namespace p2sr::hud {
	class VelocityElement : public HudElement< VelocityElement, ReadoutElement > {
	public:
		VelocityElement( );

	private:
		bool read( const player_state_t& player, vector_t& value ) override;
	};
}
