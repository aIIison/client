#pragma once

#include "fake_game/test_client.h"
#include "run/ghost.h"

#include <cstddef>

// what the tests read of the ghost, and how they wait for its file worker.
namespace p2sr::tests {
	struct ghost_contents_t {
		bool                  m_ready{ };  // there is a run to race
		std::size_t           m_samples{ };
		ghost::ghost_header_t m_header{ };
		std::size_t           m_recorded{ };  // of the attempt, in samples
		bool                  m_shown{ };
		vector_t              m_position{ };  // where it was shown last
	};

	ghost_contents_t contents( const ghost::Ghost& ghost );

	// the ghost goes in, on or off, with the world to draw into as where the UI draws.
	bool start_ghost( TestClient& client, bool on );

	// its row is switched.
	void switch_ghost( TestClient& client, bool on );

	// its worker is done, and what it loaded is there.
	void settle( ghost::Ghost& ghost );
}
