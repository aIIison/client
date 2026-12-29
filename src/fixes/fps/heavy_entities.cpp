#include "heavy_entities.h"

#include "console.h"
#include "report.h"
#include "server/edict.h"
#include "server/entities.h"

#include <cstring>

namespace p2sr {

	HeavyEntities* HeavyEntities::m_instance{ };

	bool heavy_entity( std::uint32_t edict_flags, const char* class_name ) noexcept {
		if( !( edict_flags & sdk::FL_EDICT_FULL ) || !class_name )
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

	HeavyEntities::HeavyEntities( )
	    : Feature{ "send_heavy_entities",
	               "when hosting coop (as blue), always send large entities that seldom change (dynamic props, their "
	               "bone followers and portal bumpers) to the partner, not only while they can see them, so they don't "
	               "all arrive at once and stall the game" } {
		goes_in( stage_t::first_frame );
	}

	HeavyEntities::~HeavyEntities( ) {
		remove( );
	}

	void HeavyEntities::install( ) {
		// answer the server's PVS test ourselves from now on.
		m_sent.store( 0, std::memory_order_relaxed );
		m_instance = this;

		if( !m_IsInPVS.install< &IsInPVS >( &sdk::CServerNetworkProperty::IsInPVS ) ) {
			fail( sdk::CServerNetworkProperty::IsInPVS.signature( ).ported( )
			          ? "the server's PVS test wasn't found on this build; heavy entities are sent as the game has it"
			          : "not ported to this OS yet" );
			return;
		}

		listen< &HeavyEntities::on_frame >( );
	}

	void HeavyEntities::remove( ) {
		if( m_instance != this )
			return;

		m_IsInPVS.remove( );
		m_instance = nullptr;
	}

	void HeavyEntities::on_frame( const frame_event_t& event ) {
		m_role.store( event.m_state->m_coop_role, std::memory_order_relaxed );
	}

	std::string HeavyEntities::detail( ) const {
		const std::string role = active( ) ? "hosting coop, " : "not hosting coop, ";

		return role + std::to_string( m_sent.load( std::memory_order_relaxed ) ) + " sent without a PVS test";
	}

	void HeavyEntities::report( Report& report ) const {
		const bool alone = m_role.load( std::memory_order_relaxed ) == coop_role_t::none;

		report.state( "send_heavy_entities", on( ) && alone ? "inactive" : server_word( ) );
	}

	bool HeavyEntities::heavy( const sdk::CServerNetworkProperty& property ) const noexcept {
		// only a whole entity has a server entity behind its edict.
		const sdk::edict_t* edict = property.m_pPev;
		if( !edict || !( edict->m_fStateFlags & sdk::FL_EDICT_FULL ) || !edict->m_pUnk )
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
