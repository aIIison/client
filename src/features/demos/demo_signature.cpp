#include "demo_signature.h"

#include "p2sr_demo_key.h"
#include "sha256.h"
#include "text.h"

#include <monocypher-ed25519.h>
#include <monocypher.h>

namespace p2sr::demos::signature {
	namespace {
		// the release key's public half, as 64 hex digits (docs/releasing.md,
		// "The demo signing key"). Its private half is only in release CI.
		constexpr const char release_public_key[]{ "780330b3149c17a306d045ddeab9eba4a482c72c39b0072febb36396a7d39668" };

		// hashed into the development key's seed: public on purpose.
		constexpr const char development_text[]{ "P2SR Client development demo key: public, never a release key" };

		// the release seed, unmasked through a volatile read so the
		// compiler can't fold the two arrays back into the plain key.
		[[maybe_unused]] seed_t release_seed( ) noexcept {
			seed_t                       seed{ };
			const volatile std::uint8_t* mask = seed_mask.data( );
			for( std::size_t index = 0; index < seed.size( ); ++index )
				seed[ index ] = static_cast< std::uint8_t >( masked_seed[ index ] ^ mask[ index ] );

			return seed;
		}
	}

	seed_t development_seed( ) noexcept {
		Sha256 hash;
		hash.update( development_text, sizeof( development_text ) - 1 );
		return hash.finish( );
	}

	signing_key_t build_key( ) noexcept {
		if constexpr( release_key )
			return { release_seed( ), key_kind_t::release };
		else
			return { development_seed( ), key_kind_t::development };
	}

	bool release_build( ) noexcept {
		return release_key;
	}

	trusted_keys_t trusted_keys( ) noexcept {
		// worked out once: deriving a public key costs a scalar multiplication.
		static const trusted_keys_t keys = [] {
			trusted_keys_t trusted{ };
			trusted.m_has_release = parse_hex( release_public_key, sizeof( release_public_key ) - 1, trusted.m_release.data( ), trusted.m_release.size( ) );
			trusted.m_development = public_key( development_seed( ) );
			return trusted;
		}( );

		return keys;
	}

	bool release_key_matches( ) noexcept {
		if constexpr( release_key ) {
			const trusted_keys_t keys = trusted_keys( );
			return keys.m_has_release && public_key( release_seed( ) ) == keys.m_release;
		} else {
			return true;
		}
	}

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

	bool check( const signature_t& signature, const trusted_keys_t& keys, const std::uint8_t* message, std::size_t size, key_kind_t& kind ) noexcept {
		if( keys.m_has_release && crypto_ed25519_check( signature.data( ), keys.m_release.data( ), message, size ) == 0 ) {
			kind = key_kind_t::release;
			return true;
		}
		if( crypto_ed25519_check( signature.data( ), keys.m_development.data( ), message, size ) == 0 ) {
			kind = key_kind_t::development;
			return true;
		}

		return false;
	}
}
