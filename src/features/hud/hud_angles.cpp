#include "hud_angles.h"

namespace p2sr::hud {
	AnglesElement::AnglesElement( ) : HudElement{ "angles", "Angles" } {
		place( anchor_t::right, -margin_x, -0.01f );
		off_by_default( );

		axes( on( "pitch", "Pitch" ), on( "yaw", "Yaw" ), off( "roll", "Roll" ) );
		look( );
	}

	bool AnglesElement::read( const player_state_t& player, vector_t& value ) {
		value = player.m_angles;
		return true;
	}
}
