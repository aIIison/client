#pragma once

#include "hud_readout_element.h"

// where the player looks.
namespace p2sr::hud {
	class AnglesElement : public HudElement< AnglesElement, ReadoutElement > {
	public:
		AnglesElement( );

	private:
		bool read( const player_state_t& player, vector_t& value ) override;
	};
}
