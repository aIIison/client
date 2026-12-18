#include "partner_return.h"

namespace p2sr::coop_lobby {

	// only an online coop session has a lobby to go back to; a player who
	// chose to leave, and a guest whose host quit (server_shutdown), go where
	// they went before.
	after_disconnect_t route_after_disconnect( const disconnect_facts_t& facts ) noexcept {
		if( facts.m_role == lobby_role_t::none || facts.m_left_by_choice || facts.m_swap_running )
			return after_disconnect_t::menu;

		switch( facts.m_reason ) {
		case disconnect_reason_t::partner_left:
		case disconnect_reason_t::connection_lost:
			return after_disconnect_t::lobby;
		default:
			return after_disconnect_t::menu;
		}
	}

}
