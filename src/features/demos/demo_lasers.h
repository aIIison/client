#pragma once

#include "demo_entities.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// a run's laser strikes (#1529, docs/re/lasers.md): a laser (CPortalLaser,
// env_portal_laser and the beam a reflection cube sends on) traces its beam
// only when its StrikeThink runs, every portal_laser_normal_update (0.05 s,
// 3 ticks), so what its beam burns or reflects off happens on those ticks.
// its beam's end (m_vEndPoint, networked) moves only on them: a packet that
// moved it is one of the laser's thinks. read from a demo's entity updates,
// on a loader thread, never per frame.
namespace p2sr::demos {
	struct laser_strike_t {
		std::int32_t m_tick;        // the server's tick of the packet
		std::int32_t m_entity;      // the laser's index
		vector_t     m_end;         // its beam's end then
		char         m_name[ 96 ];  // its targetname; empty for none
	};

	// a demo's strikes, by tick: only those of a packet one tick after the
	// one before, which is the think's own tick (a guest's packets come 3 to
	// 5 ticks apart and may show a think late). false when the demo's
	// entities can't be read to the end (out then holds those read before).
	bool read_laser_strikes( const std::uint8_t* bytes, std::size_t size, std::vector< laser_strike_t >& out );
}
