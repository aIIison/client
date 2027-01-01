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

	void UnhurtRobots::keep_off( const sdk::CBasePlayer* robot, const sdk::CTakeDamageInfo& damage ) noexcept {
		// one it would live through. while its health isn't known, every hit counts as deadly.
		if( sdk::CBaseEntity::fields( ).m_iHealth.known( ) &&
		    damage.m_flDamage < static_cast< float >( robot->m_iHealth( ) ) )
			return;

		for( std::size_t player = 0; player < m_robots.size( ); ++player )
			m_deadly_hits[ player ] += m_robots[ player ] == robot ? 1u : 0u;
	}

	std::uint32_t UnhurtRobots::deadly_hits( std::int32_t player ) noexcept {
		const bool valid = player >= 0 && player < static_cast< std::int32_t >( m_deadly_hits.size( ) );

		return valid ? m_deadly_hits[ static_cast< std::size_t >( player ) ] : 0u;
	}

	int UnhurtRobots::OnTakeDamage( sdk::CBasePlayer* robot, const sdk::CTakeDamageInfo* damage ) {
		if( !has( robot ) )
			return m_OnTakeDamage.original( robot, damage );

		keep_off( robot, *damage );
		return 0;
	}

}
