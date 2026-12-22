#pragma once

#include "feature_table.h"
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

	// a float's full precision (its max_digits10), for routing outside runs:
	// values of 0.1 and up read the same only when they are the same.
	inline constexpr std::size_t max_readout_decimals{ 9 };

	// the speedrun rules allow a position, angles or velocity HUD at most 2
	// decimal places (sar_hud_precision 0 to 2, #596): Run mode shows at most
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

	// a shown number's width, in characters of its monospaced figures
	// (#1206): as wide as its text, so no room is left around it, and steady
	// as its digits come and go. a longer text widens it at once; a shorter
	// one narrows it only once texts that short have held for
	// fit_hold_seconds, so a rate flickering between 99 and 100 doesn't make
	// the panel jitter. the document turns it into a width that tweens.
	inline constexpr double fit_hold_seconds{ 2.0 };

	struct fit_t {
		std::int32_t m_width{ };      // bound to the HUD's model
		std::int32_t m_length{ };     // the text's now
		std::int32_t m_held{ };       // the longest text since it got shorter
		double       m_narrow_at{ };  // when it narrows to m_held; 0 for no narrowing due
	};

	// the characters of UTF-8 text.
	std::size_t text_length( const char* text ) noexcept;

	// the fit for a text now length characters long at now (seconds); at
	// once also narrows it without the wait (an option changed what shows).
	// true when m_width changed.
	bool fit_length( fit_t& fit, std::size_t length, double now, bool at_once = false ) noexcept;

	// a narrowing that is due by now: true when m_width changed.
	bool settle_fit( fit_t& fit, double now ) noexcept;

	// the earliest of due and the fit's narrowing (0 for none on either side).
	double next_narrowing( double due, const fit_t& fit ) noexcept;

	// one axis of a readout: the text bound to the HUD's model, the steps it
	// shows and its width.
	struct readout_axis_t {
		char         m_text[ 24 ]{ };
		std::int64_t m_steps{ stale_reading };
		fit_t        m_fit{ };
	};

	// the axis's fit to its text, after its text changed: true when its width changed.
	bool fit_axis( readout_axis_t& axis, double now, bool at_once = false ) noexcept;

	// one readout element's axes: x, y, z, or pitch, yaw, roll.
	using readout_t = std::array< readout_axis_t, readout_axes >;

	// the axis again from value: true, and its text formatted, when the
	// steps it shows changed (or force); false, and nothing formatted, when
	// it reads the same at decimals. known false reads as no_reading.
	bool read_axis( readout_axis_t& axis, float value, bool known, std::size_t decimals, bool force ) noexcept;
}
