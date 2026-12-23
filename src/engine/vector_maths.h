#pragma once

#include "game_state.h"

#include <cmath>

// places in the world: how far apart two are, and what lies between them.
namespace p2sr {
	// how far apart two places are, in units.
	inline float apart( const vector_t& one, const vector_t& other ) noexcept {
		const float x = one.m_x - other.m_x, y = one.m_y - other.m_y, z = one.m_z - other.m_z;
		return std::sqrt( x * x + y * y + z * z );
	}

	// the place a share (0 to 1) of the way from start to end.
	inline vector_t between( const vector_t& start, const vector_t& end, float share ) noexcept {
		return { start.m_x + ( end.m_x - start.m_x ) * share, start.m_y + ( end.m_y - start.m_y ) * share,
		         start.m_z + ( end.m_z - start.m_z ) * share };
	}
}
