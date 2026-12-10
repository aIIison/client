#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

// SHA-256 (FIPS 180-4): the demo signature's hash of a demo (#980), and any
// other file the client needs a strong hash of.
namespace p2sr {
	using sha256_t = std::array< std::uint8_t, 32 >;

	// a running hash: update( ) with the bytes in order, then finish( ) once.
	class Sha256 {
	public:
		Sha256( ) noexcept;

		void     update( const void* data, std::size_t size ) noexcept;
		sha256_t finish( ) noexcept;

	private:
		void block( const std::uint8_t* bytes ) noexcept;

		std::array< std::uint32_t, 8 > m_state{ };
		std::array< std::uint8_t, 64 > m_buffer{ };
		std::size_t                    m_buffered{ };
		std::uint64_t                  m_length{ };
	};

	sha256_t sha256( const void* data, std::size_t size ) noexcept;

	// a file's hash, read in pieces; false when it can't be opened or read.
	bool file_sha256( const std::string& path, sha256_t& digest );
}
