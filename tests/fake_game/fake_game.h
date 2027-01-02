#pragma once

#include "bridge/coop_logic.h"
#include "game_state.h"
#include "robot.h"
#include "tier1/convar.h"

#include <cstdint>
#include <map>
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

		// the console sets it, and the client hears of it as from the engine.
		void set_variable( const char* name, const char* value );

		// the console runs the lines it took: one with a variable's name and a value sets it.
		void run_commands( );

		// the variable in the engine's own form; null for none of that name.
		const sdk::ConVar* variable( const char* name );

		// -- the state --

		game_state_t& m_state;  // the client's own snapshot

		// -- the console --

		sdk::ICvar*                m_cvar{ };  // the engine's, null while it isn't there
		bool                       m_takes_commands{ true };
		std::vector< std::string > m_commands;  // the lines it took, in order

		// its variables, each with its text.
		std::map< std::string, std::string > m_variables;

		// who hears of a variable that was set.
		void ( *m_variable_listener )( void* context, const sdk::ConVar* variable ){ };
		void* m_variable_context{ };

		// what the keys are bound to, by their engine codes.
		std::map< std::int32_t, std::string > m_keys;

		// -- demos --

		// -- the server and its entities --

		bool m_server_plugins{ };  // one is loaded

		// -- views --

		// -- coop --

		robot_t               m_robot{ };
		coop_partner_t        m_partner{ };
		mutable std::uint32_t m_partner_asks{ };

	private:
		const EngineBridge&                  m_bridge;
		std::map< std::string, sdk::ConVar > m_engine_variables;  // what variable( ) gave, as the engine never moves one
	};
}
