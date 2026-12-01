#include "hide_sar_chat.h"

#include "address.h"
#include "console.h"
#include "fixes_signatures.h"

#include <cstring>

namespace p2sr {

	HideSarChat* HideSarChat::m_instance{ };

	namespace {
		// what SAR puts in front of its sync messages: the start and the
		// continuation of a message, each for blue and orange, and the reply
		// to a hello.
		constexpr const char* sar_prefixes[]{ "&^!$", "&^!%", "&^?$", "&^?%", "&^@$" };
		constexpr std::size_t sar_prefix_length{ 4 };

		// the line SAR says once it finds a partner, without its colour codes.
		constexpr const char sar_hello[]{ "Hello! I have SourceAutoRecord, a plugin mainly used for speedrunning." };

		// one string of the message: copied to out (cut to fit) when out
		// isn't null, else skipped. false when the message ends first.
		bool read_string( bit_reader_t& reader, char* out, std::size_t size ) noexcept {
			std::size_t length{ };
			for( ;; ) {
				std::uint8_t byte{ };
				if( !read_byte( reader, byte ) )
					return false;
				if( !byte )
					break;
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

		for( const char* prefix : sar_prefixes ) {
			if( std::strncmp( text, prefix, sar_prefix_length ) == 0 )
				return true;
		}

		// the hello, with the colour codes around SAR's name and any line
		// end left out.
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
			// the game loads the next word once the buffered one is used up;
			// the words end where m_next reaches m_end.
			if( reader.m_available <= 0 ) {
				if( !reader.m_next || reader.m_next >= reader.m_end )
					return false;
				reader.m_word      = *reader.m_next++;
				reader.m_available = 32;
			}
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

		// the sender's index and the chat flag, then the format and the name.
		std::uint8_t byte{ };
		return read_byte( reader, byte ) && read_byte( reader, byte ) && read_string( reader, nullptr, 0 ) && read_string( reader, nullptr, 0 ) &&
		       read_string( reader, out, size );
	}

	HideSarChat::~HideSarChat( ) {
		remove( );
	}

	bool HideSarChat::install( const portal2_modules_t& modules ) {
		const game::fixes_signatures_t* game = game::fixes( );
		if( m_instance || m_say_text2.installed( ) || !modules.m_client || !game || !game->chat_say_text2 )
			return false;

		// the handler has exactly one vtable entry: CHudChat's
		// (docs/re/coop_hud.md).
		void** slot = modules.m_client.unique_slot( modules.m_client.find( game->chat_say_text2 ) );
		if( !slot )
			return false;

		m_word      = game->bit_read_word;
		m_available = game->bit_read_available;
		m_next      = game->bit_read_next;
		m_end       = game->bit_read_end;
		m_instance  = this;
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

	// reads the message's text from a copy of the bf_read's state; a message
	// that can't be read is shown, as the game would show it.
	bool HideSarChat::hides( const void* message ) const noexcept {
		const Address      read{ message };
		const bit_reader_t reader{ read.at< std::uint32_t >( m_word ), read.at< int >( m_available ), read.at< const std::uint32_t* >( m_next ),
		                           read.at< const std::uint32_t* >( m_end ) };
		char               text[ max_text ]{ };
		return say_text2_text( reader, text, sizeof( text ) ) && sar_chat_line( text );
	}

	void P2SR_THISCALL_HOOK HideSarChat::SayText2( void* self P2SR_EDX, void* message ) {
		HideSarChat* hide     = m_instance;
		const auto   original = hide ? hide->m_say_text2.previous< say_text2_fn_t >( ) : nullptr;
		if( !original )
			return;

		if( hide->m_enabled.load( std::memory_order_relaxed ) && message ) {
			if( hide->hides( message ) ) {
				// one line for the game's whole session, so the console stays
				// free of SAR's traffic; the game tests read it.
				if( hide->m_hidden.fetch_add( 1, std::memory_order_relaxed ) == 0 )
					console_print( "[p2sr] hide_sar_chat: a SourceAutoRecord sync line came in and was kept out of the chat; later ones are hidden without a line\n" );
				return;
			}
		}

		original( self, message );
	}

}
