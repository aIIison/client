#include "demo_signature.h"

#include "ed25519.h"
#include "p2sr_demo_key.h"
#include "sha256.h"
#include "text.h"

// signs demos with this build's key, and says which key made a signature.
namespace p2sr::demos::signature {
	namespace {
		// the release key's public half, as 64 hex digits (docs/releasing.md, "The demo signing key").
		// its private half is only in release CI.
		constexpr const char release_public_key[]{ "780330b3149c17a306d045ddeab9eba4a482c72c39b0072febb36396a7d39668" };

		// hashed into the development key's seed: public on purpose.
		constexpr const char development_text[]{ "P2SR Client development demo key: public, never a release key" };

		// the release seed, unmasked through a volatile read so the compiler can't fold the two arrays back
		// into the plain key.
		[[maybe_unused]] seed_t release_seed( ) noexcept {
			seed_t                       seed{ };
			const volatile std::uint8_t* mask = seed_mask.data( );

			for( std::size_t index = 0; index < seed.size( ); ++index )
				seed[ index ] = static_cast< std::uint8_t >( masked_seed[ index ] ^ mask[ index ] );

			return seed;
		}
	}

	// -- the keys --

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

	namespace {
		trusted_keys_t read_trusted_keys( ) {
			trusted_keys_t trusted{ };

			// the committed release key, if there is one.
			trusted.m_has_release = parse_hex( release_public_key, sizeof( release_public_key ) - 1,
			                                   trusted.m_release.data( ), trusted.m_release.size( ) );

			// the development key's follows from its public seed.
			trusted.m_development = public_key( development_seed( ) );

			return trusted;
		}
	}

	trusted_keys_t trusted_keys( ) noexcept {
		// worked out once: deriving a public key costs a scalar multiplication.
		static const trusted_keys_t keys = read_trusted_keys( );

		return keys;
	}

	bool release_key_matches( ) noexcept {
		if constexpr( release_key ) {
			const trusted_keys_t keys = trusted_keys( );

			return keys.m_has_release && public_key( release_seed( ) ) == keys.m_release;
		}
		else {
			return true;
		}
	}

	public_key_t public_key( const seed_t& seed ) noexcept {
		return ed25519::public_key( seed );
	}

	// -- signing and checking --

	signature_t sign( const seed_t& seed, const std::uint8_t* message, std::size_t size ) noexcept {
		return ed25519::sign( seed, message, size );
	}

	bool check( const signature_t& signature, const trusted_keys_t& keys, const std::uint8_t* message, std::size_t size,
	            key_kind_t& kind ) noexcept {
		// made by a release build?
		if( keys.m_has_release && ed25519::check( signature, keys.m_release, message, size ) ) {
			kind = key_kind_t::release;
			return true;
		}

		// by any other build of the client?
		if( ed25519::check( signature, keys.m_development, message, size ) ) {
			kind = key_kind_t::development;
			return true;
		}

		return false;
	}
}
