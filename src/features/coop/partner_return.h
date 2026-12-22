#pragma once

#include "match_lobby_state.h"

#include <cstdint>

// back to the coop lobby when the coop partner is gone (#1383). The engine
// says why it left a map (frontend/match_lobby.h, disconnect_reason_t); a
// partner who left, or a connection that was lost, takes this player to the
// coop lobby instead of the main menu, where a host's lobby still hosts and
// invites. Everything else goes to the main menu as before.
namespace p2sr::coop_lobby {

	enum class after_disconnect_t : std::uint8_t {
		menu,   // the main menu, as the game does
		lobby,  // the coop lobby, at the menu
	};

	struct disconnect_facts_t {
		disconnect_reason_t m_reason;
		lobby_role_t        m_role;            // this game's part in the session in the map
		bool                m_left_by_choice;  // this player asked to leave the map
		bool                m_swap_running;    // a host swap moves both players itself
	};

	after_disconnect_t route_after_disconnect( const disconnect_facts_t& facts ) noexcept;

}
