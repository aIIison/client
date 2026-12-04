#pragma once

#include "feature_table.h"
#include "run_mode/run_mode.h"

#include <cstddef>
#include <cstdint>

// the pre-run check (#611): every reason on the run badge as a line that
// says what it is and how to fix it. the badge's reasons are run mode's
// (run_mode/run_mode.h); this only reads them, and splits "Unverified fixes
// on" into the rows and display adjustments behind it. what a fix does to
// the game goes through the client (preflight_screen.h).
namespace p2sr::preflight {
	// what a line's button does.
	enum class fix_t : std::uint8_t {
		none,          // nothing to press: the note says what to do
		run_mode,      // switch to Run mode
		cheats,        // sv_cheats 0
		timescale,     // host_timescale 1
		feature_off,   // switch the line's feature row off
		render_scale,  // Render scale back to 100%
		intensity,     // Intensity back to 1.0
		mods_off,      // switch the unverified native mods off, from the next start
		modpacks_off,  // switch every modpack off
	};

	// what the check reads: the badge, and what the badge's fixes and the
	// waiting fixes are made of.
	struct setup_t {
		run_mode::badge_t m_badge;
		run_mode_t        m_mode;
		feature_values_t  m_values;
		feature_flags_t   m_available;
		float             m_render_scale{ 1.0f };  // mat_viewportscale
		float             m_intensity{ 1.0f };     // r_intensity
		feature_flags_t   m_next_off;              // rows that run, but whose setting is off: gone from the next start
		bool              m_mods_next_off;         // every unverified mod is switched off: gone from the next start
		bool              m_modpacks_leaving;      // modpacks are mounted, none switched on: out when the map ends
	};

	// one line: bound to the screen's lists as they are.
	struct line_t {
		std::int32_t m_index;    // its place among all lines, for the focus
		std::int32_t m_fix;      // fix_t
		std::int32_t m_feature;  // the row feature_off switches; -1 for the others
		char         m_title[ 48 ];
		char         m_note[ 192 ];
		char         m_button[ 32 ];
		char         m_when[ 24 ];  // in place of the button: when it clears ("Next start"); empty with a button
		bool         m_counts;      // keeps an attempt from counting; else it only shows as not verified
		bool         m_can_fix;     // its button can act now
	};

	// more than the badge can give: six counting reasons, the pending rows,
	// the two display adjustments and the modpacks.
	constexpr std::size_t max_lines = 24;

	// the lines for this setup, the counting ones first, in the order of the
	// badge's reasons; how many were written. none: the setup is Run · legal.
	std::size_t build_lines( const setup_t& setup, line_t* lines, std::size_t capacity ) noexcept;
}
