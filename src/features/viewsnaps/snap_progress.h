#pragma once

#include <cstdint>

// the viewsnap hint's progress (#1309): how far the player's raw mouse counts
// went toward each axis's game counts for the armed snap, in the step's
// direction, and whether the snap landed (every axis it turns got all its
// counts). Pure and header-only; read once a frame while a snap is armed.
namespace p2sr::viewsnaps {
	// what the count divider says: the game counts it handed out since the
	// snap was armed and the raw counts it still carries, per axis.
	struct divider_state_t {
		std::uint32_t m_divider_x{ 1 };
		std::uint32_t m_divider_y{ 1 };
		std::int64_t  m_given_x{ };
		std::int64_t  m_given_y{ };
		std::int64_t  m_carry_x{ };
		std::int64_t  m_carry_y{ };
	};

	// 0 to 1 per axis; an axis the step doesn't turn stays 0.
	struct snap_meter_t {
		float m_x{ };
		float m_y{ };
		bool  m_landed{ };
	};

	namespace detail {
		inline float axis_fill( std::int32_t counts, std::uint32_t divider, std::int64_t given, std::int64_t carry ) noexcept {
			if( counts == 0 )
				return 0.0f;
			const std::int64_t sign   = counts > 0 ? 1 : -1;
			const double       need   = static_cast< double >( counts * sign ) * ( divider ? divider : 1u );
			const double       toward = static_cast< double >( ( given * static_cast< std::int64_t >( divider ? divider : 1u ) + carry ) * sign );
			const double       fill   = toward / need;
			return fill < 0.0 ? 0.0f : fill > 1.0 ? 1.0f
			                                      : static_cast< float >( fill );
		}

		inline bool axis_done( std::int32_t counts, std::int64_t given ) noexcept {
			return counts == 0 || ( counts > 0 ? given >= counts : given <= counts );
		}
	}

	// counts_x and counts_y are the step's game counts (snap_values_t's):
	// right and down positive.
	inline snap_meter_t snap_meter( std::int32_t counts_x, std::int32_t counts_y, const divider_state_t& state ) noexcept {
		snap_meter_t meter;
		meter.m_x      = detail::axis_fill( counts_x, state.m_divider_x, state.m_given_x, state.m_carry_x );
		meter.m_y      = detail::axis_fill( counts_y, state.m_divider_y, state.m_given_y, state.m_carry_y );
		meter.m_landed = ( counts_x != 0 || counts_y != 0 ) && detail::axis_done( counts_x, state.m_given_x ) && detail::axis_done( counts_y, state.m_given_y );
		return meter;
	}
}
