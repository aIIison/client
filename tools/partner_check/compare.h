#pragma once

#include "demo_files/demo_robot_track.h"

#include <cstdint>
#include <string>
#include <vector>

// a recorded partner in a session's demo against its run: where it was off the run's place, where it crouched in the
// air and the run didn't, and what was pressed and held otherwise.
namespace p2sr::partner_check {
	// how far from every place of its run the partner has to be to count as off it, in units: a player's width. a
	// crouch in the air moves the feet by half of that.
	inline constexpr float off_units{ 32.0f };

	// a button going down and up, or an object picked up and let go.
	struct change_t {
		std::int32_t m_tick;      // the server's
		std::string  m_name;      // its targetname, or its class
		vector_t     m_position;  // where a button is; zero for an object
		bool         m_down;
	};

	struct session_t {
		demos::robot_track_t    m_partner;
		std::vector< change_t > m_partner_changes;
		std::vector< change_t > m_player_changes;
	};

	struct run_t {
		demos::robot_track_t    m_partner;
		std::vector< change_t > m_partner_changes;
	};

	enum class kind_t : std::uint8_t {
		off,      // away from every place of its run
		crouch,   // crouched in the air where its run wasn't
		missing,  // its run pressed or took something, and the partner didn't
		extra,    // the partner did, and its run didn't
	};

	struct difference_t {
		kind_t       m_kind;
		std::int32_t m_first;  // the session's ticks; -1 for one of the run only
		std::int32_t m_last;
		std::int32_t m_run_tick;
		float        m_off;   // the furthest, for off
		std::string  m_text;  // for missing and extra
	};

	// the run's tick of each of the partner's moments in the session: the place of its run nearest to it, looked for
	// from the one before on, so that a wait stays where it is.
	std::vector< std::int32_t > follow( const demos::robot_track_t& session, const demos::robot_track_t& run );

	std::vector< difference_t > compare( const session_t& session, const run_t& run );
}
