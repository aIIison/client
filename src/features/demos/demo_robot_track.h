#pragma once

#include "demo_presses.h"
#include "demo_usercmds.h"
#include "robot.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// one robot's path through a coop demo (#1418, docs/recorded-partner-plan.md,
// RP2): where it was, where it looked and whether it crouched on each of the
// run's ticks, the portals it fired and the buttons it pressed. a robot's
// own demo, or either robot of a Solo Co-op (split-screen) demo, has its
// commands and its exact view; the other robot of an online demo has only
// what the server sent about it (its entity updates), with gaps where it was
// out of the recording player's view. docs/re/demo_playback.md ("Both robots
// from one demo") has what each holds. read on a loader thread, never per
// frame.
namespace p2sr::demos {
	// where a track's moments come from.
	enum class track_source_t : std::uint8_t {
		none,
		own,           // the recording player's view (the packets' first command info)
		split_screen,  // the second split-screen player's view (the packets' second command info)
		entities,      // the other player's entity updates: lower precision, with gaps
	};

	struct track_moment_t {
		// the run's tick: the server's. a view's moment is on the tick after
		// its player's last command before the packet (demo_moment_t::
		// m_command_tick), an entity's on its packet's server tick.
		std::int32_t m_tick;
		vector_t     m_position;  // the feet
		vector_t     m_angles;    // pitch, yaw, roll; roll is 0 from entities
		bool         m_ducked;
		bool         m_trip{ };   // came here through a portal (recorded_partner::mark_trips)
		vector_t     m_entry{ };  // then where into it, and out of the other
		vector_t     m_exit{ };
	};

	// the robot unseen: from the last tick it was seen on to the tick it was
	// seen again (-1 when it never was again). a track's moments don't say
	// where it was in between.
	struct track_gap_t {
		std::int32_t m_from;
		std::int32_t m_to;
	};

	// a portal the robot fired going up or down.
	struct track_portal_t {
		std::int32_t m_tick;  // the server's
		std::int32_t m_portal;
		bool         m_placed;    // false for gone
		vector_t     m_position;  // zero when not sent
		vector_t     m_angles;    // its facing; zero when not sent
	};

	// what the robot stands on from a tick on (#1496): its m_hGroundEntity,
	// an entity index (the other robot's is 1 or 2), 0 for the world and a
	// portal's own copy of the world round it (CPSCollisionEntity), -1 for
	// nothing.
	struct track_ground_t {
		std::int32_t m_tick;  // the server's
		std::int32_t m_entity;
	};

	// what an entity the robot stood on hangs on (its moveparent), and that one
	// in turn: a plate is a brush of its own on the moving part that lifts it.
	struct track_parent_t {
		std::int32_t m_entity;
		std::int32_t m_parent;
	};

	struct robot_track_t {
		robot_t                       m_robot{ robot_t::none };
		track_source_t                m_source{ track_source_t::none };
		std::vector< demo_usercmd_t > m_commands;  // its own commands; empty from entities
		std::vector< track_moment_t > m_moments;   // by tick
		std::vector< track_gap_t >    m_gaps;      // by tick; only from entities
		std::vector< track_portal_t > m_portals;   // by tick
		std::vector< press_change_t > m_presses;   // by tick: the buttons it went nearest to as they went down, and up again
		std::vector< track_ground_t > m_grounds;   // by tick: each change of what it stands on, while in view
		std::vector< track_parent_t > m_parents;   // of what it stood on
		std::vector< track_ground_t > m_funnels;   // by tick: each change of the funnel it rides (m_hTractorBeam, a trigger), while in view (#1499)
		std::vector< std::int32_t >   m_trips;     // the ticks its m_iEntityPortalledNetworkMessageCount went up: a portal trip (#1499)
		std::vector< std::int32_t >   m_deaths;    // the ticks its m_lifeState left alive
	};

	// what a track's robot stood on at a tick: -1 for nothing, or before
	// the first known.
	std::int32_t ground_at( const robot_track_t& track, std::int32_t tick ) noexcept;
	// the entity is the other, or hangs on it.
	bool hangs_on( const robot_track_t& track, std::int32_t entity, std::int32_t other ) noexcept;
	// and the funnel's trigger it rode then: -1 for none.
	std::int32_t funnel_at( const robot_track_t& track, std::int32_t tick ) noexcept;

	// a robot's track from its own demo goes on with what another demo of
	// the same run saw of it after its last moment (#1496): an own demo can
	// stop before the run's end. its moments, gaps, portals, presses,
	// grounds, funnels, trips and deaths from then on are added.
	void continue_track( robot_track_t& track, const robot_track_t& seen );

	// a guest's own demo has its ground once a packet, every 3 or 4 ticks; the
	// host's demo of the same run has it every tick. the track takes that one,
	// and keeps its own while the host didn't see it and after its last tick.
	void take_grounds( robot_track_t& track, const robot_track_t& host );

	// who recorded a demo: the robot of its player (none for single player)
	// and whether both robots played on that one game (Solo Co-op: the
	// second player's commands are in it too).
	struct recording_t {
		robot_t m_robot{ robot_t::none };
		bool    m_split_screen{ };
	};

	// reads the whole demo: never per frame.
	recording_t recording_robot( const std::uint8_t* bytes, std::size_t size );

	// a coop demo's track of one robot. false for a single player demo, a
	// robot it has nothing of, or one whose packets can't be read to the end
	// (track then holds what was read).
	bool read_robot_track( const std::uint8_t* bytes, std::size_t size, robot_t robot, robot_track_t& track );
	bool read_robot_track_file( const std::string& path, robot_t robot, robot_track_t& track );
}
