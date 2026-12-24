#include "viewmodel_restore.h"

#include "console.h"
#include "engine_signatures.h"
#include "fixes_signatures.h"
#include "interface_factory.h"

namespace p2sr {

	bool restores_view_model( bool enabled, std::int32_t max_clients, bool demo_playback ) noexcept {
		return enabled && max_clients == 1 && !demo_playback;
	}

	ViewmodelRestore::~ViewmodelRestore( ) {
		remove( );
	}

	bool ViewmodelRestore::install( const portal2_modules_t& modules ) {
		remove( );

		const game::fixes_signatures_t* game   = game::fixes( );
		const Module&                   server = modules.m_server;
		if( !game || !server || !game->player_create_view_model )
			return false;

		// the server's globals and its CreateViewModel.
		const sdk::InterfaceFactory factory{ server };
		auto*                       player_info = factory ? factory.get< sdk::IPlayerInfoManager >( ) : nullptr;
		const Address               create      = server.find( game->player_create_view_model );
		if( !player_info || !create )
			return false;

		// CreateViewModel's own code says where the entity list and the player's handles are.
		m_globals     = player_info->GetGlobalVars( );
		m_entity_list = create.operand< const sdk::CBaseEntityList* const* >( game->xref_server_entity_list );
		m_handles     = create.operand< std::int32_t >( game->xref_player_view_models );

		if( !m_globals || !m_entity_list )
			return false;

		m_create = create.as< create_fn_t >( );
		return true;
	}

	void ViewmodelRestore::remove( ) {
		m_create      = nullptr;
		m_globals     = nullptr;
		m_entity_list = nullptr;
	}

	bool ViewmodelRestore::level_start( const game_state_t* state ) {
		const sdk::CGlobalVars* globals = m_globals;
		if( !installed( ) || !globals || !state )
			return true;

		const bool enabled = m_enabled.load( std::memory_order_relaxed );
		if( !restores_view_model( enabled, globals->maxClients, state->m_demo_playback ) )
			return true;

		// the player is edict 1.
		sdk::CBasePlayer* const player = sdk::edict_player( *globals, 1 );
		if( !player )
			return true;

		// the data map has to agree with CreateViewModel on where the handles are.
		const auto& fields = sdk::CBasePlayer::fields( );
		if( fields.m_hViewModel.offset( ) != m_handles || !fields.m_hActiveWeapon.known( ) ) {
			remove( );
			return false;
		}

		// CreateViewModel does nothing while the player's handle names a live entity.
		const std::uint32_t before = player->m_hViewModel( );
		m_create( player, 0 );

		if( player->m_hViewModel( ) == before )
			return true;

		// the held weapon gives the new view model its model. without one, the first weapon picked up does,
		// as after a spawn.
		const sdk::CBaseEntityList* list   = *m_entity_list;
		sdk::CBaseEntity*           weapon = list ? list->LookupEntity( player->m_hActiveWeapon( ) ) : nullptr;
		if( weapon )
			static_cast< sdk::CBaseCombatWeapon* >( weapon )->SetViewModel( );

		console_detail(
		    "[p2sr] fix_viewmodel: the player had no view model when the level started; the game made it again\n" );
		return true;
	}

}
