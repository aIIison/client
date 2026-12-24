#pragma once

#include "abi.h"
#include "signature.h"

#include <atomic>

namespace p2sr {

	// a function of the game that belongs to no class, as in Function< Free< int( int slot ) > >.
	template < typename function_t >
	struct Free;

	// where one of the game's functions is, and how many of its first bytes a Hook moves. null when it wasn't found.
	template < typename function_t >
	struct function_address_t : found_signature_t {};

	// a function of the game, found by its signature. what both kinds of Function below are made of.
	template < typename function_t, typename function_fn_t >
	class FoundFunction {
	public:
		constexpr FoundFunction( find_module_fn_t module, const char* signature ) noexcept
		    : m_signature{ module, signature } {
		}

		constexpr FoundFunction( find_module_fn_t module, const char* signature,
		                         linux_signature_t linux_signature ) noexcept
		    : m_signature{ module, signature, linux_signature } {
		}

		// a function that another one calls, as in GetPlayer{ Draw.signature( ).mark( 1 ) }.
		constexpr explicit FoundFunction( const Signature& signature ) noexcept : m_signature{ signature } {
		}

		// looks for it each time, so only an install asks: a function somebody has hooked by now isn't found again.
		function_address_t< function_t > operator&( ) {
			const found_signature_t found = m_signature.find( );
			if( found )
				remember( found.m_address );

			return { found };
		}

		const Signature& signature( ) const noexcept {
			return m_signature;
		}

	protected:
		// the first call looks for it, so its module must be there by then. on any thread. null when it isn't found.
		function_fn_t function( ) {
			if( !m_looked_for.load( std::memory_order_acquire ) )
				remember( m_signature.find( ).m_address );

			return m_function.load( std::memory_order_relaxed );
		}

	private:
		// for the calls from now on, also once a hook has changed the bytes the signature looks for.
		void remember( Address function ) noexcept {
			m_function.store( function.as< function_fn_t >( ), std::memory_order_relaxed );
			m_looked_for.store( true, std::memory_order_release );
		}

		Signature                    m_signature;
		std::atomic< function_fn_t > m_function{ };
		std::atomic_bool             m_looked_for{ };
	};

	// it is called like any function, and & gives where it is, for a Hook. a call of one that isn't found does nothing
	// and returns an empty value.
	template < typename function_t >
	class Function;

	// a member function; the object is its first argument.
	template < typename return_t, typename object_t, typename... args_t >
	class Function< return_t( object_t*, args_t... ) >
	    : public FoundFunction< return_t( object_t*, args_t... ), return_t( P2SR_THISCALL* )( object_t*, args_t... ) > {
	public:
		using Function::FoundFunction::FoundFunction;

		return_t operator( )( object_t* object, args_t... arguments ) {
			const auto function = this->function( );
			return function ? function( object, arguments... ) : return_t( );
		}
	};

	template < typename return_t, typename... args_t >
	class Function< Free< return_t( args_t... ) > >
	    : public FoundFunction< Free< return_t( args_t... ) >, return_t( P2SR_CDECL* )( args_t... ) > {
	public:
		using Function::FoundFunction::FoundFunction;

		return_t operator( )( args_t... arguments ) {
			const auto function = this->function( );
			return function ? function( arguments... ) : return_t( );
		}
	};

}
