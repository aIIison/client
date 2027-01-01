#include "unhurt_robots.h"

#include "server/entities.h"
#include "server/portal_player.h"

#include <algorithm>
#include <cstddef>

namespace p2sr {

	bool UnhurtRobots::install( const Module& server ) {
		return m_OnTakeDamage.install< &OnTakeDamage >( &sdk::CPortal_Player::vmt->OnTakeDamage, server );
	}

	void UnhurtRobots::remove( ) {
		m_OnTakeDamage.remove( );
		m_robots = { };
	}

	void UnhurtRobots::set( std::int32_t player, const sdk::CBasePlayer* robot ) noexcept {
		if( player >= 0 && player < static_cast< std::int32_t >( m_robots.size( ) ) )
			m_robots[ static_cast< std::size_t >( player ) ] = robot;
	}

	bool UnhurtRobots::has( sdk::CBasePlayer* robot ) noexcept {
		if( std::find( m_robots.begin( ), m_robots.end( ), robot ) == m_robots.end( ) )
			return false;

		return sdk::CBaseEntity::fields( ).m_takedamage.known( ) && robot->m_takedamage( ) == sdk::DAMAGE_NO;
	}

	int UnhurtRobots::OnTakeDamage( sdk::CBasePlayer* robot, const void* damage ) {
		return has( robot ) ? 0 : m_OnTakeDamage.original( robot, damage );
	}

}
