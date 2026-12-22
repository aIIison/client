#pragma once

#include <cstdint>
#include <string>

// instant savestates for one game: they are no setting. Practice
// mode's Restart with instant savestates starts one game with them (the
// resume file, resume.h); that game leaves a mark in the user data folder,
// and the next start through the boot step asks before the game starts:
// with them, or for runs. The answer holds for that start only, and a game
// started without them takes the mark away, so the one after it doesn't
// ask. Portable and without OS calls: the boot step shows the question
// through os/dialog.h, and both read and write only the user data folder.
namespace p2sr::game_restart {
	// in the user data folder: the last game ran with instant savestates.
	inline constexpr const char* instant_mark_name{ "instant_savestates_ran" };

	// the boot step's answer for the core in the same process (after exec
	// on Linux): "1" for a start with them, unset for one without.
	inline constexpr const char* instant_variable{ "P2SR_INSTANT_SAVESTATES" };

	// test runs only (-p2sr_test): "with" or "without" answers the question
	// in place of the dialog, so a hidden run never waits on it.
	inline constexpr const char* test_answer_variable{ "P2SR_INSTANT_ANSWER" };

	// the question the boot step asks. Start for runs is the default:
	// Enter, Escape and closing the dialog all start a run-legal game.
	inline constexpr const char* question_heading{ "Start with instant savestates?" };
	inline constexpr const char* question_text{
	    "The last game ran with instant savestates for Practice mode. A game started with them can't count for runs." };
	inline constexpr const char* question_with{ "Start with instant savestates\nFor Practice mode: savestates load in "
	                                            "an instant. No run counts in this game." };
	inline constexpr const char* question_without{ "Start for runs\nInstant savestates stay off, so runs count." };

	enum class answer_t : std::uint8_t {
		without,      // start for runs: the default
		with,         // start with instant savestates
		unavailable,  // no dialog could be shown: start without them
	};

	// the last game ran with instant savestates.
	bool ran_with_instant( const std::string& folder );

	// a game started: leaves the mark when it has instant savestates, takes
	// it away when it hasn't. false when the folder couldn't be written.
	bool mark_instant( const std::string& folder, bool instant );

	// "with" or "without"; unavailable for anything else.
	answer_t parse_answer( const std::string& text ) noexcept;

	// what the boot step decided, and why, for its log.
	struct launch_choice_t {
		bool        m_instant{ };  // this start has instant savestates
		bool        m_asked{ };    // the question came up
		bool        m_restart{ };  // a restart's resume file decides, not the boot step
		const char* m_why{ "" };
	};

	// the boot step's decision. a restart's resume file decides for itself,
	// so a restart never asks; nor does a start after a game without them.
	// test_mode with a test answer ("with" or "without") answers in place of
	// ask, which shows the dialog.
	using ask_fn_t = answer_t ( * )( );
	launch_choice_t choose_at_boot( const std::string& folder, bool test_mode, const std::string& test_answer,
	                                ask_fn_t ask );
}
