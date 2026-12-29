#include "hud_position.h"

#include "bridge/engine_bridge.h"

namespace p2sr::hud {
	namespace {
		// the player's origin, at their feet, or their eye, the origin plus the view offset.
		constexpr setting_choice_t points[]{ { "origin", "Origin (feet)" }, { "eye", "Eye" } };
		constexpr std::int32_t     eye{ 1 };

		constexpr option_t point_option{
		    "point", "Point", option_type_t::choice, 0, 0, 0, 0, points, 2, nullptr, nullptr };
	}

	PositionElement::PositionElement( ) : HudElement{ "position", "Position" } {
		place( anchor_t::right, -margin_x, -0.116f );
		off_by_default( );

		axes( on( "x", "X" ), on( "y", "Y" ), on( "z", "Z" ) );
		option( point_option, m_point );
		look( );
	}

	bool PositionElement::eye_offset( vector_t& offset ) const {
		return game( ).player_view_offset( offset );
	}

	bool PositionElement::read( const player_state_t& player, vector_t& value ) {
		value = player.m_position;

		if( m_point != eye )
			return true;

		vector_t offset{ };
		if( !eye_offset( offset ) )
			return false;

		value = { value.m_x + offset.m_x, value.m_y + offset.m_y, value.m_z + offset.m_z };
		return true;
	}
}
