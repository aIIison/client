#pragma once

#include "stamp_format.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// a list in a demo's data that may take several messages.
namespace p2sr::demos::stamp {
	// items as a message of type first, then of type more, each with a count byte and as many items as fit.
	template < typename item_t >
	std::vector< MessageWriter > counted_messages( message_t first_type, message_t more_type,
	                                               const std::vector< item_t >& items,
	                                               std::size_t ( *size_of )( const item_t& ) noexcept,
	                                               void ( *put )( MessageWriter&, const item_t& ) noexcept ) {
		std::vector< MessageWriter > messages;
		std::size_t                  next = 0;

		do {
			MessageWriter out = message( messages.empty( ) ? first_type : more_type );

			// how many of the next items fit after the count byte?
			const std::size_t first = next;
			std::size_t       count = 0;
			std::size_t       room  = max_message - out.size( ) - 1;

			while( next < items.size( ) && count < 255 && size_of( items[ next ] ) <= room ) {
				room -= size_of( items[ next ] );
				++next;
				++count;
			}

			// the count, then those items.
			out.byte( static_cast< std::uint8_t >( count ) );

			for( std::size_t index = first; index < next; ++index )
				put( out, items[ index ] );

			messages.push_back( out );

			// an item too big for any message makes one that isn't ok, so the demo says that it is missing.
			if( count == 0 && next < items.size( ) ) {
				put( out, items[ next++ ] );
				messages.push_back( out );
			}
		} while( next < items.size( ) );

		return messages;
	}
}
