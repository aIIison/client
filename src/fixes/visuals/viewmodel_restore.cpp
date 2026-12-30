#include "viewmodel_restore.h"

#include "client.h"
#include "console.h"
#include "fixes.h"
#include "interface_factory.h"
#include "report.h"
#include "server/edict.h"
#include "server/entities.h"
#include "server/server_dll.h"

namespace p2sr {

	bool restores_view_model( bool enabled, std::int32_t max_clients, bool demo_playback ) noexcept {
		return enabled && max_clients == 1 && !demo_playback;
	}

	ViewmodelRestore::ViewmodelRestore( )
	    : Feature{ "fix_viewmodel",
	               "bring the portal gun back when a single player level starts without it, as the player's spawn "
	               "would" } {
		goes_in( stage_t::first_frame );
		needs< Fixes >( );
	}

	ViewmodelRestore::~ViewmodelRestore( ) {
		remove( );
	}

	void ViewmodelRestore::install( ) {
		// the server's globals and its CreateViewModel.
		const sdk::InterfaceFactory factory{ get< Fixes >( ).modules( ).m_server };
		auto*                       player_info = factory ? factory.get< sdk::IPlayerInfoManager >( ) : nullptr;
		const auto                  create      = &sdk::CBasePlayer::CreateViewModel;
		m_globals                               = player_info ? player_info->GetGlobalVars( ) : nullptr;

		// CreateViewModel's own code says where the entity list is.
		if( m_globals && create )
			m_entity_list = create.mark( 1 ).lead( ).as< const sdk::CBaseEntityList* const* >( );

		if( !m_entity_list ) {
			fail( sdk::CBasePlayer::CreateViewModel.signature( ).ported( )
			          ? "the server's CreateViewModel or its globals weren't found on this build; a missing portal gun "
			            "stays missing"
			          : "not ported to this OS yet; a missing portal gun stays missing" );
			return;
		}

		listen< &ViewmodelRestore::on_level_start >( );
	}

	void ViewmodelRestore::remove( ) {
		m_globals     = nullptr;
		m_entity_list = nullptr;
	}

	void ViewmodelRestore::report( Report& report ) const {
		const char* const looked = m_looked ? "looked" : "ready";
		const char* const word   = m_made ? "restored" : looked;

		report.state( "fix_viewmodel", on( ) ? word : state_word( ) );
	}

	void ViewmodelRestore::on_level_start( const level_start_event_t& ) {
		m_looked = false;
		m_made   = false;

		const sdk::CGlobalVars* globals = m_globals;
		if( !globals || !restores_view_model( on( ), globals->maxClients, client( ).game_state( ).m_demo_playback ) )
			return;

		// the player is edict 1.
		sdk::CBasePlayer* const player = sdk::edict_player( *globals, 1 );
		if( !player )
			return;

		// are the player's fields found? without them it is off from then on.
		const auto& fields = sdk::CBasePlayer::fields( );
		if( !fields.m_hViewModel.known( ) || !fields.m_hActiveWeapon.known( ) ) {
			remove( );
			client( ).require( false,
			                   "fix_viewmodel: the player's view model and weapon fields weren't found; a missing "
			                   "portal gun stays missing" );
			return;
		}

		m_looked = true;

		// CreateViewModel does nothing while the player's handle names a live entity.
		const std::uint32_t before = player->m_hViewModel( );
		sdk::CBasePlayer::CreateViewModel( player, 0 );

		if( player->m_hViewModel( ) == before )
			return;

		m_made = true;

		// the held weapon gives the new view model its model. without one, the first weapon picked up does,
		// as after a spawn.
		const sdk::CBaseEntityList* list   = *m_entity_list;
		sdk::CBaseEntity*           weapon = list ? list->LookupEntity( player->m_hActiveWeapon( ) ) : nullptr;
		if( weapon )
			reinterpret_cast< sdk::CBaseCombatWeapon* >( weapon )->SetViewModel( );

		console_detail(
		    "[p2sr] fix_viewmodel: the player had no view model when the level started; the game made it again\n" );
	}

}
