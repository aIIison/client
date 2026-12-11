#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// the client's demo signature (#980): Ed25519 (RFC 8032) through Monocypher.
// A release build signs with the release key, compiled in from the release
// workflow's secret (cmake/demo_key.cmake); every other build signs with the
// development key, whose seed is the SHA-256 of public text, so anyone can
// make one and a demo it signs never counts as signed. The release key ships
// inside the binary: this stops casual editing, not someone who digs the key
// out, the same limit SourceAutoRecord's signature has (docs/verification.md).
namespace p2sr::demos::signature {
	using seed_t       = std::array< std::uint8_t, 32 >;
	using public_key_t = std::array< std::uint8_t, 32 >;
	using signature_t  = std::array< std::uint8_t, 64 >;

	// which key made, or checks out, a signature.
	enum class key_kind_t : std::uint8_t {
		development,
		release,
	};

	struct signing_key_t {
		seed_t     m_seed;
		key_kind_t m_kind;
	};

	// the keys a demo's signature is checked against.
	struct trusted_keys_t {
		public_key_t m_release;
		bool         m_has_release;  // false until the maintainer commits one
		public_key_t m_development;
	};

	// the development key's seed.
	seed_t development_seed( ) noexcept;

	// this build's signing key: the release key when the build has one.
	signing_key_t build_key( ) noexcept;

	// this build signs with the release key.
	bool release_build( ) noexcept;

	// the committed release public key, when there is one, and the
	// development key's.
	trusted_keys_t trusted_keys( ) noexcept;

	// true unless this build has a release key whose public key isn't the
	// committed one: the release workflow's tests fail on a mismatched secret.
	bool release_key_matches( ) noexcept;

	public_key_t public_key( const seed_t& seed ) noexcept;

	signature_t sign( const seed_t& seed, const std::uint8_t* message, std::size_t size ) noexcept;

	// the key that made signature over message, or false for none of them.
	bool check( const signature_t& signature, const trusted_keys_t& keys, const std::uint8_t* message, std::size_t size, key_kind_t& kind ) noexcept;
}
