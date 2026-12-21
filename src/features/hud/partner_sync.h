#pragma once

#include "meetings/meetings.h"

#include <cstddef>
#include <cstdint>

// the recorded partner's sync with the runner (#1429, docs/recorded-partner-plan.md,
// "What the runner sees"): RecordedPartner says what happens as events; the
// HUD element (partner_sync_hud.h) shows them, and a log keeps the level's
// meeting points and waits for the run-finished panel (cm/cm_finish.h).
// Portable and UI-free, so the tests check it directly. Nothing allocates.
namespace p2sr::partner_sync {
	// what a link's wait was for (recorded_partner's link_kind_t and side).
	enum class wait_t : std::uint8_t {
		portal,
		door,
		fizzler,
		press,
		object,
		join,          // the runner at the meeting point
		contact,       // the runner in place for a stand or a bump
		come_through,  // the runner through what the partner holds open
		pass,          // the runner at what the partner opens for a moment
		bridge,
		funnel,
		gel,
		way,      // the runner out of the partner's way
		blocked,  // a bridge out of its way
		floor,    // something to stand on
	};

	// the wait as the cue and the status line say it, after "Partner
	// waiting": "for your portal", "for the door", "for you to come through".
	const char* waits_for( wait_t wait ) noexcept;
	// what the partner's body stands for, as the whole cue: "You are in the
	// partner's way". null for a wait it never stands for.
	const char* stands_for( wait_t wait ) noexcept;
	// the same for the pill of a wait that ended, after "Waited 0.40": only
	// the hold reads otherwise ("to let you through").
	const char* waited_for( wait_t wait ) noexcept;
	// as a finish row's pill: "Portal", "Door".
	const char* wait_name( wait_t wait ) noexcept;

	// a wait shorter than this isn't shown (the plan's 0.10 s).
	inline constexpr std::int32_t min_wait_ticks{ 6 };

	// a meeting point as the runner reads it: its kind's name ("Airlock",
	// "Exit"), numbered by its place among the track's of that kind when it
	// has more than one ("Airlock 2").
	void meeting_label( meetings::kind_t kind, std::size_t number, std::size_t of, char* buffer, std::size_t size ) noexcept;

	enum class kind_t : std::uint8_t {
		level,      // the level starts: what was shown goes; m_orange the partner's robot
		meeting,    // the runner got to meeting point m_index: m_name, our run's time m_ticks, the recording runner's m_reference (no_time unknown)
		arriving,   // the runner is at a meeting point first: m_ticks until the partner gets there, -1 when it can't say; m_index -1: no longer
		waiting,    // the partner has waited on m_wait a while; m_index -1: no longer
		missed,     // a committed link of m_wait wasn't there when the partner used it: it didn't wait
		waited,     // a wait on m_wait of m_ticks ended at our run's time m_reference
		caught_up,  // the partner caught up at the next meeting point
		rewind,     // a savestate took our run back to m_ticks: what came after goes
	};

	struct event_t {
		kind_t       m_kind;
		std::int32_t m_index{ };
		const char*  m_name{ };
		std::int32_t m_ticks{ };
		std::int32_t m_reference{ };
		wait_t       m_wait{ };
		bool         m_orange{ };
		bool         m_stand{ };  // a wait of the partner's body: the cue is stands_for
	};

	// the level's meeting points and waits, for the run-finished panel.
	inline constexpr std::size_t max_meetings{ 8 };
	inline constexpr std::size_t max_waits{ 16 };

	struct meeting_row_t {
		std::int32_t m_index;
		char         m_name[ 24 ];
		std::int32_t m_ticks;
		std::int32_t m_reference;
	};

	struct wait_row_t {
		wait_t       m_wait;
		std::int32_t m_ticks;
		std::int32_t m_at;  // our run's time it ended
	};

	struct log_t {
		bool          m_orange{ };  // the partner plays orange
		meeting_row_t m_meetings[ max_meetings ]{ };
		std::size_t   m_meeting_count{ };
		wait_row_t    m_waits[ max_waits ]{ };
		std::size_t   m_wait_count{ };
	};

	// the log after event: a level starts it over, a meeting point drops
	// those from its index on before it is added (a savestate's retry), a
	// wait under min_wait_ticks is left out, a rewind drops what came after.
	void record( log_t& log, const event_t& event ) noexcept;
}
