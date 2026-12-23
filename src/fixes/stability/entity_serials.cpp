#include "entity_serials.h"

#include "console.h"
#include "fixes_signatures.h"

#include <cstring>

namespace p2sr {

	EntitySerials* EntitySerials::m_instance{ };

	std::int32_t serial_before_removal( std::int32_t serial, bool prevent, bool custom,
	                                    std::int32_t custom_serial ) noexcept {
		if( custom )
			return ( custom_serial - 1 ) & entity_serial_mask;

		// would the removal reach the bad one? then start one further.
		const std::int32_t next = ( serial + 1 ) & entity_serial_mask;
		return prevent && next == ehm_serial ? next : serial;
	}

	bool parse_bounded( const char* text, std::int32_t maximum, std::int32_t& value ) noexcept {
		if( !text || !text[ 0 ] || std::strlen( text ) > 9 )
			return false;

		// digit by digit.
		std::int32_t parsed{ };

		for( const char* digit = text; *digit; ++digit ) {
			if( *digit < '0' || *digit > '9' )
				return false;

			parsed = parsed * 10 + ( *digit - '0' );
		}

		// only a number in range counts, and value stays as it was otherwise.
		if( parsed > maximum )
			return false;

		value = parsed;
		return true;
	}

	EntitySerials::~EntitySerials( ) {
		remove( );
	}

	bool EntitySerials::install( const portal2_modules_t& modules, ConsoleCommandRegistry& commands ) {
		if( m_instance || installed( ) )
			return false;

		const game::fixes_signatures_t* game = game::fixes( );
		if( !modules.m_server || !game || !game->entity_list_on_remove )
			return false;

		// OnRemoveEntity is in one vtable slot only, CGlobalEntityList's (docs/re/server_fixes.md).
		void** slot = modules.m_server.unique_slot( modules.m_server.find( game->entity_list_on_remove ) );
		if( !slot )
			return false;

		m_request_count = 0;
		m_prevented     = 0;
		m_customized    = 0;
		m_instance      = this;

		if( !m_on_remove.install( slot, reinterpret_cast< void* >( &OnRemoveEntity ) ) ) {
			m_instance = nullptr;
			return false;
		}

		// the Set slot serial key runs this command (practice/practice.cpp), so without it the row can't
		// work.
		if( !commands.add( "p2sr_slot_serial",
		                   "Practice: set an entity slot's serial the next time it is removed: p2sr_slot_serial <slot "
		                   "0-8191> <serial 0-32767>.",
		                   &SlotSerialCommand ) ) {
			remove( );
			return false;
		}

		return true;
	}

	void EntitySerials::remove( ) {
		m_on_remove.remove( );
		m_request_count = 0;

		if( m_instance == this )
			m_instance = nullptr;
	}

	void EntitySerials::set_custom( bool enabled ) noexcept {
		m_custom.store( enabled, std::memory_order_relaxed );

		if( !enabled )
			m_request_count = 0;
	}

	bool EntitySerials::request( std::int32_t slot, std::int32_t serial ) noexcept {
		if( !m_custom.load( std::memory_order_relaxed ) )
			return false;

		// the slot has a request already: change it.
		for( std::size_t index = 0; index < m_request_count; ++index ) {
			if( m_requests[ index ].m_slot == slot ) {
				m_requests[ index ].m_serial = serial;
				return true;
			}
		}

		// a new one, while there is room.
		if( m_request_count >= max_requests )
			return false;

		m_requests[ m_request_count++ ] = { slot, serial };
		return true;
	}

	void EntitySerials::removing( sdk::CBaseEntityList& list, std::int32_t slot ) noexcept {
		// does a request wait for this slot? then take it, and put the last one in its place.
		bool         custom{ };
		std::int32_t custom_serial{ };

		for( std::size_t index = 0; index < m_request_count; ++index ) {
			if( m_requests[ index ].m_slot != slot )
				continue;

			custom              = true;
			custom_serial       = m_requests[ index ].m_serial;
			m_requests[ index ] = m_requests[ m_request_count - 1 ];
			m_request_count -= 1;
			break;
		}

		// set the slot's serial, when it has to change.
		auto&              serial = list.m_EntPtrArray[ slot ].m_SerialNumber;
		const std::int32_t before = serial;

		const std::int32_t stored = serial_before_removal( before, m_prevent.load( std::memory_order_relaxed ), custom,
		                                                   custom_serial );
		if( stored == before )
			return;

		serial = stored;

		// this is rare, so each one gets a line, for the player and the game tests.
		if( custom ) {
			++m_customized;
			console_detail( "[p2sr] custom_ehm: entity slot %d's serial becomes %d instead of %d\n", slot,
			                custom_serial, ( before + 1 ) & entity_serial_mask );
		}
		else {
			++m_prevented;
			console_detail( "[p2sr] prevent_ehm: entity slot %d's serial would have reached %d; it goes to %d\n", slot,
			                ehm_serial, ( stored + 1 ) & entity_serial_mask );
		}
	}

	void P2SR_THISCALL_HOOK EntitySerials::OnRemoveEntity( sdk::CBaseEntityList* list P2SR_EDX, void* entity,
	                                                       CBaseHandle handle ) {
		EntitySerials* self     = m_instance;
		const auto     original = self ? self->m_on_remove.previous< on_remove_fn_t >( ) : nullptr;
		if( !original )
			return;

		// the common case, with no request and prevent off, costs one load for each.
		const auto slot   = static_cast< std::int32_t >( handle.m_Index & sdk::entity_handle_slot_mask );
		const bool wanted = self->m_request_count || self->m_prevent.load( std::memory_order_relaxed );

		if( wanted && slot < sdk::entity_slot_count )
			self->removing( *list, slot );

		original( list, entity, handle );
	}

	void EntitySerials::slot_serial_command( const sdk::CCommand& command ) {
		std::int32_t slot{ };
		std::int32_t serial{ };

		// both numbers, and nothing else.
		if( command.ArgC( ) != 3 || !parse_bounded( command.Arg( 1 ), sdk::entity_slot_count - 1, slot ) ||
		    !parse_bounded( command.Arg( 2 ), entity_serial_mask, serial ) ) {
			console_print( "[p2sr] usage: p2sr_slot_serial <slot 0-8191> <serial 0-32767>\n" );
			return;
		}

		// does the row let it, and is there room?
		if( !m_custom.load( std::memory_order_relaxed ) ) {
			console_print( "[p2sr] custom_ehm is off: it works in Practice mode\n" );
			return;
		}

		if( !request( slot, serial ) ) {
			console_print( "[p2sr] custom_ehm: %u slots already wait for their removal\n",
			               static_cast< unsigned >( max_requests ) );

			return;
		}

		console_print( "[p2sr] custom_ehm: entity slot %d's serial becomes %d the next time its entity is removed\n",
		               slot, serial );
	}

	void P2SR_CDECL EntitySerials::SlotSerialCommand( const sdk::CCommand& command ) {
		if( EntitySerials* self = m_instance )
			self->slot_serial_command( command );
	}

}
