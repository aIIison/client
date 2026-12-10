#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

// SHA-256 (FIPS 180-4) for the client's own checks: which mods are the
// build's first-party ones (#979), and anything else that needs a hash
// nobody can steer, unlike CRC-32 (files.h).
namespace p2sr {
	using sha256_digest_t = std::array< std::uint8_t, 32 >;

	// a running hash: update with the bytes in order, then finish once.
	class Sha256 {
	public:
		Sha256( ) noexcept;

		void            update( const void* data, std::size_t size ) noexcept;
		sha256_digest_t finish( ) noexcept;

	private:
		void block( const std::uint8_t* data ) noexcept;

		std::array< std::uint32_t, 8 > m_state{ };
		std::array< std::uint8_t, 64 > m_buffer{ };
		std::uint64_t                  m_length{ };  // bytes hashed so far
		std::size_t                    m_used{ };    // bytes waiting in m_buffer
	};

	// the digest as 64 lowercase hex digits.
	std::string sha256_hex( const sha256_digest_t& digest );

	// the hash of a block of bytes, as hex.
	std::string sha256_hex( const void* data, std::size_t size );

	// the hash of a whole file, as hex, read in pieces; false, with hex
	// empty, when it can't be opened or read.
	bool file_sha256( const std::string& path, std::string& hex );
}
