#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

// BLAKE3, the hash the moderators' Plugin Demo Data format records every loaded library with. one thread and
// 32-byte output only: what a demo needs.
namespace p2sr {
	using blake3_digest_t = std::array< std::uint8_t, 32 >;

	// a running hash: update with the bytes in order, then finish once.
	class Blake3 {
	public:
		Blake3( ) noexcept;

		void            update( const void* data, std::size_t size ) noexcept;
		blake3_digest_t finish( ) noexcept;

	private:
		using words_t = std::array< std::uint32_t, 8 >;

		void compress_block( bool last ) noexcept;
		void push_chunk( const words_t& chaining ) noexcept;

		// the chunk being hashed: its chaining value, the block waiting and how many blocks of it were
		// compressed.
		words_t                        m_chaining{ };
		std::array< std::uint8_t, 64 > m_block{ };
		std::size_t                    m_block_used{ };
		std::size_t                    m_blocks_done{ };  // in this chunk
		std::uint64_t                  m_chunk{ };        // the chunk's index

		// the chaining values of finished subtrees, one per set bit of the
		// chunk count: enough for 2^54 chunks.
		std::array< words_t, 54 > m_stack{ };
		std::size_t               m_stack_size{ };
	};

	// the digest as 64 lowercase hex digits.
	std::string blake3_hex( const blake3_digest_t& digest );

	// a text's first 16 hex digits: enough to tell one from another.
	std::string short_blake3( const std::string& text );

	// the hash of a whole file, read in pieces; false when it can't be
	// opened or read.
	bool file_blake3( const std::string& path, blake3_digest_t& digest );
}
