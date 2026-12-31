#pragma once

#include "feature_table.h"
#include "game_state.h"

#include <cstddef>
#include <cstdint>

// the HUD's numbers. a value is kept as the steps it shows (the number times 10^decimals, rounded), so it is formatted
// only when what it shows changes, and its width on screen follows its text. pure functions on plain data, so the tests
// cover them without a UI.
namespace p2sr::hud {
	// a float's full precision (its max_digits10), for routing outside runs:
	// values of 0.1 and up read the same only when they are the same.
	inline constexpr std::size_t max_readout_decimals{ 9 };

	// the speedrun rules allow a position, angles or velocity HUD at most 2
	// decimal places (sar_hud_precision 0 to 2): Run mode shows at most
	// that many, whatever the layout says; Practice up to max_readout_decimals.
	inline constexpr std::size_t run_readout_decimals{ 2 };

	// the decimal places a readout set to decimals shows in mode.
	std::size_t shown_decimals( std::size_t decimals, run_mode_t mode ) noexcept;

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

	// how wide a digit is on the HUD, in em: all of them the same.
	inline constexpr float digit_width{ 0.45f };

	// how wide a number's UTF-8 text is there, in em: digits, and the narrower or wider signs numbers have.
	float text_width( const char* text ) noexcept;

	// a number as shown: its text, which the document reads, and the steps in it.
	struct readout_axis_t {
		char         m_text[ 24 ]{ };
		std::int64_t m_steps{ stale_reading };
	};

	// the axis again from value: true, and its text formatted, when the
	// steps it shows changed (or force); false, and nothing formatted, when
	// it reads the same at decimals. known false reads as no_reading.
	bool read_axis( readout_axis_t& axis, float value, bool known, std::size_t decimals, bool force = false ) noexcept;
}
