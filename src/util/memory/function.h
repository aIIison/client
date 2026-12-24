#pragma once

#include "abi.h"
#include "signature.h"

#include <cstddef>

namespace p2sr {

	// where one of the game's functions is, and how many of its first bytes a Hook moves. null when it wasn't found.
	template < typename function_t >
	struct function_address_t {
		void*       m_function{ };
		std::size_t m_prologue{ };

		explicit operator bool( ) const noexcept {
			return m_function != nullptr;
		}
	};

	template < typename function_t >
	class Function;

	// a member function of the game, found by its signature. the object is its first argument.
	//     Function< bool( CPlayer* player, int slot ) > Holds{ server, "55 8B EC 51 53 | 8B 5D 08", on_linux( "..." ) };
	//     Holds( player, 2 );    calls it, and &Holds is where it is, for a Hook
	template < typename return_t, typename object_t, typename... args_t >
	class Function< return_t( object_t*, args_t... ) > {
	public:
		constexpr Function( find_module_fn_t module, const char* signature ) noexcept
		    : m_signature{ module, signature } {
		}

		constexpr Function( find_module_fn_t module, const char* signature, linux_signature_t linux_signature ) noexcept
		    : m_signature{ module, signature, linux_signature } {
		}

		// looks for it each time, so only an install asks.
		function_address_t< return_t( object_t*, args_t... ) > operator&( ) const {
			const found_signature_t found = m_signature.find( );
			return { found.m_address.template as< void* >( ), found.m_prologue };
		}

		// the first call looks for it. one that isn't there does nothing and returns an empty value.
		return_t operator( )( object_t* object, args_t... arguments ) {
			if( !m_looked_for ) {
				m_function   = m_signature.find( ).m_address.template as< function_fn_t >( );
				m_looked_for = true;
			}

			return m_function ? m_function( object, arguments... ) : return_t( );
		}

		const Signature& signature( ) const noexcept {
			return m_signature;
		}

	private:
		using function_fn_t = return_t( P2SR_THISCALL* )( object_t*, args_t... );

		Signature     m_signature;
		function_fn_t m_function{ };
		bool          m_looked_for{ };
	};

}
