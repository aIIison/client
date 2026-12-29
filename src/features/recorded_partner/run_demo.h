#pragma once

#include "carried_objects.h"
#include "demo_files/demo_carried.h"
#include "demo_files/demo_carriers.h"
#include "demo_files/demo_gates.h"
#include "demo_files/demo_lag.h"
#include "demo_files/demo_lasers.h"
#include "demo_files/demo_positions.h"
#include "demo_files/demo_presses.h"
#include "demo_files/demo_runner.h"
#include "demo_files/demo_signals.h"
#include "demo_files/demo_usercmds.h"
#include "demos/demo_values.h"
#include "outcomes.h"
#include "partner_body.h"
#include "partner_links.h"
#include "partner_relations.h"
#include "player_uses.h"
#include "robot.h"
#include "run_path.h"
#include "way_ground.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// what a Replay plays, read from a run's demo: read_replay takes it from the demo's bytes, the share
// functions add what the other robot's demo of the same run saw.
namespace p2sr::recorded_partner {
	// -- pings, countdowns and taunts --

	// a signal of the run as the console line the player plays it with.
	struct partner_signal_t {
		std::int32_t m_tick;  // the run's server tick
		std::string  m_command;
	};

	// how far behind its tick a signal still plays (after a jump it doesn't).
	inline constexpr std::int32_t signal_late_ticks{ 3 };

	// how far a ping without a place looks for one, in units.
	inline constexpr float point_reach{ 8192.0f };

	// the console line for one of the demo's signals, sent as the split-screen player slot (0, 1), as the game's own
	// menus send them (docs/re/coop.md). false for a signal the game wouldn't take. a ping whose place the demo doesn't
	// have finds it along angles from the player's eye, with a VScript trace.
	bool signal_command( const demos::demo_signal_t& signal, std::int32_t slot, const vector_t& angles,
	                     std::string& command );

	// the first signal at or after a tick; signals in tick order.
	std::size_t first_signal( const std::vector< partner_signal_t >& signals, std::int32_t tick ) noexcept;

	// -- the demo of one player --

	// the largest demo read: hours of coop.
	inline constexpr std::size_t max_demo_bytes{ 256u * 1024u * 1024u };

	struct replay_demo_t {
		// the player: its commands and places on the run's clock, and its state in each packet.
		std::vector< demos::demo_usercmd_t > m_commands;
		std::vector< demos::demo_moment_t >  m_moments;
		std::vector< partner_signal_t >      m_signals;

		// the objects: what it let go of, what fell, where every cube and ball went (falls_from), what it held.
		std::vector< partner_drop_t >        m_drops;
		std::vector< partner_fall_t >        m_falls;
		std::vector< demos::object_place_t > m_objects;
		std::vector< partner_held_t >        m_held;

		// the buttons' changes it saw, and a guest's from the host's demo (take_presses): those, and what the
		// host saw this robot pick up.
		std::vector< demos::press_change_t > m_presses;
		std::vector< demos::press_change_t > m_host_presses;
		std::vector< demos::taken_t >        m_host_taken;

		// what its player did to the world, the ticks its robot died on (its own track's), and what the other
		// robot picked up.
		std::vector< partner_outcome_t > m_outcomes;
		std::vector< std::int32_t >      m_deaths;
		std::vector< demos::taken_t >    m_taken;

		std::vector< demos::runner_state_t > m_runner_states;  // the recording player's, in each packet

		// the run's gates on the server's clock, from both demos once the other's is shared.
		std::vector< demos::gate_change_t > m_gate_changes;
		std::vector< demos::gate_t >        m_gates;

		// both robots' bridges and funnels, by tick, and the bridges' boxes, each demo's by tick.
		std::vector< demos::carrier_use_t > m_carriers;
		std::vector< demos::bridge_box_t >  m_bridges;

		// both demos' lasers' strikes; once loaded, those on what it held (strikes_on_held).
		std::vector< demos::laser_strike_t > m_strikes;

		std::vector< link_t >       m_links;        // by block tick (build_links, partner_links.h)
		std::vector< press_span_t > m_press_spans;  // of each group by m_second, then m_first (build_links)

		// for each tick from 0 to its last moment (build_body): on the ground or at rest off it, in a funnel or a
		// portal's hole, so it can wait there; and of those, at rest.
		std::vector< bool > m_on_ground;
		std::vector< bool > m_rests;

		// off the ground, by tick, what its path needs of the world, by first tick, and the ticks before its
		// shots and uses, where it aims from (build_body).
		std::vector< flight_t >     m_flights;
		std::vector< body_item_t >  m_items;
		std::vector< std::int32_t > m_acts;

		std::vector< tie_t > m_ties;  // by block tick (build_relations, partner_relations.h)
		std::vector< use_t > m_uses;  // by the runner's first tick of it (find_uses, player_uses.h)

		// where the run's runner was, and the ticks they died on; none without their track.
		std::vector< demos::track_moment_t > m_runner_moments;
		std::vector< std::int32_t >          m_runner_deaths;

		way_ground_t m_ways;  // the ground both robots used (build_ways), for a partner that may go back

		// the run's start: its timer's, when the demo has it.
		std::int32_t m_run_start{ -1 };
		std::int32_t m_timer_start{ -1 };  // the run's timer's own start; -1 when the demo hasn't it
		std::int32_t m_timer_seen{ -1 };   // the last packet's tick that had the timer
		std::int32_t m_last_server{ -1 };  // the server's tick of its last packet
		bool         m_shared_timer{ };    // its timer's start is the other robot's demo's

		// how late the server ran its commands (-1: no packet tells), and a guest's packets
		// (demos::ran_tick); none for a host's.
		std::int32_t                        m_lag{ -1 };
		std::vector< demos::server_tick_t > m_packets;

		// who and where, from its header; the robot is the recording player's in coop.
		robot_t m_robot{ robot_t::none };
		char    m_runner[ 64 ]{ };
		char    m_map[ max_map_name ]{ };
	};

	// reads a demo's bytes for the split-screen player slot (its signals are sent as that player). false when it has
	// no commands, positions or server ticks. the run starts where its timer did, else final_ticks (the run's time, 0
	// when it isn't known) before its end, else at the demo's first packet.
	bool read_replay( const std::uint8_t* data, std::size_t size, std::int32_t slot, std::int32_t final_ticks,
	                  replay_demo_t& demo );

	// -- the other robot's demo of the run --

	// how far apart the last commands (or packets) of two demos of one coop
	// run are at most, in ticks: a second.
	inline constexpr std::int32_t same_run_ticks{ 60 };

	// two demos' last commands (on their server clocks, -1 without any) are of
	// one run.
	bool same_run( std::int32_t last_command, std::int32_t other_last_command ) noexcept;

	// a guest's demo can miss that the timer was stopped and started again, so it takes the other robot's timer start
	// when that one had the timer later (other_seen) and is of the same run (other_last, its last packet). false, and
	// the demo as it was, otherwise.
	bool take_timer( std::int32_t other_start, std::int32_t other_seen, std::int32_t other_last,
	                 replay_demo_t& demo ) noexcept;

	// the same from the other demo's bytes.
	bool share_timer( const std::uint8_t* other, std::size_t size, replay_demo_t& demo );

	// the other robot's demo adds what it saw to the gates: what its view had and this one's didn't, its
	// robot's bridges and funnels, and its lasers' strikes (a host's packets come every tick, a guest's don't).
	// false, and the gates as they were, for a demo of another run or one whose entities can't be read.
	bool share_gates( const std::uint8_t* other, std::size_t size, replay_demo_t& demo );

	// -- all of it --

	// the files of a run: the player's demo, the other robot's of the same run (empty: none), and the game's root,
	// whose map tells what its entities link (empty: without). and the run's time, 0 when it isn't known.
	struct run_files_t {
		std::string  m_path;
		std::string  m_other;
		std::string  m_game_root;
		std::int32_t m_ticks{ };
		bool         m_ways{ };  // find the ground to walk back over too (way_ground.h)
	};

	// reads them for the split-screen player slot; false when the player's demo can't be read. name is what its console
	// lines start with. it takes a while: for a thread of its own.
	bool read_run_demo( const run_files_t& files, std::int32_t slot, const char* name, replay_demo_t& demo );

	// -- on the ground --

	// a robot going no faster than this, in units a second, stands.
	inline constexpr float standing_speed{ 4.0f };

	// a moment of the partner's (an index into m_moments) is on the ground, as its demo says (m_on_ground).
	// one without its robot's track goes by the motion, which can't tell the top of a jump from the ground:
	// up or down no faster than standing_speed, or a fall that ends there.
	bool grounded( const replay_demo_t& demo, std::size_t index ) noexcept;

	// the last moment on the ground from earliest to latest, or latest; -1
	// when latest is before earliest.
	std::int32_t standing_tick( const replay_demo_t& demo, std::int32_t earliest, std::int32_t latest ) noexcept;
}
