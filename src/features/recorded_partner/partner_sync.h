#pragma once

#include <cstddef>
#include <cstdint>

// the recorded partner's sync with the runner (#1429, docs/recorded_partner.md,
// "What the player sees"): the lines the partner says in the chat about its
// waits and falls, and a log that keeps the level's waits, from the events
// RecordedPartner sends, for the run-finished panel (challenge_mode/cm_finish.h).
// Portable and UI-free, so the tests check it directly. Nothing allocates.
namespace p2sr::partner_sync {
	// what a link's wait was for (recorded_partner's link_kind_t and side).
	enum class wait_t : std::uint8_t {
		portal,
		door,
		fizzler,
		press,
		object,
		contact,       // the runner in place for a stand or a bump
		come_through,  // the runner through what the partner holds open
		pass,          // the runner at what the partner opens for a moment
		bridge,
		funnel,
		gel,
		way,      // the runner out of the partner's way
		blocked,  // a bridge out of its way
		floor,    // something to stand on
		jump,     // the runner on their flight, as far as the run's
	};

	// what the partner says in the chat as it waits: "Waiting for your portals".
	const char* waits_line( wait_t wait ) noexcept;
	// and once it fell for what was missing; null for what it never falls for.
	const char* fell_line( wait_t wait ) noexcept;
	// as a finish row's pill: "Portal", "Door".
	const char* wait_name( wait_t wait ) noexcept;

	// a wait shorter than this isn't said or listed (the plan's 0.10 s).
	inline constexpr std::int32_t min_wait_ticks{ 6 };

	// which lines the partner said in the wait it is in: each comes once.
	class Lines {
	public:
		// a new level, or a savestate's: what was said is over.
		void clear( ) noexcept {
			m_said = 0;
		}

		// the partner waits at this server tick. one that went on for less than
		// min_wait_ticks since is still in the same wait.
		void waits( std::int32_t tick ) noexcept;

		// what it says about wait (fell: that it fell for it) in the chat,
		// "<runner>: <line>", into text; false when it was said or has no line.
		bool say( const char* runner, wait_t wait, bool fell, char* text, std::size_t size ) noexcept;

	private:
		std::uint32_t m_said{ };  // a bit per line, the falls' from 16 on
		std::int32_t  m_waited_at{ };
	};

	enum class kind_t : std::uint8_t {
		level,   // the level starts: the log starts over
		waited,  // a wait on m_wait of m_ticks ended at our run's time m_reference
		rewind,  // a savestate took our run back to m_ticks: what came after goes
	};

	struct event_t {
		kind_t       m_kind;
		std::int32_t m_ticks{ };
		std::int32_t m_reference{ };
		wait_t       m_wait{ };
	};

	// the level's waits, for the run-finished panel. shortcut: its first
	// max_waits, the rest only count in the Recorded partner waited note;
	// more if a chamber ever needs them.
	inline constexpr std::size_t max_waits{ 16 };

	struct wait_row_t {
		wait_t       m_wait;
		std::int32_t m_ticks;
		std::int32_t m_at;  // our run's time it ended
	};

	struct log_t {
		wait_row_t  m_waits[ max_waits ]{ };
		std::size_t m_wait_count{ };
	};

	// the log after event: a level starts it over, a wait under
	// min_wait_ticks is left out, a rewind drops what came after.
	void record( log_t& log, const event_t& event ) noexcept;
}
