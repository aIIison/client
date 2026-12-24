#pragma once

#include "signature.h"

namespace p2sr {

	// a variable of the game, found by a signature whose [ ] is around its address.
	template < typename value_t >
	class Global {
	public:
		constexpr Global( find_module_fn_t module, const char* signature ) noexcept : m_signature{ module, signature } {
		}

		constexpr Global( find_module_fn_t module, const char* signature_on_windows,
		                  const char* signature_on_linux ) noexcept
		    : m_signature{ module, signature_on_windows, signature_on_linux } {
		}

		// one that a function uses besides others, as in player{ Disconnect.mark( 1 ) }.
		constexpr explicit Global( const Signature& signature ) noexcept : m_signature{ signature } {
		}

		// where it is; null when it isn't found or isn't in its module. it looks each time, so only an install asks.
		value_t* operator&( ) const {
			const Address found = m_signature.find( ).m_address;
			return m_signature.module( ).contains( found, sizeof( value_t ) ) ? found.as< value_t* >( ) : nullptr;
		}

		const Signature& signature( ) const noexcept {
			return m_signature;
		}

	private:
		Signature m_signature;
	};

}
