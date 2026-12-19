#pragma once

#include "demos/demo_gates.h"
#include "demos/demo_positions.h"
#include "demos/demo_robot_track.h"
#include "demos/map_io.h"
#include "meetings/meetings.h"
#include "robot.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// the partner's clock (#1425, docs/recorded-partner-plan.md, "The partner's
// clock"): the partner plays its track on its recorded time from an anchor,
// (anchor_run, anchor_server). it waits only at the map's meeting points
// (meetings/) and at the dependencies its recording proves (D1 to D4), and
// when a meeting point is met in our game the anchor becomes that meeting,
// so lateness never carries past it. what a track's meetings and
// dependencies are is worked out here once, on the loader thread; Replay
// (replay.h) plays them.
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

	// what a dependency waits for (docs/recorded-partner-plan.md, "Between
	// meeting points").
	enum class dependency_kind_t : std::uint8_t {
		portal,  // D1: a portal of the runner's it goes through
		door,    // D2: a door, fizzler or mover the runner opened
		press,   // D3: the runner's half of a both-robots press
		object,  // D4: an object the runner brings it
	};

	// a dependency on the run's clock: the partner waits at m_tick until
	// m_gate opens in our game (a portal placed near the run's, a mover
	// started), m_target gets m_input (a door's chain, a both-press's logic)
	// or our object comes within match_reach of m_gate's place (D4).
	struct dependency_t {
		dependency_kind_t m_kind;
		std::int32_t      m_tick;
		demos::gate_t     m_gate;
		char              m_target[ 96 ];
		char              m_input[ 48 ];
		float             m_window;  // D3: seconds the runner's half lasts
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

	// D2's door: gate, opened in the run, gets an opening input (opens) in
	// map from a chain that starts at a button the runner pressed before it
	// opened (runner_presses, the runner's robot track's). its target and
	// input fill target and input; false when no such chain.
	bool runner_opened( const demos::map_io_t& io, const demos::gate_t& gate, const std::vector< demos::press_change_t >& runner_presses, char* target,
	                    std::size_t target_size, char* input, std::size_t input_size );
}
