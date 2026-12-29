#pragma once

#include "match_lobby_state.h"

#include <cstdint>

// back to the coop lobby when the coop partner left or the connection was lost, instead of the main
// menu: a host's lobby still hosts there and can invite again.
namespace p2sr::coop_lobby {

	enum class after_disconnect_t : std::uint8_t {
		menu,   // the main menu, as the game does
		lobby,  // the coop lobby, at the menu
	};

	// what is known when the engine leaves a map.
	struct disconnect_facts_t {
		disconnect_reason_t m_reason;
		lobby_role_t        m_role;            // this game's part in the session in the map
		bool                m_left_by_choice;  // this player asked to leave the map
		bool                m_swap_running;    // a host swap moves both players itself
	};

	after_disconnect_t route_after_disconnect( const disconnect_facts_t& facts ) noexcept;

}
