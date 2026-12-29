#pragma once

#include "stamp_format.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// one message of a demo read back: a cursor over its bytes, and what a message of the client's says.
// stamp_reading.cpp reads a whole demo with it.
namespace p2sr::demos::stamp {
	// a cursor over one message's bytes. every read is false when the message ends inside it.
	struct message_reader_t {
		const std::uint8_t* m_bytes;
		std::size_t         m_size;
		std::size_t         m_offset;

		bool byte( std::uint8_t& value ) noexcept;
		bool u32( std::uint32_t& value ) noexcept;
		bool bytes( void* out, std::size_t size ) noexcept;

		// up to the terminator, which must be inside the message.
		bool text( std::string& value );

		// a length byte, then the text.
		bool short_text( std::string& value );

		// a loaded library; and a count byte and that many of them.
		bool entry( plugin_entry_t& entry );
		bool entries( std::vector< plugin_entry_t >& out );

		bool done( ) const noexcept {
			return m_offset == m_size;
		}
	};

	// one segment of a run's result.
	struct run_segment_t {
		std::string  m_name;
		std::int32_t m_ticks;
	};

	// a run's splits (message_speedrun, SAR's 0x0a): the segments of all of them, in order.
	bool speedrun_segments( message_reader_t& reader, std::vector< run_segment_t >& segments );

	// a file's CRC-32, and its BLAKE3 as a message carries it: all zero when it couldn't be read.
	std::string crc_text( std::uint32_t crc );
	std::string digest_text( const blake3_digest_t& digest );

	// one of the client's messages, after its type byte, as an entry. false for a type this reader doesn't
	// know, or a message that doesn't read.
	bool client_entry( std::uint8_t type, message_reader_t& reader, entry_t& entry );
}
