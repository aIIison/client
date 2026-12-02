#include "heavy_entities.h"

#include "console.h"
#include "engine_signatures.h"
#include "fixes_signatures.h"
#include "interfaces/server.h"
#include "vmt.h"

#include <cstring>

namespace p2sr {

	HeavyEntities*                            HeavyEntities::m_instance{ };
	std::atomic< HeavyEntities::in_pvs_fn_t > HeavyEntities::m_original{ };

	bool heavy_entity( std::uint32_t edict_flags, const char* class_name ) noexcept {
		if( !( edict_flags & edict_full_flag ) || !class_name )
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
		const game::fixes_signatures_t*  game   = game::fixes( );
		const game::engine_signatures_t* entity = game::active( ) ? game::active( )->engine : nullptr;
		if( m_instance || installed( ) || !modules.m_server || !game || !game->network_property_in_pvs || !entity || !entity->entity_class_name ||
		    !entity->server_unknown_get_base_entity_slot )
			return false;

		const Address function = modules.m_server.find( game->network_property_in_pvs );
		if( !function )
			return false;

		m_edict_offset      = game->network_property_edict;
		m_class_name_offset = entity->entity_class_name;
		m_base_entity_slot  = entity->server_unknown_get_base_entity_slot;
		m_sent.store( 0, std::memory_order_relaxed );
		m_instance = this;
		if( !m_in_pvs.install( function.as< void* >( ), game->network_property_in_pvs_prologue, reinterpret_cast< void* >( &IsInPVS ) ) ) {
			m_instance = nullptr;
			return false;
		}

		m_original.store( reinterpret_cast< in_pvs_fn_t >( m_in_pvs.trampoline( ) ), std::memory_order_release );
		return true;
	}

	void HeavyEntities::remove( ) {
		if( m_in_pvs.remove( ) )
			m_original.store( nullptr, std::memory_order_release );
		if( m_instance == this )
			m_instance = nullptr;
	}

	bool HeavyEntities::heavy( const void* property ) const noexcept {
		const auto* edict = Address{ property }.at< const std::uint8_t* >( m_edict_offset );
		if( !edict )
			return false;

		// only a whole entity has a server entity behind its edict.
		const auto flags = Address{ edict }.at< std::uint32_t >( );
		if( !( flags & edict_full_flag ) )
			return false;

		void* unknown = Address{ edict }.at< void* >( static_cast< std::ptrdiff_t >( sdk::edict_unknown_offset ) );
		void* entity  = unknown ? call_virtual< void* >( unknown, m_base_entity_slot ) : nullptr;
		return entity && heavy_entity( flags, Address{ entity }.at< const char* >( m_class_name_offset ) );
	}

	bool P2SR_THISCALL_HOOK HeavyEntities::IsInPVS( void* property P2SR_EDX, const void* info ) {
		const in_pvs_fn_t original = m_original.load( std::memory_order_acquire );
		HeavyEntities*    self     = m_instance;
		if( self && self->active( ) && self->heavy( property ) ) {
			// one line for the game's whole session, the first time; the
			// game tests read it.
			if( self->m_sent.fetch_add( 1, std::memory_order_relaxed ) == 0 )
				console_print( "[p2sr] send_heavy_entities: a heavy entity was sent without a PVS test\n" );
			return true;
		}

		return original ? original( property, info ) : false;
	}

}
