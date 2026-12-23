#pragma once

#include "game_state.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the light bridges and funnels a coop run's robots used
// (docs/re/demo_carriers.md), from a demo's entity updates: call
// read_carriers( ), then take_carriers( ) with the other robot's own demo. on
// a loader thread, never per frame.
namespace p2sr::demos {
	enum class carrier_kind_t : std::uint8_t {
		bridge,  // on a tick its m_hGroundEntity is a CProjectedWallEntity
		funnel,  // on a tick its m_hTractorBeam is the trigger a CProjectedTractorBeamEntity names
	};

	// one stretch of ticks a robot used the same projected stretch.
	struct carrier_use_t {
		// the server's ticks: of its first packet, and of the first it no
		// longer did (-1 to the demo's end).
		std::int32_t m_tick;
		std::int32_t m_until;

		std::int32_t   m_player;  // the robot's entity: 1 blue, 2 orange
		carrier_kind_t m_kind;

		// the projected stretch's entity index, its projector (m_hOwnerEntity;
		// -1 not known) and the portal it comes out of (m_hSourcePortal; -1
		// from the projector itself).
		std::int32_t m_projected;
		std::int32_t m_projector;
		std::int32_t m_source;
	};

	// one stretch of ticks a bridge's projected stretch had the same box in
	// the world and the same source, while the demo had it in view.
	struct bridge_box_t {
		std::int32_t m_tick;       // the server's tick of its first packet
		std::int32_t m_until;      // of the first packet it no longer did; -1 to the demo's end
		std::int32_t m_projected;  // the projected stretch's entity index
		std::int32_t m_source;     // its m_hSourcePortal; -1 from the projector itself
		vector_t     m_mins;
		vector_t     m_maxs;
	};

	// a demo's uses, by tick: each robot's while the demo had it in view;
	// and every bridge's boxes, by tick. false when the demo's entities can't
	// be read to the end (out and boxes then hold those read before).
	bool read_carriers( const std::uint8_t* bytes, std::size_t size, std::vector< carrier_use_t >& out,
	                    std::vector< bridge_box_t >& boxes );

	// one robot's uses (player 1 or 2) from another demo of the same run
	// replace that robot's in uses: its own demo always has it in view.
	void take_carriers( std::vector< carrier_use_t >& uses, const std::vector< carrier_use_t >& other,
	                    std::int32_t player );

	// a carrier's kind as a word: bridge, funnel.
	const char* carrier_kind_name( carrier_kind_t kind ) noexcept;
}
