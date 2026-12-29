#pragma once

#include "fullgame/run_history.h"
#include "game_state.h"
#include "run_id.h"
#include "stamp_format.h"
#include "stamp_messages.h"
#include "told_runs.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// a demo's messages about the fullgame run it is of (0x70 to 0x7f): its rules, its visits, where it is and whose it is,
// built and read back. docs/verification.md, "Fullgame runs", says what each means.
namespace p2sr::demos::stamp {
	// fullgame::rules_text( ).
	MessageWriter run_rules( const run_id_t& id, const std::string& rules ) noexcept;

	// the visits from the one at index first on, as many messages as they need. each one says which numbers it has and how
	// many visits there are, so a missing one shows.
	std::vector< MessageWriter > run_visits( const run_id_t& id, const fullgame::run_history_t& history,
	                                         std::size_t first );

	// where the run is, after how many visits and at which time; map: the level it is in, why: what ended it.
	struct run_place_t {
		run_state_t   m_state{ };
		std::uint32_t m_visits{ };
		std::int32_t  m_ticks{ };
		const char*   m_map{ "" };
		const char*   m_why{ "" };
	};

	MessageWriter run_state( const run_id_t& id, const run_place_t& place ) noexcept;

	// what this side knows of the run's id on the other one. only both players' demos together show that it is the same.
	enum class pairing_t : std::uint8_t {
		alone,     // there is no partner: single player, or both robots on this computer
		sent,      // the host's: it sent the run and its id, which says nothing of their arrival
		not_sent,  // the host's: no client of a partner's was sent the run
		received,  // the guest's: the id is the host's
		own_id,    // the guest's: no id of the host's came, so the run has one of this client's
		no_run,    // the guest's: no run of the host's came
	};

	// whose recording it is.
	struct run_side_t {
		coop_role_t m_role{ coop_role_t::none };
		pairing_t   m_pairing{ pairing_t::alone };
		run_id_t    m_earlier_id{ };  // the guest's own, until the host's came; zeros: none

		bool operator==( const run_side_t& other ) const noexcept;
	};

	MessageWriter run_side( const run_id_t& id, const run_side_t& side ) noexcept;

	// one of these messages, after its type byte, as an entry; false for another type, or one that doesn't read.
	bool run_entry( std::uint8_t type, message_reader_t& reader, entry_t& entry );

	// what it says, added to the runs a demo tells of.
	void tell_run( std::uint8_t type, message_reader_t reader, std::vector< told_run_t >& runs );

	// a line for each run a demo tells of: whether it has every visit, and whether they add up to its time.
	std::vector< std::string > run_lines( const report_t& report );
}
