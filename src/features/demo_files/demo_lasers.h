#pragma once

#include "demo_entities.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// a run's laser strikes (docs/re/lasers.md): a laser traces its beam only when
// it thinks, every 3 ticks, so what it burns or reflects off happens on those.
// its beam's end moves only on them: a packet that moved it is one of the
// laser's thinks. read on a loader thread, never per frame.
namespace p2sr::demos {
	// of a CPortalLaser: an env_portal_laser, or the beam a reflection cube sends on.
	struct laser_strike_t {
		std::int32_t m_tick;        // the server's tick of the packet
		std::int32_t m_entity;      // the laser's index
		vector_t     m_end;         // its beam's end then (m_vEndPoint)
		char         m_name[ 96 ];  // its targetname; empty for none
	};

	// a demo's strikes, by tick: only those of a packet one tick after the
	// one before, which is the think's own tick (a guest's packets come 3 to
	// 5 ticks apart and may show a think late). false when the demo's
	// entities can't be read to the end (out then holds those read before).
	bool read_laser_strikes( const std::uint8_t* bytes, std::size_t size, std::vector< laser_strike_t >& out );
}
