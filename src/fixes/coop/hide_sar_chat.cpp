#include "hide_sar_chat.h"

#include "console.h"
#include "fixes_signatures.h"

#include <cstring>

namespace p2sr {

	HideSarChat* HideSarChat::m_instance{ };

	namespace {
		// what SAR starts its sync messages with: the first part of one, a further part, each for blue and
		// orange, and the answer to a hello.
		constexpr const char* sar_prefixes[]{ "&^!$", "&^!%", "&^?$", "&^?%", "&^@$" };
		constexpr std::size_t sar_prefix_length{ 4 };

		// what SAR says once it finds a partner, without its colour codes.
		constexpr const char sar_hello[]{ "Hello! I have SourceAutoRecord, a plugin mainly used for speedrunning." };

		bool lower_case( char letter ) noexcept {
			return letter >= 'a' && letter <= 'z';
		}

		bool upper_case( char letter ) noexcept {
			return letter >= 'A' && letter <= 'Z';
		}

		bool digit( char letter ) noexcept {
			return letter >= '0' && letter <= '9';
		}

		bool hex_digit( char letter ) noexcept {
			return digit( letter ) || ( letter >= 'A' && letter <= 'F' );
		}

		// a sync message of an older SAR: "!SAR:", then "b:" or "o:" for the sender (from SAR 1.12.5 on),
		// the message's type, a ':' and the payload.
		bool old_sar_message( const char* text ) noexcept {
			constexpr char head[]{ "!SAR:" };

			if( std::strncmp( text, head, sizeof( head ) - 1 ) != 0 )
				return false;

			// the sender, which the first versions left out.
			const char* at = text + sizeof( head ) - 1;
			if( ( at[ 0 ] == 'b' || at[ 0 ] == 'o' ) && at[ 1 ] == ':' )
				at += 2;

			// the type: lower case letters, digits, '-' and '_'.
			const char* type = at;
			while( lower_case( *at ) || digit( *at ) || *at == '-' || *at == '_' )
				++at;

			if( at == type || *at != ':' )
				return false;

			++at;

			// the payload: letters, digits, or '#' and two upper case hex digits.
			for( ; *at; ++at ) {
				if( *at == '#' ) {
					if( !hex_digit( at[ 1 ] ) || !hex_digit( at[ 2 ] ) )
						return false;

					at += 2;
					continue;
				}

				// anything else is only right as a line end after it.
				if( !lower_case( *at ) && !upper_case( *at ) && !digit( *at ) )
					return *at == '\n' && !at[ 1 ];
			}

			return true;
		}

		// the message's next text, cut to fit into out, or skipped when out is null. false when the message
		// ends first.
		bool read_string( bit_reader_t& reader, char* out, std::size_t size ) noexcept {
			// up to the text's own zero byte.
			std::size_t length{ };

			for( ;; ) {
				std::uint8_t byte{ };
				if( !read_byte( reader, byte ) )
					return false;

				if( !byte )
					break;

				// keep what fits, and read on to the end.
				if( out && length + 1 < size )
					out[ length++ ] = static_cast< char >( byte );
			}

			if( out && size )
				out[ length ] = '\0';

			return true;
		}
	}

	bool sar_chat_line( const char* text ) noexcept {
		if( !text )
			return false;

		// a sync message, new or old?
		for( const char* prefix : sar_prefixes ) {
			if( std::strncmp( text, prefix, sar_prefix_length ) == 0 )
				return true;
		}

		if( old_sar_message( text ) )
			return true;

		// the hello? colour codes around SAR's name and a line end don't count.
		const char* expected = sar_hello;

		for( const char* at = text; *at; ++at ) {
			if( static_cast< unsigned char >( *at ) < 0x20 )
				continue;

			if( *at != *expected )
				return false;

			++expected;
		}

		return *expected == '\0';
	}

	bool read_byte( bit_reader_t& reader, std::uint8_t& out ) noexcept {
		unsigned value{ };

		for( unsigned bit = 0; bit < 8; ++bit ) {
			// the word is used up: load the next one, if there is one.
			if( reader.m_available <= 0 ) {
				if( !reader.m_next || reader.m_next >= reader.m_end )
					return false;

				reader.m_word      = *reader.m_next++;
				reader.m_available = 32;
			}

			// take its lowest bit.
			value |= ( reader.m_word & 1u ) << bit;
			reader.m_word >>= 1;
			--reader.m_available;
		}

		out = static_cast< std::uint8_t >( value );
		return true;
	}

	bool say_text2_text( bit_reader_t reader, char* out, std::size_t size ) noexcept {
		if( !out || !size )
			return false;

		// skip the sender's index and the chat flag.
		std::uint8_t skipped{ };
		if( !read_byte( reader, skipped ) || !read_byte( reader, skipped ) )
			return false;

		// then the text, after the format and the name.
		if( !read_string( reader, nullptr, 0 ) || !read_string( reader, nullptr, 0 ) )
			return false;

		return read_string( reader, out, size );
	}

	HideSarChat::~HideSarChat( ) {
		remove( );
	}

	bool HideSarChat::install( const portal2_modules_t& modules ) {
		if( m_instance || installed( ) )
			return false;

		const game::fixes_signatures_t* game = game::fixes( );
		if( !modules.m_client || !game || !game->chat_say_text2 )
			return false;

		// the handler is in one vtable slot only, CHudChat's (docs/re/coop_hud.md).
		void** slot = modules.m_client.unique_slot( modules.m_client.find( game->chat_say_text2 ) );
		if( !slot )
			return false;

		// the hook finds this object through m_instance, so that comes first.
		m_instance = this;

		if( !m_say_text2.install( slot, reinterpret_cast< void* >( &SayText2 ) ) ) {
			m_instance = nullptr;
			return false;
		}

		return true;
	}

	void HideSarChat::remove( ) {
		m_say_text2.remove( );

		if( m_instance == this )
			m_instance = nullptr;
	}

	bool HideSarChat::hides( const sdk::bf_read& message ) const noexcept {
		// read from a copy, so the game's own handler starts where it would.
		bit_reader_t reader{ };
		reader.m_word      = message.m_nInBufWord;
		reader.m_available = message.m_nBitsAvail;
		reader.m_next      = message.m_pDataIn;
		reader.m_end       = message.m_pBufferEnd;

		char text[ max_text ]{ };

		return say_text2_text( reader, text, sizeof( text ) ) && sar_chat_line( text );
	}

	void P2SR_THISCALL_HOOK HideSarChat::SayText2( void* self P2SR_EDX, sdk::bf_read* message ) {
		HideSarChat* hide     = m_instance;
		const auto   original = hide ? hide->m_say_text2.previous< say_text2_fn_t >( ) : nullptr;
		if( !original )
			return;

		// everything that isn't SAR's goes on to the chat.
		if( !hide->m_enabled.load( std::memory_order_relaxed ) || !message || !hide->hides( *message ) ) {
			original( self, message );
			return;
		}

		// one line for the whole session, which the game tests read: the console stays free of SAR's traffic.
		if( hide->m_hidden.fetch_add( 1, std::memory_order_relaxed ) == 0 )
			console_detail( "[p2sr] hide_sar_chat: a SourceAutoRecord sync line came in and was kept out of the chat; "
			                "later ones are hidden without a line\n" );
	}

}
