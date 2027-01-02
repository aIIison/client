#pragma once

#include "game_state.h"

#include <string>
#include <vector>

namespace p2sr {
	class EngineBridge;

	namespace sdk {
		class ICvar;
	}
}

// the game, for programs without one: fake_game.cpp has every function of EngineBridge that talks to it, in place of the
// real ones.
namespace p2sr::tests {
	// the game as a test wants it: set what it answers, and read what it was asked. a bridge that has none says that no
	// game is there. one field for each answer, added when a test needs it, in the block of its area.
	class FakeGame {
	public:
		~FakeGame( );
		FakeGame( EngineBridge& bridge, game_state_t& state );
		FakeGame( const FakeGame& )            = delete;
		FakeGame& operator=( const FakeGame& ) = delete;

		// the one behind this bridge, so that two clients have two games; null for none.
		static FakeGame* of( const EngineBridge& bridge ) noexcept;

		// in that map, or at the menu, from the next frame on. nothing else of the state stays.
		void enter( const char* map );
		void leave( );

		// -- the state --

		game_state_t& m_state;  // the client's own snapshot

		// -- the console --

		sdk::ICvar*                m_cvar{ };  // the engine's, null while it isn't there
		bool                       m_takes_commands{ true };
		std::vector< std::string > m_commands;  // the lines it took, in order

		// -- demos --

		// -- the server and its entities --

		// -- views --

		// -- coop --

	private:
		const EngineBridge& m_bridge;
	};
}
