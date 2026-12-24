#include "heavy_entities.h"

#include "console.h"
#include "fixes_signatures.h"

#include <cstring>

namespace p2sr {

	HeavyEntities*                            HeavyEntities::m_instance{ };
	std::atomic< HeavyEntities::in_pvs_fn_t > HeavyEntities::m_original{ };

	bool heavy_entity( std::uint32_t edict_flags, const char* class_name ) noexcept {
		if( !( edict_flags & sdk::edict_full_flag ) || !class_name )
			return false;

		for( const char* heavy : heavy_entity_classes ) {
			if( std::strcmp( class_name, heavy ) == 0 )
				return true;
		}

		return false;
	}

	bool heavy_entities_active( bool enabled, coop_role_t role ) noexcept {
		return enabled && role == coop_role_t::host;
	}

	HeavyEntities::~HeavyEntities( ) {
		remove( );
	}

	bool HeavyEntities::install( const portal2_modules_t& modules ) {
		if( m_instance || installed( ) )
			return false;

		const game::fixes_signatures_t* game = game::fixes( );
		if( !modules.m_server || !game || !game->network_property_in_pvs )
			return false;

		// find the server's PVS test.
		const Address function = modules.m_server.find( game->network_property_in_pvs );
		if( !function )
			return false;

		// answer it ourselves from now on.
		m_sent.store( 0, std::memory_order_relaxed );
		m_instance = this;

		if( !m_in_pvs.install( function.as< void* >( ), game->network_property_in_pvs_prologue,
		                       reinterpret_cast< void* >( &IsInPVS ) ) ) {
			m_instance = nullptr;
			return false;
		}

		// and keep the game's own answer for everything else.
		m_original.store( reinterpret_cast< in_pvs_fn_t >( m_in_pvs.trampoline( ) ), std::memory_order_release );
		return true;
	}

	void HeavyEntities::remove( ) {
		if( m_in_pvs.remove( ) )
			m_original.store( nullptr, std::memory_order_release );

		if( m_instance == this )
			m_instance = nullptr;
	}

	bool HeavyEntities::heavy( const sdk::CServerNetworkProperty& property ) const noexcept {
		// only a whole entity has a server entity behind its edict.
		const sdk::edict_t* edict = property.m_pPev;
		if( !edict || !( edict->m_fStateFlags & sdk::edict_full_flag ) || !edict->m_pUnk )
			return false;

		sdk::CBaseEntity* entity = edict->m_pUnk->GetBaseEntity( );
		if( !entity )
			return false;

		entity->find_fields( );
		return sdk::CBaseEntity::fields( ).m_iClassname.known( ) &&
		       heavy_entity( edict->m_fStateFlags, entity->m_iClassname( ) );
	}

	bool P2SR_THISCALL_HOOK HeavyEntities::IsInPVS( sdk::CServerNetworkProperty* property P2SR_EDX, const void* info ) {
		const in_pvs_fn_t original = m_original.load( std::memory_order_acquire );
		HeavyEntities*    self     = m_instance;

		// a heavy entity is always sent.
		if( self && self->active( ) && self->heavy( *property ) ) {
			// one line for the game's whole session, the first time; the game tests read it.
			if( self->m_sent.fetch_add( 1, std::memory_order_relaxed ) == 0 )
				console_detail( "[p2sr] send_heavy_entities: a heavy entity was sent without a PVS test\n" );

			return true;
		}

		return original ? original( property, info ) : false;
	}

}
