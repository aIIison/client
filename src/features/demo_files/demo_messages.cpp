#include "demo_messages.h"

#include "server/edict.h"

// a packet's messages one after another: those a reader needs are read, the rest skipped by their layout.
namespace p2sr::demos {
	namespace {
		// -- skipping --

		void skip_bytes( message_bits_t& bits, std::uint32_t count ) noexcept {
			bits.skip( static_cast< std::size_t >( count ) * 8 );
		}

		// name and value pairs.
		void skip_variables( message_bits_t& bits ) noexcept {
			for( std::uint32_t count = bits.read( 8 ); count > 0 && !bits.over( ); --count ) {
				bits.skip_string( );
				bits.skip_string( );
			}
		}

		// how many classes, then each, unless the client makes them itself.
		void skip_class_info( message_bits_t& bits ) noexcept {
			const std::uint32_t count  = bits.read( 16 );
			const bool          create = bits.bit( );

			if( create )
				return;

			// each class: its index and two names.
			const std::size_t id_bits = floor_log2( count ) + 1;

			for( std::uint32_t entry = 0; entry < count && !bits.over( ); ++entry ) {
				bits.skip( id_bits );
				bits.skip_string( );
				bits.skip_string( );
			}
		}

		// a reliable one holds one sound, else a count.
		void skip_sounds( message_bits_t& bits ) noexcept {
			const bool reliable = bits.bit( );

			if( !reliable )
				bits.skip( 8 );

			const std::uint32_t length = bits.read( reliable ? 8 : 16 );
			bits.skip( length );
		}

		// the messages a reader doesn't need, skipped by their layout; false for an unknown type.
		bool skip_message( message_bits_t& bits, std::uint32_t type ) noexcept {
			switch( type ) {
			case sdk::net_NOP:
				return true;

			case sdk::net_Disconnect:  // the reason
			case sdk::net_StringCmd:
				bits.skip_string( );
				return true;

			case sdk::net_File:  // transfer, name, requested
				bits.skip( 32 );
				bits.skip_string( );
				bits.skip( 1 );
				return true;

			case sdk::net_SplitScreenUser:
			case sdk::svc_SetPause:
				bits.skip( 1 );
				return true;

			case sdk::net_SetConVar:
				skip_variables( bits );
				return true;

			case sdk::net_SignonState:  // state, spawn count, players, two byte blocks
				bits.skip( 8 + 32 + 32 );
				skip_bytes( bits, bits.read( 32 ) );
				skip_bytes( bits, bits.read( 32 ) );
				return true;

			case sdk::svc_SendTable:  // needs decoder, bits
				bits.skip( 1 );
				bits.skip( bits.read( 16 ) );
				return true;

			case sdk::svc_ClassInfo:
				skip_class_info( bits );
				return true;

			case sdk::svc_VoiceInit:  // codec, quality
				bits.skip_string( );
				bits.skip( 8 );
				return true;

			case sdk::svc_VoiceData: {  // client, proximity, bits, two flags
				bits.skip( 16 );

				const std::uint32_t length = bits.read( 16 );
				bits.skip( 2 + length );
				return true;
			}

			case sdk::svc_Sounds:
				skip_sounds( bits );
				return true;

			case sdk::svc_SetView:  // entity
				bits.skip( sdk::MAX_EDICT_BITS );
				return true;

			case sdk::svc_FixAngle:  // relative, three angles
				bits.skip( 1 + 48 );
				return true;

			case sdk::svc_CrosshairAngle:  // three angles
				bits.skip( 48 );
				return true;

			case sdk::svc_BSPDecal:  // position, texture, entity and model, low priority
				bits.read_coord_vector( );
				bits.skip( 9 );

				// is it on an entity?
				if( bits.bit( ) )
					bits.skip( sdk::MAX_EDICT_BITS + 13 );

				bits.skip( 1 );
				return true;

			case sdk::svc_SplitScreen:  // type, slot, player
				bits.skip( 1 + 1 + sdk::MAX_EDICT_BITS );
				return true;

			case sdk::svc_EntityMessage:  // entity, class, bits
				bits.skip( sdk::MAX_EDICT_BITS + 9 );
				bits.skip( bits.read( 11 ) );
				return true;

			case sdk::svc_GameEvent:  // bits
				bits.skip( bits.read( 11 ) );
				return true;

			case sdk::svc_TempEntities:  // count, bits
				bits.skip( 8 );
				bits.skip( bits.read( 17 ) );
				return true;

			case sdk::svc_Prefetch:  // a sound
				bits.skip( 13 );
				return true;

			case sdk::svc_Menu:  // type, bytes
				bits.skip( 16 );
				skip_bytes( bits, bits.read( 16 ) );
				return true;

			case sdk::svc_GameEventList:  // count, bits
				bits.skip( 9 );
				bits.skip( bits.read( 20 ) );
				return true;

			case sdk::svc_GetCvarValue:  // cookie, name
				bits.skip( 32 );
				bits.skip_string( );
				return true;

			case sdk::svc_CmdKeyValues:  // bytes
				skip_bytes( bits, bits.read( 32 ) );
				return true;

			case sdk::svc_PaintmapData:  // bits
				bits.skip( bits.read( 32 ) );
				return true;

			default:
				return false;
			}
		}

		// -- the messages a reader needs --

		// the bits of a message's data: count of them from here, which the walk passes.
		message_bits_t data_bits( message_bits_t& bits, std::uint32_t count ) noexcept {
			message_bits_t data{ bits.m_bytes, bits.m_at + count, bits.m_at };

			// a message cut short ends where the body does.
			if( data.m_bits > bits.m_bits )
				data.m_bits = bits.m_bits;

			bits.skip( count );

			return data;
		}

		void read_server_info( message_bits_t& bits, net_message_t& message ) noexcept {
			bits.skip( bits_before_slot );

			message.m_slot          = bits.read( 8 );
			message.m_players       = bits.read( 8 );
			message.m_tick_interval = bits.read_float( );

			// the server's system, then four texts.
			bits.skip( 8 );

			for( int text = 0; text < 4; ++text )
				bits.skip_string( );
		}

		void read_table_creation( message_bits_t& bits, net_message_t& message ) noexcept {
			// its name, the most entries it holds and how many it starts with.
			bits.read_string( message.m_table_name, sizeof( message.m_table_name ) );
			message.m_max_entries = bits.read( 16 );
			message.m_updated     = bits.read( floor_log2( message.m_max_entries ) + 1 );

			// how long its data is, and whether each entry's has the same size.
			const std::uint32_t count = bits.read( sdk::string_table_length_bits );
			message.m_fixed_size      = bits.bit( );

			if( message.m_fixed_size )
				bits.skip( 12 + 4 );

			// two flags, then the data.
			bits.skip( 2 );
			message.m_data = data_bits( bits, count );
		}

		void read_table_update( message_bits_t& bits, net_message_t& message ) noexcept {
			message.m_table = bits.read( 5 );

			// one entry changed, unless a count says otherwise.
			message.m_updated = bits.bit( ) ? bits.read( 16 ) : 1;
			message.m_data    = data_bits( bits, bits.read( sdk::string_table_length_bits ) );
		}

		void read_packet_entities( message_bits_t& bits, net_message_t& message ) noexcept {
			message.m_max_entries = bits.read( sdk::MAX_EDICT_BITS );
			message.m_delta       = bits.bit( );

			// the packet it changes.
			if( message.m_delta )
				bits.skip( 32 );

			// which baseline, how many entities changed, and how long their data is.
			bits.skip( 1 );
			message.m_updated         = bits.read( sdk::MAX_EDICT_BITS );
			const std::uint32_t count = bits.read( sdk::DELTASIZE_BITS );

			// one more bit, then the data.
			bits.skip( 1 );
			message.m_data = data_bits( bits, count );
		}

		// one message after its type; false for an unknown type.
		bool read_message( message_bits_t& bits, net_message_t& message ) noexcept {
			switch( message.m_type ) {
			case sdk::net_Tick:
				message.m_tick = bits.read( 32 );
				bits.skip( 16 + 16 );
				return true;

			case sdk::svc_ServerInfo:
				read_server_info( bits, message );
				return true;

			case sdk::svc_Print:
				bits.skip_string( );
				return true;

			case sdk::svc_UserMessage:
				message.m_user_type = bits.read( 8 );
				message.m_data      = data_bits( bits, bits.read( 12 ) );
				return true;

			case sdk::svc_CreateStringTable:
				read_table_creation( bits, message );
				return true;

			case sdk::svc_UpdateStringTable:
				read_table_update( bits, message );
				return true;

			case sdk::svc_PacketEntities:
				read_packet_entities( bits, message );
				return true;

			default:
				return skip_message( bits, message.m_type );
			}
		}
	}

	// -- the walk --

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

		while( bits.left( ) >= sdk::NETMSG_TYPE_BITS ) {
			net_message_t message{ };
			message.m_type = bits.read( sdk::NETMSG_TYPE_BITS );

			// can it be read, all of it?
			if( !read_message( bits, message ) || bits.over( ) )
				return false;

			// has the reader seen enough?
			if( !visit( context, message ) )
				return true;
		}

		return true;
	}
}
