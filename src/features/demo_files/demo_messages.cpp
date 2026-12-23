#include "demo_messages.h"

namespace p2sr::demos {
	namespace {
		constexpr std::size_t type_bits{ 6 };
		// the server info's fields before the player's slot (docs/re/ghost.md).
		constexpr std::size_t bits_before_slot{ 162 };

		void skip_bytes( message_bits_t& bits, std::uint32_t count ) noexcept {
			bits.skip( static_cast< std::size_t >( count ) * 8 );
		}

		// the bits of a message's data: count of them from here, which the walk passes.
		message_bits_t data_bits( message_bits_t& bits, std::uint32_t count ) noexcept {
			message_bits_t data{ bits.m_bytes, bits.m_at + count, bits.m_at };

			if( data.m_bits > bits.m_bits )
				data.m_bits = bits.m_bits;

			bits.skip( count );

			return data;
		}

		// name and value pairs.
		void skip_variables( message_bits_t& bits ) noexcept {
			for( std::uint32_t count = bits.read( 8 ); count > 0 && !bits.over( ); --count ) {
				bits.skip_string( );
				bits.skip_string( );
			}
		}

		// count, made on the client, else each class.
		void skip_class_info( message_bits_t& bits ) noexcept {
			const std::uint32_t count  = bits.read( 16 );
			const bool          create = bits.bit( );

			if( create )
				return;

			const std::size_t id_bits = floor_log2( count ) + 1;

			for( std::uint32_t entry = 0; entry < count && !bits.over( ); ++entry ) {
				bits.skip( id_bits );
				bits.skip_string( );
				bits.skip_string( );
			}
		}

		// a reliable one holds one sound, else a count.
		void skip_sounds( message_bits_t& bits ) noexcept {
			std::uint32_t length{ };

			if( bits.bit( ) )
				length = bits.read( 8 );
			else {
				bits.skip( 8 );
				length = bits.read( 16 );
			}

			bits.skip( length );
		}

		// the messages a reader doesn't need, skipped by their layout; false for an unknown type.
		bool skip_message( message_bits_t& bits, std::uint32_t type ) noexcept {
			switch( type ) {
			case 0:  // nop
				return true;
			case 1:  // disconnect: the reason
			case 5:  // string command
				bits.skip_string( );
				return true;
			case 2:  // file: transfer, name, requested
				bits.skip( 32 );
				bits.skip_string( );
				bits.skip( 1 );
				return true;

			case 3:   // split-screen user
			case 11:  // set pause
				bits.skip( 1 );
				return true;
			case 6:  // set console variables
				skip_variables( bits );
				return true;
			case 7:  // sign-on state: state, spawn count, players, two byte blocks
				bits.skip( 8 + 32 + 32 );
				skip_bytes( bits, bits.read( 32 ) );
				skip_bytes( bits, bits.read( 32 ) );
				return true;

			case 9:  // send table: needs decoder, bits
				bits.skip( 1 );
				bits.skip( bits.read( 16 ) );
				return true;

			case 10:  // class info
				skip_class_info( bits );
				return true;
			case 14:  // voice init: codec, quality
				bits.skip_string( );
				bits.skip( 8 );
				return true;

			case 15: {  // voice data: client, proximity, bits, two flags
				bits.skip( 16 );

				const std::uint32_t length = bits.read( 16 );
				bits.skip( 2 + length );
				return true;
			}
			case 17:  // sounds
				skip_sounds( bits );
				return true;
			case 18:  // set view
				bits.skip( 11 );
				return true;
			case 19:  // fix angle: relative, three angles
				bits.skip( 1 + 48 );
				return true;
			case 20:  // crosshair angle
				bits.skip( 48 );
				return true;
			case 21:  // BSP decal: position, texture, entity and model, low priority
				bits.read_coord_vector( );
				bits.skip( 9 );

				if( bits.bit( ) )
					bits.skip( 11 + 13 );

				bits.skip( 1 );
				return true;

			case 22:  // split screen: type, slot, player
				bits.skip( 1 + 1 + 11 );
				return true;
			case 24:  // entity message: entity, class, bits
				bits.skip( 11 + 9 );
				bits.skip( bits.read( 11 ) );
				return true;

			case 25:  // game event: bits
				bits.skip( bits.read( 11 ) );
				return true;
			case 27:  // temporary entities: count, bits
				bits.skip( 8 );
				bits.skip( bits.read( 17 ) );
				return true;

			case 28:  // prefetch: a sound
				bits.skip( 13 );
				return true;
			case 29:  // menu: type, bytes
				bits.skip( 16 );
				skip_bytes( bits, bits.read( 16 ) );
				return true;

			case 30:  // game event list: count, bits
				bits.skip( 9 );
				bits.skip( bits.read( 20 ) );
				return true;

			case 31:  // get console variable value: cookie, name
				bits.skip( 32 );
				bits.skip_string( );
				return true;

			case 32:  // key values: bytes
				skip_bytes( bits, bits.read( 32 ) );
				return true;
			case 33:  // paint map: bits
				bits.skip( bits.read( 32 ) );
				return true;
			default:
				return false;
			}
		}
	}

	std::uint32_t floor_log2( std::uint32_t value ) noexcept {
		std::uint32_t result{ };

		while( value > 1 ) {
			value >>= 1;
			++result;
		}

		return result;
	}

	bool walk_messages( const std::uint8_t* body, std::size_t size, net_visit_fn_t visit, void* context ) {
		message_bits_t bits{ body, size * 8, 0 };

		while( bits.left( ) >= type_bits ) {
			net_message_t message{ };
			message.m_type = bits.read( type_bits );

			switch( message.m_type ) {
			case net_tick:
				message.m_tick = bits.read( 32 );
				bits.skip( 16 + 16 );
				break;

			case net_server_info:
				bits.skip( bits_before_slot );
				message.m_slot          = bits.read( 8 );
				message.m_players       = bits.read( 8 );
				message.m_tick_interval = bits.read_float( );
				bits.skip( 8 );

				for( int text = 0; text < 4; ++text )
					bits.skip_string( );

				break;

			case net_print:
				bits.skip_string( );
				break;
			case net_user_message: {
				message.m_user_type = bits.read( 8 );
				message.m_data      = data_bits( bits, bits.read( 12 ) );
				break;
			}
			case net_create_string_table: {  // name, most, entries, bits, fixed data size, two flags
				bits.read_string( message.m_table_name, sizeof( message.m_table_name ) );
				message.m_max_entries = bits.read( 16 );
				message.m_updated     = bits.read( floor_log2( message.m_max_entries ) + 1 );

				const std::uint32_t count = bits.read( 20 );
				message.m_fixed_size      = bits.bit( );

				if( message.m_fixed_size )
					bits.skip( 12 + 4 );

				bits.skip( 2 );
				message.m_data = data_bits( bits, count );
				break;
			}
			case net_update_string_table:  // table, changed, bits
				message.m_table   = bits.read( 5 );
				message.m_updated = bits.bit( ) ? bits.read( 16 ) : 1;
				message.m_data    = data_bits( bits, bits.read( 20 ) );
				break;

			case net_packet_entities: {
				message.m_max_entries = bits.read( 11 );
				message.m_delta       = bits.bit( );

				if( message.m_delta )
					bits.skip( 32 );

				bits.skip( 1 );
				message.m_updated = bits.read( 11 );

				const std::uint32_t count = bits.read( 20 );
				bits.skip( 1 );
				message.m_data = data_bits( bits, count );
				break;
			}
			default:
				if( !skip_message( bits, message.m_type ) )
					return false;

				break;
			}

			if( bits.over( ) )
				return false;

			if( !visit( context, message ) )
				return true;
		}

		return true;
	}
}
