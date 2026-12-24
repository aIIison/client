#include "host_swap.h"
#include "text.h"

#include <cstdio>
#include <cstring>

// the host swap's handshake messages as text: written and read.
namespace p2sr::coop {
	namespace {
		constexpr const char* step_words[]{ "ask", "accept", "decline", "cancel", "go" };
		constexpr std::size_t step_count{ sizeof( step_words ) / sizeof( step_words[ 0 ] ) };

		// a whole number from 1 to maximum, digits only.
		bool parse_id( const char* text, std::uint64_t maximum, std::uint64_t& value ) noexcept {
			if( !text || !text[ 0 ] || text[ 0 ] == '0' )
				return false;

			// digit by digit, stopping before it overflows.
			std::uint64_t result{ };
			for( const char* digit = text; *digit; ++digit ) {
				if( *digit < '0' || *digit > '9' )
					return false;

				const auto next = static_cast< std::uint64_t >( *digit - '0' );
				if( result > ( maximum - next ) / 10 )
					return false;

				result = result * 10 + next;
			}

			value = result;
			return true;
		}

		// a message's four words: the request, who asked, the step, the sender's account.
		bool parse_words( const char* const* words, swap_message_t& message ) noexcept {
			std::uint64_t request{ };
			std::uint64_t steam_id{ };
			if( !words[ 1 ] || !words[ 2 ] )
				return false;
			if( !parse_id( words[ 0 ], 0xffffffffu, request ) || !parse_id( words[ 3 ], ~std::uint64_t{ }, steam_id ) )
				return false;

			swap_message_t parsed{ };
			parsed.m_request  = static_cast< std::uint32_t >( request );
			parsed.m_steam_id = steam_id;

			// who asked?
			if( std::strcmp( words[ 1 ], "h" ) == 0 )
				parsed.m_asker = swap_asker_t::host;
			else if( std::strcmp( words[ 1 ], "g" ) == 0 )
				parsed.m_asker = swap_asker_t::guest;
			else
				return false;

			// which step is it?
			std::size_t step = 0;
			while( step < step_count && std::strcmp( words[ 2 ], step_words[ step ] ) != 0 )
				++step;

			if( step == step_count )
				return false;

			parsed.m_step = static_cast< swap_step_t >( step );

			message = parsed;
			return true;
		}

	}

	std::size_t format_swap_message( const swap_message_t& message, char separator, char* buffer,
	                                 std::size_t size ) noexcept {
		if( !buffer || size == 0 )
			return 0;

		const auto step = static_cast< std::size_t >( message.m_step );
		int        written{ -1 };

		// only a whole message is written.
		if( message.m_request && message.m_steam_id && step < step_count ) {
			const char side = message.m_asker == swap_asker_t::host ? 'h' : 'g';
			written         = std::snprintf( buffer, size, "%u%c%c%c%s%c%llu", static_cast< unsigned >( message.m_request ),

			                                 separator, side, separator, step_words[ step ], separator,
			                                 static_cast< unsigned long long >( message.m_steam_id ) );
		}

		// it doesn't fit: nothing at all.
		if( written < 0 || static_cast< std::size_t >( written ) >= size ) {
			buffer[ 0 ] = '\0';
			return 0;
		}

		return static_cast< std::size_t >( written );
	}

	bool parse_swap_line( std::int32_t count, const char* const* arguments, swap_message_t& message ) noexcept {
		return arguments && count == 4 && parse_words( arguments, message );
	}

	bool parse_swap_setting( const char* value, swap_message_t& message ) noexcept {
		// four words between dots, each copied out so the parser sees them alone.
		char        copy[ 64 ];
		const char* words[ 4 ]{ };
		if( !value || std::strlen( value ) >= sizeof( copy ) )
			return false;

		copy_text( copy, value );
		std::size_t count{ };
		char*       word = copy;

		// cut it at every dot.
		for( char* at = copy;; ++at ) {
			if( *at != '.' && *at != '\0' )
				continue;
			if( count == 4 )
				return false;

			// end the word here; the next one starts after the dot.
			const bool end   = *at == '\0';
			*at              = '\0';
			words[ count++ ] = word;
			word             = at + 1;

			if( end )
				break;
		}

		return count == 4 && parse_words( words, message );
	}
}
