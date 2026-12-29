#include "hud_speed.h"

#include <algorithm>
#include <cmath>

namespace p2sr::hud {
	namespace {
		constexpr option_t meter_full{ "meter_full", "Meter full at", option_type_t::number, 500, 100, 2000, 50,
		                               nullptr, 0, "u/s", nullptr };
	}

	speed_t speed_of( const vector_t& velocity ) noexcept {
		const double horizontal = std::hypot( velocity.m_x, velocity.m_y );
		const double total      = std::hypot( horizontal, velocity.m_z );

		return { static_cast< std::int32_t >( std::lround( total ) ),
		         static_cast< std::int32_t >( std::lround( horizontal ) ),
		         static_cast< std::int32_t >( std::lround( velocity.m_z ) ) };
	}

	std::int32_t meter_fill( const vector_t& velocity, std::int32_t full ) noexcept {
		const double total = std::hypot( velocity.m_x, velocity.m_y, velocity.m_z );

		return static_cast< std::int32_t >( std::lround( std::min( total / full, 1.0 ) * 100.0 ) );
	}

	SpeedElement::SpeedElement( ) : HudElement{ "speed", "Speed" } {
		place( anchor_t::bottom, 0.0f, -margin_y );
		placed_before( 0.4f, 0.823f );
		off_by_default( );

		option( on( "meter", "Meter" ), m_meter );
		option( on( "horizontal", "Horizontal speed" ), m_shows_horizontal );
		option( on( "vertical", "Vertical speed" ), m_shows_vertical );
		option( meter_full, m_meter_full );

		number( "speed", m_speed.m_total );
		number( "horizontal_speed", m_speed.m_horizontal );
		number( "vertical_speed", m_speed.m_vertical );
		value( "fill", m_fill );
	}

	void SpeedElement::update( const hud_frame_t& frame ) {
		m_speed = speed_of( frame.m_player.m_velocity );
		m_fill  = meter_fill( frame.m_player.m_velocity, m_meter_full );
	}
}
