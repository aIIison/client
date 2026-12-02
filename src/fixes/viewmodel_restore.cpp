#include "viewmodel_restore.h"

#include "console.h"
#include "engine_signatures.h"
#include "fixes_signatures.h"
#include "interface_factory.h"
#include "vmt.h"

namespace p2sr {

	namespace {
		constexpr std::uint32_t  invalid_handle{ 0xffffffffu };
		constexpr std::ptrdiff_t entity_entry_size{ 24 };  // CEntInfo
	}

	bool restores_view_model( bool enabled, std::int32_t max_clients, bool demo_playback ) noexcept {
		return enabled && max_clients == 1 && !demo_playback;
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

		m_globals             = player_info->GetGlobalVars( );
		m_view_models         = create.at< std::int32_t >( game->xref_player_view_models );
		m_entity_list         = create.at< void* const* >( game->xref_server_entity_list );
		m_active_weapon       = game->player_active_weapon;
		m_set_view_model_slot = game->weapon_set_view_model_slot;
		m_base_entity_slot    = engine->server_unknown_get_base_entity_slot;
		if( !m_globals || m_view_models <= 0 || !m_entity_list || m_active_weapon <= 0 || !m_set_view_model_slot )
			return false;

		m_create = create.as< create_fn_t >( );
		return true;
	}

	void ViewmodelRestore::remove( ) {
		m_create      = nullptr;
		m_globals     = nullptr;
		m_entity_list = nullptr;
	}

	void* ViewmodelRestore::handle_entity( std::uint32_t handle ) const noexcept {
		// CBaseEntityList: a vtable, then 24-byte entries of the entity and
		// its serial number; a handle is the index in its low 16 bits and
		// the serial above them (docs/re/viewmodel.md).
		const Address list{ *m_entity_list };
		if( handle == invalid_handle || !list )
			return nullptr;
		const Address entry = list.add( 4 + static_cast< std::ptrdiff_t >( handle & 0xffffu ) * entity_entry_size );
		return entry.at< std::uint32_t >( 4 ) == handle >> 16 ? entry.at< void* >( 0 ) : nullptr;
	}

	void ViewmodelRestore::level_start( const game_state_t* state ) {
		const sdk::server_globals_t* globals = m_globals;
		if( !installed( ) || !globals || !state || !restores_view_model( m_enabled.load( std::memory_order_relaxed ), globals->m_max_clients, state->m_demo_playback ) )
			return;

		// the player is edict 1. CreateViewModel looks at the player's own
		// handle in that slot and does nothing while it names a live entity.
		void* player = sdk::edict_entity( *globals, 1, m_base_entity_slot );
		if( !player )
			return;

		const Address       entity{ player };
		const std::uint32_t before = entity.at< std::uint32_t >( m_view_models );
		m_create( player, 0 );
		if( entity.at< std::uint32_t >( m_view_models ) == before )
			return;

		// the held weapon dresses the new view model; without one the first
		// weapon picked up does, as after a spawn.
		if( void* weapon = handle_entity( entity.at< std::uint32_t >( m_active_weapon ) ) )
			call_virtual< void >( weapon, m_set_view_model_slot );

		console_print( "[p2sr] fix_viewmodel: the player had no view model when the level started; the game made it again\n" );
	}

}
