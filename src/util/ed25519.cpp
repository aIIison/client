#include "ed25519.h"

#include <monocypher-ed25519.h>
#include <monocypher.h>

namespace p2sr::ed25519 {
	public_key_t public_key( const seed_t& seed ) noexcept {
		// the key pair wipes the seed it is handed: a copy.
		seed_t       copy = seed;
		std::uint8_t secret[ 64 ];
		public_key_t key{ };
		crypto_ed25519_key_pair( secret, key.data( ), copy.data( ) );
		crypto_wipe( secret, sizeof( secret ) );

		return key;
	}

	signature_t sign( const seed_t& seed, const std::uint8_t* message, std::size_t size ) noexcept {
		seed_t       copy = seed;
		std::uint8_t secret[ 64 ];
		public_key_t key{ };
		signature_t  signature{ };
		crypto_ed25519_key_pair( secret, key.data( ), copy.data( ) );
		crypto_ed25519_sign( signature.data( ), secret, message, size );
		crypto_wipe( secret, sizeof( secret ) );

		return signature;
	}

	bool check( const signature_t& signature, const public_key_t& key, const std::uint8_t* message,
	            std::size_t size ) noexcept {
		return crypto_ed25519_check( signature.data( ), key.data( ), message, size ) == 0;
	}
}
