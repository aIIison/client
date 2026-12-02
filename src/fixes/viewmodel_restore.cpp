#include "viewmodel_restore.h"

#include "console.h"
#include "engine_signatures.h"
#include "fixes_signatures.h"
#include "interface_factory.h"

namespace p2sr {

	bool restores_view_model( bool enabled, bool server_visible, std::int32_t max_clients, bool demo_playback ) noexcept {
		return enabled && server_visible && max_clients == 1 && !demo_playback;
	}

	ViewmodelRestore::~ViewmodelRestore( ) {
		remove( );
	}

	bool ViewmodelRestore::install( const portal2_modules_t& modules ) {
		remove( );
		const game::fixes_signatures_t*  game    = game::fixes( );
		const game::profile_t*           profile = game::active( );
		const game::engine_signatures_t* engine  = profile ? profile->engine : nullptr;
		const Module&                    server  = modules.m_server;
		if( !game || !engine || !server || !game->player_create_view_model || !engine->server_unknown_get_base_entity_slot )
			return false;

		const sdk::InterfaceFactory factory{ server };
		auto*                       player_info = factory ? factory.get< sdk::IPlayerInfoManager >( ) : nullptr;
		const Address               create      = server.find( game->player_create_view_model );
		if( !player_info || !create )
			return false;

		m_globals          = player_info->GetGlobalVars( );
		m_view_models      = create.at< std::int32_t >( game->xref_player_view_models );
		m_base_entity_slot = engine->server_unknown_get_base_entity_slot;
		if( !m_globals || m_view_models <= 0 )
			return false;

		m_create = create.as< create_fn_t >( );
		return true;
	}

	void ViewmodelRestore::remove( ) {
		m_create  = nullptr;
		m_globals = nullptr;
	}

	void ViewmodelRestore::level_start( const game_state_t* state ) {
		const sdk::server_globals_t* globals = m_globals;
		if( !installed( ) || !globals || !state || !restores_view_model( m_enabled.load( std::memory_order_relaxed ), state->m_server_visible, globals->m_max_clients, state->m_demo_playback ) )
			return;

		// the player is edict 1. CreateViewModel looks at the player's own
		// handle in that slot and does nothing while it names a live entity.
		void* player = sdk::edict_entity( *globals, 1, m_base_entity_slot );
		if( !player )
			return;

		const Address       handle{ static_cast< std::uint8_t* >( player ) + m_view_models };
		const std::uint32_t before = handle.at< std::uint32_t >( );
		m_create( player, 0 );
		if( handle.at< std::uint32_t >( ) == before )
			return;

		++m_restored;
		console_print( "[p2sr] fix_viewmodel: the player had no view model when the level started; the game made it again\n" );
	}

}
