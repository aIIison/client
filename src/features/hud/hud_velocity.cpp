#include "hud_velocity.h"

namespace p2sr::hud {
	VelocityElement::VelocityElement( ) : HudElement{ "velocity", "Velocity" } {
		place( anchor_t::right, -margin_x, 0.096f );
		off_by_default( );

		axes( on( "x", "X" ), on( "y", "Y" ), on( "z", "Z" ) );
		look( );
	}

	bool VelocityElement::read( const player_state_t& player, vector_t& value ) {
		value = player.m_velocity;
		return true;
	}
}
