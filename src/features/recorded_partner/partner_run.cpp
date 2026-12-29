#include "recorded_partner.h"

#include <cstring>

// what the Practice screen shows of a recorded partner, apart from the partner in play: which robot it plays,
// and whether its demo is there.
namespace p2sr::recorded_partner {
	// the setting stores the partner's robot, so the player's is the other.
	robot_t RecordedPartner::partner_robot( ) const noexcept {
		const char* partner = m_installed ? m_sources.m_config->text( m_robot_setting ) : nullptr;

		return partner && std::strcmp( partner, "blue" ) == 0 ? robot_t::blue : robot_t::orange;
	}

	robot_t RecordedPartner::player_robot( ) const noexcept {
		return partner_robot( ) == robot_t::blue ? robot_t::orange : robot_t::blue;
	}

	void RecordedPartner::set_player_robot( robot_t robot ) {
		if( !m_installed || robot == robot_t::none || robot == player_robot( ) )
			return;

		m_sources.m_config->set_text( m_robot_setting, robot == robot_t::blue ? "orange" : "blue" );
	}

	demo_state_t RecordedPartner::demo( const char* map, robot_t player ) const {
		if( !m_installed || !map )
			return demo_state_t::unknown;

		// the boards keep one partner download at a time: asking for another
		// map would cancel the one the partner in play waits for.
		if( m_fetching && std::strcmp( m_map, map ) != 0 )
			return demo_state_t::unknown;

		const robot_t partner = player == robot_t::orange ? robot_t::blue : robot_t::orange;
		char          path[ 512 ];
		std::int32_t  ticks{ };

		return m_sources.m_demo( m_sources.m_context, map, partner, path, sizeof( path ), &ticks );
	}
}
