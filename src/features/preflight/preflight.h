#pragma once

#include "feature_table.h"
#include "run_mode/run_mode.h"

#include <array>
#include <cstddef>
#include <cstdint>

// the pre-run check (#611): every reason on the run badge as a line that
// says what it is and how to fix it. the badge's reasons are run mode's
// (run_mode/run_mode.h); this only reads them, and splits "Unverified fixes
// on" into the rows behind it. what a fix does to
// the game goes through the client (preflight_screen.h).
namespace p2sr::preflight {
	// what a line's button does.
	enum class fix_t : std::uint8_t {
		none,          // nothing to press: the note says what to do
		run_mode,      // switch to Run mode
		cheats,        // sv_cheats 0
		timescale,     // host_timescale 1
		feature_off,   // switch the line's feature row off
		mods_off,      // switch the unverified native mods off, from the next start
		modpacks_off,  // switch every modpack off that Run mode doesn't allow
		rule_value,    // set the line's console variable to its value: the nearest the rules allow, or the game's own
		restart,       // start the game again without instant savestates, back where the player is (#1019)
	};

	// what the check reads: the badge, and what the badge's fixes and the
	// waiting fixes are made of.
	struct setup_t {
		run_mode::badge_t m_badge;
		run_mode_t        m_mode;
		feature_values_t  m_values;
		feature_flags_t   m_available;
		bool              m_mods_next_off;     // every unverified mod is switched off: gone from the next start
		bool              m_modpacks_leaving;  // the modpack Run mode doesn't allow is switched off and on its way out: gone when the map ends
		char              m_modpack[ 64 ]{ };  // the first mounted modpack Run mode doesn't allow (#1013, #1338)
		// the value of each run_mode::rules[] entry, for those the badge's
		// m_rules names, and its value as the game started it (NaN: unknown).
		std::array< float, run_mode::rule_count > m_rule_values;
		std::array< float, run_mode::rule_count > m_rule_starts;
		// what a start doesn't clear of the run so far (#1639): it goes on with
		// that run, a development command's effect is still on, or the coop
		// session keeps its own cheat mark.
		bool m_run_goes_on{ };
		bool m_development_on{ };
		bool m_session_marked{ };
	};

	// one line: bound to the screen's lists as they are.
	struct line_t {
		std::int32_t m_index;    // its place among all lines, for the focus
		std::int32_t m_fix;      // fix_t
		std::int32_t m_feature;  // the row feature_off switches; -1 for the others
		std::int32_t m_rule;     // the run_mode::rules[] entry rule_value sets; -1 for the others
		float        m_value;    // the value rule_value sets
		char         m_title[ 48 ];
		char         m_note[ 192 ];
		char         m_button[ 32 ];
		char         m_when[ 24 ];  // in place of the button: when it clears ("Next start"); empty with a button
		bool         m_counts;      // keeps an attempt from counting; else it only shows as not verified
		bool         m_can_fix;     // its button can act now
		bool         m_holds;       // a start waits at the check for it (#934); not for test mode, nor for what the start itself clears (#1639)
	};

	// more than the badge can give: the counting reasons, the pending rows,
	// the modpacks and every rule broken at once, now or earlier.
	constexpr std::size_t max_lines = 48;

	// the lines for this setup, the counting ones first, in the order of the
	// badge's reasons; how many were written. none: the setup is Run · legal.
	std::size_t build_lines( const setup_t& setup, line_t* lines, std::size_t capacity ) noexcept;

	// ---- the check before a start (#934) --------------------------------------

	// the set of problems these lines name, as one number: the same lines
	// give the same key, none gives 0. lines that don't hold a start are
	// left out.
	std::uint64_t problem_key( const line_t* lines, std::size_t count ) noexcept;

	// whether a start that could be submitted stops at the check first. only
	// a Run-mode start with problems does, and not when they are the set the
	// player last chose Play anyway for this session (accepted), so a quick
	// restart doesn't ask again. a start with no problems forgets that set:
	// the same problems coming back later ask again.
	bool check_first( run_mode_t mode, std::uint64_t problems, std::uint64_t& accepted ) noexcept;
}
