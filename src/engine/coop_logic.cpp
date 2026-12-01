#include "coop_logic.h"

#include <cstring>

namespace p2sr {

	const char* coop_partner_name( coop_partner_t partner ) noexcept {
		switch( partner ) {
		case coop_partner_t::none:
			return "none";
		case coop_partner_t::unknown:
			return "unknown";
		case coop_partner_t::stock:
			return "stock";
		case coop_partner_t::p2sr:
			return "p2sr";
		case coop_partner_t::splitscreen:
			return "splitscreen";
		default:
			return "unknown";
		}
	}

	const char* coop_role_name( coop_role_t role ) noexcept {
		return role == coop_role_t::host ? "host" : role == coop_role_t::guest ? "guest"
		                                                                       : "none";
	}

	bool cm_end_flags_from_skin( std::int32_t skin, cm_end_flags_t& flags ) noexcept {
		if( skin < 0 || skin > 3 )
			return false;

		flags.m_first  = skin == 0 || skin == 1;
		flags.m_second = skin == 0 || skin == 2;
		return true;
	}

	namespace {

		// one name of a path, compared without the rest.
		bool same_name( const char* name, const char* part, std::size_t length ) noexcept {
			return name && std::strncmp( name, part, length ) == 0 && name[ length ] == '\0';
		}

		// a table's own fields first, then each nested table in order. the
		// depth bound keeps a malformed table from recursing forever.
		std::int32_t find_prop( const sdk::recv_table_t* table, const char* part, std::size_t length, std::int32_t depth, const sdk::recv_prop_t** found ) noexcept {
			if( !table || !table->m_props || table->m_prop_count <= 0 || depth > 16 )
				return -1;

			for( std::int32_t index = 0; index < table->m_prop_count; ++index ) {
				const sdk::recv_prop_t& prop = table->m_props[ index ];
				if( same_name( prop.m_name, part, length ) ) {
					*found = &prop;
					return prop.m_offset;
				}
			}

			for( std::int32_t index = 0; index < table->m_prop_count; ++index ) {
				const sdk::recv_prop_t& prop = table->m_props[ index ];
				if( !prop.m_data_table )
					continue;
				const std::int32_t offset = find_prop( prop.m_data_table, part, length, depth + 1, found );
				if( offset >= 0 )
					return prop.m_offset + offset;
			}

			return -1;
		}

	}

	std::int32_t recv_prop_offset( const sdk::recv_table_t* table, const char* path ) noexcept {
		if( !table || !path || !path[ 0 ] )
			return -1;

		std::int32_t total{ };
		const char*  part = path;
		while( true ) {
			const char*       dot    = std::strchr( part, '.' );
			const std::size_t length = dot ? static_cast< std::size_t >( dot - part ) : std::strlen( part );
			if( !length )
				return -1;

			const sdk::recv_prop_t* prop{ };
			const std::int32_t      offset = find_prop( table, part, length, 0, &prop );
			if( offset < 0 )
				return -1;

			total += offset;
			if( !dot )
				return total;

			// the next name is a field of this one's own table.
			table = prop->m_data_table;
			part  = dot + 1;
			if( !table )
				return -1;
		}
	}

	const sdk::client_class_t* find_client_class( const sdk::client_class_t* head, const char* name ) noexcept {
		if( !name )
			return nullptr;

		// the list is the client's own; the bound only guards a broken one.
		std::int32_t steps{ };
		for( const sdk::client_class_t* entry = head; entry && steps < 4096; entry = entry->m_next, ++steps ) {
			if( entry->m_network_name && std::strcmp( entry->m_network_name, name ) == 0 )
				return entry;
		}

		return nullptr;
	}

	bool parse_coop_protocol( const char* text, std::int32_t& protocol ) noexcept {
		if( !text || !text[ 0 ] || text[ 0 ] == '0' )
			return false;

		std::int32_t value{ };
		for( const char* character = text; *character; ++character ) {
			if( *character < '0' || *character > '9' || value > 100000 )
				return false;
			value = value * 10 + ( *character - '0' );
		}

		protocol = value;
		return true;
	}

	bool coop_line_safe( const char* text ) noexcept {
		if( !text || !text[ 0 ] )
			return false;

		std::size_t length{ };
		for( const char* character = text; *character; ++character, ++length ) {
			const auto value = static_cast< unsigned char >( *character );
			if( length >= max_coop_line || value < 0x20 || value > 0x7e || value == '"' || value == ';' )
				return false;
		}

		return true;
	}

	void CoopLevelTracker::level_end( ) noexcept {
		m_faded        = false;
		m_resumed      = false;
		m_transitioned = false;
	}

	void CoopLevelTracker::fadeout( ) noexcept {
		m_faded = true;
	}

	bool CoopLevelTracker::fullscreen( std::int32_t value, bool timed ) noexcept {
		if( !timed || value != 0 || !m_faded || m_resumed )
			return false;

		m_resumed = true;
		return true;
	}

	bool CoopLevelTracker::transition( bool timed ) noexcept {
		if( !timed || m_transitioned )
			return false;

		m_transitioned = true;
		return true;
	}

	void CoopPartnerTracker::frame( coop_role_t role, bool splitscreen, bool present, float now ) noexcept {
		if( role != m_role || splitscreen != m_splitscreen ) {
			m_role        = role;
			m_splitscreen = splitscreen;
			m_protocol    = 0;
			m_present     = false;
			m_hello_sent  = false;
			if( role == coop_role_t::none )
				m_partner = coop_partner_t::none;
			else
				m_partner = splitscreen ? coop_partner_t::splitscreen : coop_partner_t::unknown;
		}
		if( m_role == coop_role_t::none || m_splitscreen )
			return;

		// a guest that left: whoever comes next is asked again. a guest
		// only waits while it plays, so a load doesn't count.
		if( !present ) {
			m_present = false;
			if( m_role == coop_role_t::host ) {
				m_partner    = coop_partner_t::unknown;
				m_protocol   = 0;
				m_hello_sent = false;
			}
			return;
		}

		if( !m_present ) {
			m_present       = true;
			m_present_since = now;
		}
		if( m_partner == coop_partner_t::unknown && now - m_present_since >= stock_after_seconds )
			m_partner = coop_partner_t::stock;
	}

	bool CoopPartnerTracker::host_setting( const char* value ) noexcept {
		if( m_role != coop_role_t::host || m_splitscreen || !m_present )
			return false;

		std::int32_t protocol{ };
		if( !parse_coop_protocol( value, protocol ) ) {
			// a guest that cleared its setting runs stock from now on.
			if( m_partner == coop_partner_t::p2sr )
				m_partner = coop_partner_t::stock;
			return false;
		}

		m_partner  = coop_partner_t::p2sr;
		m_protocol = protocol;
		if( m_hello_sent )
			return false;

		m_hello_sent = true;
		return true;
	}

	bool CoopPartnerTracker::guest_hello( std::int32_t protocol ) noexcept {
		if( m_role != coop_role_t::guest || m_splitscreen || protocol <= 0 )
			return false;

		m_partner  = coop_partner_t::p2sr;
		m_protocol = protocol;
		return true;
	}

}
