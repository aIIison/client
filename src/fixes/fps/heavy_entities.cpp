#include "heavy_entities.h"

#include "console.h"
#include "server/edict.h"
#include "server/entities.h"

#include <cstring>

namespace p2sr {

	HeavyEntities* HeavyEntities::m_instance{ };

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

	bool HeavyEntities::install( ) {
		if( m_instance )
			return false;

		// answer the server's PVS test ourselves from now on.
		m_sent.store( 0, std::memory_order_relaxed );
		m_instance = this;

		if( m_IsInPVS.install< &IsInPVS >( &sdk::CServerNetworkProperty::IsInPVS ) )
			return true;

		m_instance = nullptr;
		return false;
	}

	void HeavyEntities::remove( ) {
		if( m_instance != this )
			return;

		m_IsInPVS.remove( );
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

	bool HeavyEntities::IsInPVS( sdk::CServerNetworkProperty* property, const void* info ) {
		HeavyEntities* self = m_instance;
		if( !self || !self->active( ) || !self->heavy( *property ) )
			return m_IsInPVS.original( property, info );

		// a heavy entity is always sent. one line for the game's whole session, the first time; the game tests read it.
		if( self->m_sent.fetch_add( 1, std::memory_order_relaxed ) == 0 )
			console_detail( "[p2sr] send_heavy_entities: a heavy entity was sent without a PVS test\n" );

		return true;
	}

}
