#pragma once

#include "game_state.h"

#include <cmath>

// places in the world: how far apart two are, and what lies between them.
namespace p2sr {
	// false for one with an endless number in it, or one that is none.
	inline bool finite( const vector_t& value ) noexcept {
		return std::isfinite( value.m_x ) && std::isfinite( value.m_y ) && std::isfinite( value.m_z );
	}

	// how far apart two places are, in units.
	inline float apart( const vector_t& one, const vector_t& other ) noexcept {
		const float x = one.m_x - other.m_x;
		const float y = one.m_y - other.m_y;
		const float z = one.m_z - other.m_z;

		return std::sqrt( x * x + y * y + z * z );
	}

	// the length of a move or a speed over the ground; what goes up or down doesn't count.
	inline float across( const vector_t& move ) noexcept {
		return std::hypot( move.m_x, move.m_y );
	}

	// how far apart two places are over the ground.
	inline float across( const vector_t& from, const vector_t& to ) noexcept {
		return std::hypot( to.m_x - from.m_x, to.m_y - from.m_y );
	}

	inline float dot( const vector_t& one, const vector_t& other ) noexcept {
		return one.m_x * other.m_x + one.m_y * other.m_y + one.m_z * other.m_z;
	}

	// the place a share (0 to 1) of the way from start to end.
	inline vector_t between( const vector_t& start, const vector_t& end, float share ) noexcept {
		return { start.m_x + ( end.m_x - start.m_x ) * share, start.m_y + ( end.m_y - start.m_y ) * share,
		         start.m_z + ( end.m_z - start.m_z ) * share };
	}
}
