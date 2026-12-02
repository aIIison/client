#pragma once

#include "game_state.h"

#include <array>
#include <cstddef>
#include <cstdint>

// the HUD's readouts (#501): the player's position, angles and velocity, each
// axis a number with the element's decimal places. A value is kept as the
// steps it shows (the number times 10^decimals, rounded), so the HUD formats
// an axis only when what it shows changes. Pure functions on plain data, so
// the tests cover them without a UI.
namespace p2sr::hud {
	inline constexpr std::size_t readout_axes{ 3 };
	inline constexpr std::size_t max_readout_decimals{ 3 };

	// a value the HUD has nothing for (no player yet), shown as an em dash.
	inline constexpr std::int64_t no_reading{ INT64_MIN };

	// an axis not formatted since its options changed: never equal to a reading.
	inline constexpr std::int64_t stale_reading{ INT64_MAX };

	// the value in steps of 10^-decimals, rounded half away from zero;
	// no_reading for a value that isn't finite. decimals past
	// max_readout_decimals count as that many.
	std::int64_t readout_steps( float value, std::size_t decimals ) noexcept;

	// the steps as the HUD shows them: "1024.50", "-0.03", "0" (never "-0"),
	// the em dash for no_reading.
	void format_readout( std::int64_t steps, std::size_t decimals, char* buffer, std::size_t size ) noexcept;

	// one axis of a readout: the text bound to the HUD's model, and the steps it shows.
	struct readout_axis_t {
		char         m_text[ 24 ]{ };
		std::int64_t m_steps{ stale_reading };
	};

	// one readout element's axes: x, y, z, or pitch, yaw, roll.
	using readout_t = std::array< readout_axis_t, readout_axes >;

	// the axis again from value: true, and its text formatted, when the
	// steps it shows changed (or force); false, and nothing formatted, when
	// it reads the same at decimals. known false reads as no_reading.
	bool read_axis( readout_axis_t& axis, float value, bool known, std::size_t decimals, bool force ) noexcept;
}
