#include "coop_logic.h"

#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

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
		switch( role ) {
		case coop_role_t::host:
			return "host";
		case coop_role_t::guest:
			return "guest";
		default:
			return "none";
		}
	}

	const char* coop_link_name( coop_link_t link ) noexcept {
		switch( link ) {
		case coop_link_t::local:
			return "local";
		case coop_link_t::waiting:
			return "waiting";
		case coop_link_t::online:
			return "online";
		default:
			return "none";
		}
	}

	namespace {
		// a channel's number as the connection keeps it: 0 for one that
		// isn't finite or is below 0, at most top.
		float channel_value( float value, float top ) noexcept {
			return std::isfinite( value ) ? std::clamp( value, 0.0f, top ) : 0.0f;
		}
	}

	coop_connection_t read_coop_connection( coop_role_t role, bool splitscreen,
	                                        sdk::INetChannelInfo* channel ) noexcept {
		if( role == coop_role_t::none )
			return { };

		const coop_link_t link = splitscreen ? coop_link_t::local : coop_link_t::online;

		if( !channel )
			return { splitscreen ? coop_link_t::local : coop_link_t::waiting, 0.0f, 0.0f, 0.0f };

		// the server's updates go out of the host's channel and into the guest's.
		using channel_t     = sdk::INetChannelInfo;
		const bool server   = role == coop_role_t::host && !splitscreen;
		const int  updates  = server ? channel_t::flow_outgoing : channel_t::flow_incoming;
		const auto infinity = ( std::numeric_limits< float >::max )( );

		return { link, channel_value( channel->GetAvgLatency( channel_t::flow_outgoing ), infinity ),
		         channel_value( channel->GetAvgLoss( channel_t::flow_incoming ), 1.0f ),
		         channel_value( channel->GetAvgChoke( updates ), 1.0f ) };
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
		std::int32_t find_prop( const sdk::RecvTable* table, const char* part, std::size_t length, std::int32_t depth,
		                        const sdk::RecvProp** found ) noexcept {
			if( !table || !table->m_pProps || table->m_nProps <= 0 || depth > 16 )
				return -1;

			for( std::int32_t index = 0; index < table->m_nProps; ++index ) {
				const sdk::RecvProp& prop = table->m_pProps[ index ];
				if( same_name( prop.m_pVarName, part, length ) ) {
					*found = &prop;
					return prop.m_Offset;
				}
			}

			for( std::int32_t index = 0; index < table->m_nProps; ++index ) {
				const sdk::RecvProp& prop = table->m_pProps[ index ];
				if( !prop.m_pDataTable )
					continue;

				const std::int32_t offset = find_prop( prop.m_pDataTable, part, length, depth + 1, found );
				if( offset >= 0 )
					return prop.m_Offset + offset;
			}

			return -1;
		}

	}

	std::int32_t recv_prop_offset( const sdk::RecvTable* table, const char* path ) noexcept {
		if( !table || !path || !path[ 0 ] )
			return -1;

		std::int32_t total{ };
		const char*  part = path;
		while( true ) {
			const char*       dot    = std::strchr( part, '.' );
			const std::size_t length = dot ? static_cast< std::size_t >( dot - part ) : std::strlen( part );
			if( !length )
				return -1;

			const sdk::RecvProp* prop{ };
			const std::int32_t   offset = find_prop( table, part, length, 0, &prop );
			if( offset < 0 )
				return -1;

			total += offset;

			if( !dot )
				return total;

			// the next name is a field of this one's own table.
			table = prop->m_pDataTable;
			part  = dot + 1;

			if( !table )
				return -1;
		}
	}

	const sdk::ClientClass* find_client_class( const sdk::ClientClass* head, const char* name ) noexcept {
		if( !name )
			return nullptr;

		// the list is the client's own; the bound only guards a broken one.
		std::int32_t steps{ };
		for( const sdk::ClientClass* entry = head; entry && steps < 4096; entry = entry->m_pNext, ++steps ) {
			if( entry->m_pNetworkName && std::strcmp( entry->m_pNetworkName, name ) == 0 )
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
			if( length >= max_coop_line || value < 0x20 || value > 0x7e )
				return false;

			// either would end the console command it goes in.
			if( value == '"' || value == ';' )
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

	bool coop_loading_video( const char* name ) noexcept {
		if( !name )
			return false;

		for( const char* video : coop_loading_videos ) {
			if( equal_without_case( name, video ) )
				return true;
		}

		return false;
	}

	bool CoopLevelTracker::transition( bool timed ) noexcept {
		// before the resume it's the waiting or joining video of an online
		// player who spawned without the partner, not the level's end.
		if( !timed || !m_resumed || m_transitioned )
			return false;

		m_transitioned = true;
		return true;
	}

	void CoopPartnerTracker::frame( coop_role_t role, bool splitscreen, bool present, float now ) noexcept {
		// another role, or splitscreen on or off: it starts over.
		if( role != m_role || splitscreen != m_splitscreen ) {
			m_role          = role;
			m_splitscreen   = splitscreen;
			m_protocol      = 0;
			m_present       = false;
			m_hello_sent    = false;
			m_setting_reads = 0;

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
				m_partner       = coop_partner_t::unknown;
				m_protocol      = 0;
				m_hello_sent    = false;
				m_setting_reads = 0;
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
		const bool guest_here = m_role == coop_role_t::host && !m_splitscreen && m_present;
		if( !guest_here || !host_reads_setting( ) )
			return false;

		std::int32_t protocol{ };
		if( !parse_coop_protocol( value, protocol ) ) {
			// only reads that didn't say P2SR since the last that did count
			// toward the cap: a P2SR guest's reads never run it out, so one
			// that doesn't parse (cleared, or gone for a moment) is read again.
			++m_setting_reads;

			if( m_partner == coop_partner_t::p2sr )
				m_partner = coop_partner_t::stock;

			return false;
		}

		m_partner       = coop_partner_t::p2sr;
		m_protocol      = protocol;
		m_setting_reads = 0;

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

	std::uint8_t view_slot( bool splitscreen, std::int32_t active_slot ) noexcept {
		return splitscreen && active_slot == 1 ? 1 : 0;
	}

	std::int32_t slot_player( bool splitscreen, std::int32_t slot, std::int32_t local_player ) noexcept {
		if( !splitscreen )
			return local_player;

		return slot == 1 ? 2 : 1;
	}

	bool parse_button_command( const char* name, std::size_t& index, bool& down ) noexcept {
		if( !name || ( name[ 0 ] != '+' && name[ 0 ] != '-' ) )
			return false;

		for( std::size_t button = 0; button < client_button_count; ++button ) {
			if( std::strcmp( name + 1, client_buttons[ button ].m_name ) == 0 ) {
				index = button;
				down  = name[ 0 ] == '+';

				return true;
			}
		}

		return false;
	}

	void ClientButtons::command( std::size_t slot, std::size_t index, bool down, const char* key ) noexcept {
		if( slot >= client_button_slots || index >= client_button_count )
			return;

		// the key's code, as the engine appends it to a bound command.
		std::int32_t* keys = m_keys[ slot ][ index ];
		std::int32_t  code{ };
		for( const char* digit = key; digit && *digit >= '0' && *digit <= '9' && code < 100000; ++digit )
			code = code * 10 + ( *digit - '0' );

		if( code == 0 )
			code = typed_key;

		if( !down ) {
			// typed at the console: let go of the button whichever keys hold it.
			if( code == typed_key )
				keys[ 0 ] = keys[ 1 ] = 0;
			else if( keys[ 0 ] == code )
				keys[ 0 ] = 0;
			else if( keys[ 1 ] == code )
				keys[ 1 ] = 0;

			return;
		}

		// a press: the button is held by up to two keys.
		m_seen[ slot ] |= client_buttons[ index ].m_bit;

		if( keys[ 0 ] == code || keys[ 1 ] == code )
			return;

		if( !keys[ 0 ] )
			keys[ 0 ] = code;
		else if( !keys[ 1 ] )
			keys[ 1 ] = code;
	}

	std::uint32_t ClientButtons::held( std::size_t slot ) const noexcept {
		if( slot >= client_button_slots )
			return 0;

		std::uint32_t bits{ };

		for( std::size_t index = 0; index < client_button_count; ++index ) {
			if( m_keys[ slot ][ index ][ 0 ] || m_keys[ slot ][ index ][ 1 ] )
				bits |= client_buttons[ index ].m_bit;
		}

		return bits;
	}

	std::uint32_t ClientButtons::take_seen( std::size_t slot ) noexcept {
		if( slot >= client_button_slots )
			return 0;

		const std::uint32_t seen = m_seen[ slot ] | held( slot );
		m_seen[ slot ]           = 0;

		return seen;
	}

	float button_move( std::uint32_t buttons, std::uint32_t positive, std::uint32_t negative ) noexcept {
		const float forth = buttons & positive ? 1.0f : 0.0f;
		const float back  = buttons & negative ? 1.0f : 0.0f;

		return forth - back;
	}

}
