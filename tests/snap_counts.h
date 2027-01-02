#pragma once

#include "viewsnaps/snap_math.h"

#include <cstdint>

// what the game makes of an armed snap's counts, for the tests that turn a view without one.
namespace p2sr::viewsnaps {
	// the view after the game takes counts with these settings, in float as the game does it.
	inline view_t apply_counts( const view_t& from, const snap_values_t& values, std::int32_t right,
	                            std::int32_t down ) noexcept {
		const float x = static_cast< float >( right ) * values.m_sensitivity;
		const float y = static_cast< float >( down ) * values.m_sensitivity;

		return { clamp_pitch( from.m_pitch + default_turn * y ), wrap_yaw( from.m_yaw - values.m_yaw * x ) };
	}
}
