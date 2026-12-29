#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// Ed25519 (RFC 8032) through Monocypher: keys from a 32-byte seed, signing and
// checking. Which keys to trust is the caller's business.
namespace p2sr::ed25519 {
	using seed_t       = std::array< std::uint8_t, 32 >;
	using public_key_t = std::array< std::uint8_t, 32 >;
	using signature_t  = std::array< std::uint8_t, 64 >;

	public_key_t public_key( const seed_t& seed ) noexcept;

	signature_t sign( const seed_t& seed, const std::uint8_t* message, std::size_t size ) noexcept;

	// true when signature is key's signature of message.
	bool check( const signature_t& signature, const public_key_t& key, const std::uint8_t* message,
	            std::size_t size ) noexcept;
}
