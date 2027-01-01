#pragma once

#include "partner_relations.h"

#include <cstdint>
#include <vector>

// the runner's touches of the partner's things in a recording, for build_relations:
// fill a scan with the run, then call find_touches. the loader thread's.
namespace p2sr::recorded_partner {
	// the run of one side, as the scan reads it.
	struct touch_scan_t {
		const replay_demo_t&        m_demo;
		const demos::robot_track_t& m_runner;
		const demos::robot_track_t& m_partner;
		std::int32_t                m_own;               // the partner's player, 1 or 2
		std::vector< bool >         m_runner_stands{ };  // as the demo's m_on_ground, the runner's
		std::vector< touch_t >      m_touches{ };
	};

	// fills m_touches, in the order of the plan's table: portals, bridges and funnels,
	// stands on the partner, hits, gates (with the map's entities), objects.
	void find_touches( touch_scan_t& scan, const demos::map_io_t* io );

	// the stretches in which one of the two pushed itself along the other's side, faster than a walk: touches of the
	// partner's body, but none of m_touches, as nothing of it has to stay where it is.
	std::vector< touch_t > side_by_side( const touch_scan_t& scan );

	// the last tick before a bridge was made at which the runner was in the air where it came: a late one would have it in
	// their way. -1 when they weren't there from a tick on.
	std::int32_t last_in_place( const touch_scan_t& scan, const touch_t& touch, std::int32_t from ) noexcept;

	// two touches are of one thing: a body's while it stays where it was,
	// an object's in one hold or drop.
	bool same_thing( const touch_t& one, const touch_t& other ) noexcept;
}
