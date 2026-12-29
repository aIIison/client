#include "entity_serials.h"

#include "client.h"
#include "console.h"
#include "fixes.h"
#include "report.h"

#include <cstring>

namespace p2sr {

	EntitySerials* EntitySerials::m_instance{ };

	std::int32_t serial_before_removal( std::int32_t serial, bool prevent, bool custom,
	                                    std::int32_t custom_serial ) noexcept {
		if( custom )
			return ( custom_serial - 1 ) & sdk::SERIAL_MASK;

		// would the removal reach the bad one? then start one further.
		const std::int32_t next = ( serial + 1 ) & sdk::SERIAL_MASK;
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

	bool EntitySerials::install( ) {
		if( m_instance || installed( ) )
			return false;

		m_request_count = 0;
		m_prevented     = 0;
		m_customized    = 0;
		m_instance      = this;

		if( !m_OnRemoveEntity.install_in_table< &OnRemoveEntity >( &sdk::CGlobalEntityList::OnRemoveEntity,
		                                                           sdk::server( ) ) ) {
			m_instance = nullptr;
			return false;
		}

		return true;
	}

	void EntitySerials::remove( ) {
		m_OnRemoveEntity.remove( );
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
		if( !custom( ) )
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

		if( custom && m_applied )
			m_applied( m_applied_context, slot, custom_serial );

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
			                custom_serial, ( before + 1 ) & sdk::SERIAL_MASK );
		}
		else {
			++m_prevented;
			console_detail( "[p2sr] prevent_ehm: entity slot %d's serial would have reached %d; it goes to %d\n", slot,
			                ehm_serial, ( stored + 1 ) & sdk::SERIAL_MASK );
		}
	}

	void EntitySerials::OnRemoveEntity( sdk::CGlobalEntityList* list, sdk::IHandleEntity* entity,
	                                    sdk::CBaseHandle handle ) {
		// the common case, with no request and prevent off, costs one load for each.
		EntitySerials* self   = m_instance;
		const auto     slot   = static_cast< std::int32_t >( handle.m_Index & sdk::ENT_ENTRY_MASK );
		const bool     wanted = self && ( self->m_request_count || self->m_prevent.load( std::memory_order_relaxed ) );

		if( wanted && slot < sdk::NUM_ENT_ENTRIES )
			self->removing( *list, slot );

		m_OnRemoveEntity.original( list, entity, handle );
	}

	// -- prevent_ehm --

	PreventEhm::PreventEhm( )
	    : Feature{ "prevent_ehm",
	               "never let an entity slot's serial number reach 16384, so entity handle misinterpretation (EHM) can't "
	               "happen" } {
		row( "Fixes", "Prevent EHM", "So it can't happen by accident." );
		goes_in( stage_t::first_frame );
	}

	void PreventEhm::install( ) {
		if( !m_serials.install( ) )
			fail( "the server's entity removal wasn't found on this build; entity serials count as the game has them" );
	}

	void PreventEhm::remove( ) {
		m_serials.remove( );
	}

	void PreventEhm::set_enabled( bool on ) {
		m_serials.set_prevent( on );
	}

	std::string PreventEhm::detail( ) const {
		return std::to_string( m_serials.prevented_count( ) ) + " serials kept off " + std::to_string( ehm_serial );
	}

	void PreventEhm::report( Report& report ) const {
		report.state( "prevent_ehm", server_word( ) );
	}

	// -- custom_ehm --

	CustomEhm::CustomEhm( )
	    : Feature{ "custom_ehm",
	               "set an entity slot's serial number the next time its entity is removed (the Set slot serial key), to "
	               "set up entity handle misinterpretation (EHM) on purpose" } {
		practice_only( );
		goes_in( stage_t::first_frame );
		needs< Fixes >( );
		after< PreventEhm >( );
	}

	void CustomEhm::install( ) {
		get< Fixes >( ).commands( ).add( "p2sr_slot_serial",
		                                 "Practice: set an entity slot's serial the next time it is removed: "
		                                 "p2sr_slot_serial <slot 0-8191> <serial 0-32767>.",
		                                 &slot_serial_command );

		if( !get< PreventEhm >( ).works( ) )
			fail( "the server's entity removal wasn't found on this build" );
	}

	// off, as in Run mode, drops every request.
	void CustomEhm::set_enabled( bool on ) {
		get< PreventEhm >( ).serials( ).set_custom( on );
	}

	std::string CustomEhm::detail( ) const {
		return std::to_string( get< PreventEhm >( ).serials( ).custom_count( ) ) + " serials set";
	}

	void CustomEhm::report( Report& report ) const {
		report.state( "custom_ehm", server_word( ) );
	}

	void CustomEhm::slot_serial_command( const sdk::CCommand& command ) {
		std::int32_t slot{ };
		std::int32_t serial{ };

		// both numbers, and nothing else.
		if( command.ArgC( ) != 3 || !parse_bounded( command.Arg( 1 ), sdk::NUM_ENT_ENTRIES - 1, slot ) ||
		    !parse_bounded( command.Arg( 2 ), sdk::SERIAL_MASK, serial ) ) {
			console_print( "[p2sr] usage: p2sr_slot_serial <slot 0-8191> <serial 0-32767>\n" );
			return;
		}

		// does the row let it, and is there room?
		EntitySerials& serials = g_client.get< PreventEhm >( ).serials( );
		if( !serials.custom( ) ) {
			console_print( "[p2sr] custom_ehm is off: it works in Practice mode\n" );
			return;
		}

		if( !serials.request( slot, serial ) ) {
			console_print( "[p2sr] custom_ehm: %u slots already wait for their removal\n",
			               static_cast< unsigned >( EntitySerials::max_requests ) );

			return;
		}

		console_print( "[p2sr] custom_ehm: entity slot %d's serial becomes %d the next time its entity is removed\n",
		               slot, serial );
	}

}
