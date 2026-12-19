#pragma once

#include "cm_model.h"
#include "hud/partner_sync.h"
#include "hud/split_pills.h"
#include "timer/timer.h"

#include <cstddef>
#include <cstdint>

// the run-finished panel (#326): what it shows once a challenge mode attempt
// is finished, and the legality gate's two answers, whether the attempt is
// saved (the timer stores only one that counts) and whether the game's own
// leaderboard upload may run for it (frontend/leaderboard_guard). Portable
// and UI-free, so the tests check it directly; cm_finish_screen binds it to
// the UI. Built once per finish, never per frame.
namespace p2sr::cm {
	// why an attempt doesn't count, short, the way the panel says it after
	// "Not saved · ": "cheats were on". practice is the timer's practice( ),
	// not_legal its not_legal( ) (run mode's reason bits); the first reason
	// in run mode's order is named. null when the attempt counts.
	const char* not_counted_reason( bool practice, std::uint32_t not_legal ) noexcept;

	// what the player does so the next attempt counts, for the same reason
	// not_counted_reason names: "Turn off sv_cheats". null when it counts.
	const char* not_counted_fix( bool practice, std::uint32_t not_legal ) noexcept;

	// what the upload decision reads, from the timer and the launch.
	struct upload_check_t {
		bool          m_test_mode;  // -p2sr_test: a scripted check, never on the boards
		bool          m_timed;      // the timer has the attempt (running or finished)
		bool          m_practice;   // the timer's practice( )
		std::uint32_t m_not_legal;  // the timer's not_legal( )
	};

	// whether the game's own upload may run for the finish it is about to
	// send: only for a timed attempt that counts, outside test mode. why is
	// set to a short phrase when it may not.
	bool may_upload( const upload_check_t& check, const char*& why ) noexcept;

	// the chamber after this one (into cm_maps) in game order and the same
	// mode, across chapters; -1 after the last one or for an unknown index.
	std::int32_t next_chamber( std::int32_t index ) noexcept;

	// everything the panel is built from.
	struct finish_input_t {
		const char*                 m_map;
		std::int32_t                m_ticks;        // the final time
		std::int32_t                m_previous_pb;  // the PB before this attempt; no_time without one
		const timer::live_split_t*  m_splits;       // this attempt's splits
		std::size_t                 m_split_count;
		const timer::row_players_t* m_players;      // each split's coop players (Timer::players), as many as m_splits; null for none
		std::int32_t                m_sum_of_best;  // the chamber's, with this attempt's golds when it counts
		upload_check_t              m_check;
		bool                        m_saved;        // the timer stored the attempt
		bool                        m_guarded;      // the game's upload goes through the guard
		bool                        m_board_known;  // the boards know the chamber: m_board holds it
		board_entry_t               m_board;
		bool                        m_coop_guest;      // a coop guest: the time is the host's, and the host starts the next chamber
		std::int32_t                m_partner_waited;  // the ticks a recorded partner waited for the player in it (#974); 0 for none
		const partner_sync::log_t*  m_partner_sync;    // its meeting points and waits (#1429); null without a recorded partner
	};

	// one of the attempt's splits on the panel (#613): its time and whether
	// it set a gold, which lights it up as the panel opens.
	struct finish_split_t {
		char         m_name[ max_store_split_name ];
		char         m_split[ max_store_split_name ];  // the checkpoint's own name, which the comparison has ("Button Orange" for a row that reads "Button")
		std::int32_t m_ticks;                          // this attempt's time at it
		char         m_time[ 16 ];
		bool         m_gold;

		// against the comparison picked on the tab (compare_finish, #1211):
		// its time here and the delta to it, both "—" without one.
		char m_compare[ 16 ];
		char m_delta[ 16 ];
		bool m_compared;  // the comparison has a time here
		bool m_ahead;
		bool m_behind;

		// a coop checkpoint's players, each against the same player in the
		// comparison (#1101); neither shown for a split of no player's.
		pill_view_t m_blue;
		pill_view_t m_orange;
	};

	// a meeting point the runner got to with a recorded partner (#1429): our
	// time there against the recording runner's, as a split row, and the
	// partner's waits before it as pills in its robot's colour ("Portal 0.40").
	// shortcut: at most max_meeting_waits pills a row, the rest only count in
	// the Recorded partner waited note; more if a chamber ever needs them.
	inline constexpr std::size_t max_meeting_waits{ 3 };
	struct finish_meeting_t {
		char m_name[ 24 ];
		char m_time[ 16 ];
		char m_recording[ 16 ];  // "—" without the recording runner's time there
		char m_delta[ 16 ];
		bool m_compared;
		bool m_ahead;
		bool m_behind;
		char m_waits[ max_meeting_waits ][ 24 ];
		bool m_has_wait[ max_meeting_waits ];
	};

	// the splits the panel lists at most; a chamber has a handful.
	inline constexpr std::size_t max_finish_splits{ 16 };

	// the panel, as RML binds it.
	struct finish_view_t {
		std::int32_t     m_index;          // into cm_maps; -1 for a map the browser doesn't list
		char             m_eyebrow[ 48 ];  // "Chamber 02 · Chapter 1"
		char             m_name[ 48 ];
		std::int32_t     m_ticks;        // the final time
		char             m_time[ 16 ];   // "9.42"
		std::int32_t     m_previous_pb;  // comparison while the store is catching up
		char             m_delta[ 16 ];  // Gap to PB, to the PB before it: "-0.14", "—" without one
		bool             m_has_delta;
		bool             m_behind;             // slower than the PB
		bool             m_new_pb;             // counts and beat the PB, or the first finish
		char             m_pb_label[ 16 ];     // "Previous PB" for a new PB, else "PB": the one that still stands
		char             m_pb[ 16 ];           // the PB before it, "—" without one
		char             m_golds[ 48 ];        // "2 new golds · 3 splits", "No golds saved · 3 splits", "No splits"
		char             m_sum_of_best[ 16 ];  // "—" when unknown, and in practice
		bool             m_golds_shown;        // not a practice attempt: the gold count and the sum of best show (#1111)
		finish_split_t   m_splits[ max_finish_splits ];
		std::size_t      m_split_count;
		char             m_rank[ 16 ];          // "#142", "—" while the boards don't know it
		char             m_world_record[ 16 ];  // "—" while the boards don't know it
		bool             m_board_known;         // the WR and the rank are the boards' (else they're dashes)
		char             m_gap_label[ 32 ];     // the Splits tab's footer: "Gap to WR", for the comparison picked there
		char             m_gap[ 16 ];           // the final time against the comparison's: "+0.65", "—" without one
		bool             m_has_gap;
		bool             m_gap_behind;  // slower than the comparison
		bool             m_saved;
		char             m_status[ 96 ];  // "Saved", "Not saved · cheats were on"
		char             m_fix[ 96 ];     // what makes the next one count: "Turn off sv_cheats"; empty when saved
		char             m_boards[ 96 ];  // what happens with the boards
		bool             m_boards_problem;
		std::int32_t     m_next;              // the next chamber; -1 for none
		char             m_next_name[ 48 ];   // its name; empty for none
		char             m_next_label[ 64 ];  // its button: "Next: Smooth Jazz", "Next chamber" for none
		bool             m_coop_guest;
		char             m_partner_wait[ 16 ];  // the recorded partner's time waited: "12.00"
		bool             m_partner_waited;      // it waited: the row shows
		finish_meeting_t m_meetings[ partner_sync::max_meetings ];
		std::size_t      m_meeting_count;
		bool             m_partner_orange;  // the partner played orange: its pills are
	};

	void build_finish( const finish_input_t& input, finish_view_t& view );

	// the Splits tab's meeting points with a recorded partner (#1429), from
	// its log: each against the recording runner's time there, and the
	// partner's waits before it.
	void partner_meetings( const partner_sync::log_t& log, finish_view_t& view ) noexcept;

	// the Splits tab against a comparison (#1211): each split's time in it,
	// matched by name, and the split's delta to it, coloured as the timer's
	// are, and the footer's gap from the final time to the comparison's.
	// splits and final_ticks are timer::build_comparison's
	// (Timer::comparison_splits); a split it lacks or has no time for shows
	// display::missing_text, as on the HUD.
	void compare_finish( timer::comparison_t comparison, const split_t* splits, std::size_t count, std::int32_t final_ticks, finish_view_t& view ) noexcept;
}
