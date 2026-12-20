#pragma once

#include "demos/demo_positions.h"
#include "demos/demo_robot_track.h"
#include "meetings/meetings.h"
#include "robot.h"

#include <cstdint>
#include <vector>

// the partner's clock (#1497, docs/recorded-partner-plan.md, "The partner's
// clock"): the partner plays its track on its recorded time and stops only
// at a link (partner_links.h) that our game hasn't made yet. the track's
// meeting points, which give the join links, are worked out here once, on
// the loader thread; Replay (replay.h) plays the track and keeps one
// link_state_t per link.
namespace p2sr::recorded_partner {
	// a meeting point on the partner's track: its boxes for each robot, the
	// input that says it was met in our game, and the run's ticks of the
	// partner's arrival there and of the meeting. a track that ends before
	// its exit box stands at m_place in it from its last command.
	struct track_meeting_t {
		char             m_name[ 64 ];
		meetings::kind_t m_kind;
		meetings::box_t  m_box;         // the partner's
		meetings::box_t  m_runner_box;  // the runner's
		char             m_target[ 96 ];
		char             m_input[ 48 ];
		std::int32_t     m_arrive;
		std::int32_t     m_meet;
		std::int32_t     m_runner_meet;    // the runner's arrival plus the delay; -1 unknown
		std::int32_t     m_runner_arrive;  // the runner's arrival in their box (#1429); -1 unknown
		bool             m_placed;         // stands at m_place, not on its path
		vector_t         m_place;
	};

	// one link of the track in our game (Replay, per server tick): when its
	// live check first passed (an event's tick; -1 not passing), whether it
	// is free (kept once it is), the server ticks the partner stood at it,
	// a committed link that wasn't free at its use, and a portal hold's
	// trips of the runner through the pair so far.
	struct link_state_t {
		std::int32_t m_since{ -1 };
		bool         m_free{ };
		std::int32_t m_blocked{ };
		bool         m_missed{ };
		std::int32_t m_trips{ };
	};

	// the robot a box counts for, in the meetings' terms.
	meetings::robot_t meetings_robot( robot_t robot ) noexcept;

	// a standing player's box at feet meets the meeting's box.
	bool in_box( const meetings::box_t& box, const vector_t& feet ) noexcept;

	// the place nearest to from where a player standing in box is in it.
	vector_t inside( const meetings::box_t& box, const vector_t& from ) noexcept;

	// the meetings of a track, by arrival: each airlock, team door, hub door
	// and exit with a met input. m_arrive is the first tick of the stay in
	// its box that the meeting was in, m_meet the first tick both robots
	// were in their boxes (other: the runner's moments), plus the meeting's
	// delay; without the runner there, the partner's arrival. m_runner_meet
	// is when it would have been met had the runner come in last. an exit the
	// track never reaches is stood in from the last command on (m_placed).
	// meetings the track never reached are left out.
	void track_meetings( const meetings::meetings_t& meetings, robot_t partner, const std::vector< demos::demo_moment_t >& moments,
	                     const std::vector< demos::track_moment_t >& other, std::int32_t run_start, std::int32_t last_command,
	                     std::vector< track_meeting_t >& out );
}
