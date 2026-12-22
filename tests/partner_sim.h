#pragma once

#include "demos/demo_robot_track.h"
#include "demos/map_io.h"
#include "recorded_partner/partner_relations.h"
#include "recorded_partner/replay.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

// the recorded partner played without the game (#1564,
// docs/partner-body-plan.md, PB10): both robots' tracks of one recording, a
// server tick at a time. the partner moves by the real rules (next_step,
// standing_tie) in a world made from the recording: whatever a robot made in it
// is there once that robot's track is past the act, and gone once it is past
// the act that ended it. the runner moves along its own track and stands only
// where a delay says so, or where it needs something of the partner's that
// isn't there yet. what the world can't say (what opened a door, a lift, a
// cube) is never blamed on the rules: such a fault isn't judged.
namespace p2sr::tests {
	// the ticks of each robot's track (blue's, orange's) from which and until
	// which its acts leave a thing there. a robot with no part in it: always.
	struct life_t {
		std::int32_t m_from[ 2 ]{ ( std::numeric_limits< std::int32_t >::min )( ), ( std::numeric_limits< std::int32_t >::min )( ) };
		std::int32_t m_until[ 2 ]{ ( std::numeric_limits< std::int32_t >::max )( ), ( std::numeric_limits< std::int32_t >::max )( ) };
	};

	// something of the other robot's a robot's track needs on its ticks from
	// m_first to m_last: there while the other's track is in [m_from, m_until).
	struct sim_need_t {
		std::int32_t                     m_first;
		std::int32_t                     m_last;
		std::int32_t                     m_from;
		std::int32_t                     m_until;
		bool                             m_judged;   // the recording says whose acts made and ended it
		bool                             m_through;  // a door's: it goes through it, not only past
		std::size_t                      m_item;     // in the demo's m_items; no_item for a touch
		const recorded_partner::touch_t* m_touch;    // of the other's ties; null for an item
		const char*                      m_what;
	};
	inline constexpr std::size_t no_item{ static_cast< std::size_t >( -1 ) };

	// one robot of a run: its demo as its partner would play it (links, body
	// and ties built), its track, and what simulate reads out of them (prepare).
	struct sim_robot_t {
		recorded_partner::replay_demo_t           m_demo;
		demos::robot_track_t                      m_track;
		std::vector< recorded_partner::untied_t > m_untied;

		std::vector< sim_need_t >                        m_needs;    // by first tick
		std::vector< life_t >                            m_bridges;  // of the demo's m_bridges
		std::vector< recorded_partner::body_entities_t > m_gate_entities;
		std::vector< std::int32_t >                      m_entities;
		std::size_t                                      m_unjudged{ };  // what its path needs that the world can't say: lifts, cubes, unseen portals
	};

	// a run: blue's half and orange's.
	struct sim_pair_t {
		sim_robot_t m_robots[ 2 ];
	};

	// reads what both robots need of each other, and how long their bridges
	// last, from their demos and the map's entities (null: every gate has both
	// robots' acts behind it, and isn't judged). once: the needs point into the
	// pair, which stays where it is from then on.
	void prepare( sim_pair_t& pair, const demos::map_io_t* io );

	// the runner stands at a tick of its track for some server ticks.
	struct sim_delay_t {
		std::int32_t m_tick;
		std::int32_t m_ticks;
	};

	enum class sim_fault_kind_t : std::uint8_t {
		stood,     // the partner stood more than stand_most ticks behind a runner who never was late
		waited,    // the runner did: the world the simulator made isn't the recording's
		deadlock,  // neither robot moved for idle_most ticks
		ended,     // the runner came to use what the partner had already ended
		late,      // the runner flew to what the partner hadn't made yet
		broke,     // the partner's next step in the air couldn't be taken, or its floor went: it falls
		bumped,    // it did against the runner: no fault, unless nobody was late
		ghosted,   // the partner went through a shut door
		left,      // the partner stands for what the runner made and has ended since
	};
	inline constexpr std::size_t  sim_fault_kinds{ 9 };
	inline constexpr std::int32_t stand_most{ 2 };
	inline constexpr std::int32_t idle_most{ 600 };

	const char* sim_fault_name( sim_fault_kind_t kind ) noexcept;

	struct sim_fault_t {
		sim_fault_kind_t m_kind;
		bool             m_judged;
		std::int32_t     m_partner;  // the robots' track ticks
		std::int32_t     m_runner;
		std::int32_t     m_ticks;  // how long it stood
		std::string      m_what;
	};

	// the partner (0 blue, 1 orange) with the other robot as the runner, late
	// by the delays (by tick), but for those that began in a flight of the partner's
	// and made that one fail; absent: the runner never moves. in order: every
	// stand that is too long without a delay, and the fault that ended the run,
	// if one did. player: a player's own demo of the chamber (its m_demo and
	// m_track, with the ground) as the runner: they play it to its end and wait for nothing.
	std::vector< sim_fault_t > simulate( const sim_pair_t& pair, int partner, const std::vector< sim_delay_t >& delays, bool absent = false, const sim_robot_t* player = nullptr );
}
