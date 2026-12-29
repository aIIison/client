#pragma once

#include "abi.h"
#include "signature.h"

#include <atomic>

namespace p2sr {

	// method_pointer_t: a pointer to a member function of the game, for one that other code leads to. the object is its
	// first argument. written by hand, a forgotten __thiscall would only crash on Windows.
	template < typename function_t >
	struct method_call_t;

	template < typename return_t, typename object_t, typename... args_t >
	struct method_call_t< return_t( object_t*, args_t... ) > {
		using pointer_t = return_t( __thiscall* )( object_t*, args_t... );
	};

	// with a format and what goes into it, a member function is called like a free one.
	template < typename return_t, typename object_t, typename... args_t >
	struct method_call_t< return_t( object_t*, args_t..., ... ) > {
		using pointer_t = return_t ( * )( object_t*, args_t..., ... );
	};

	template < typename function_t >
	using method_pointer_t = typename method_call_t< function_t >::pointer_t;

	// winapi_pointer_t: the same for a function that is called as those of Windows' own libraries are.
	template < typename function_t >
	struct winapi_call_t;

	template < typename return_t, typename... args_t >
	struct winapi_call_t< return_t( args_t... ) > {
		using pointer_t = return_t( __stdcall* )( args_t... );
	};

	template < typename function_t >
	using winapi_pointer_t = typename winapi_call_t< function_t >::pointer_t;

	// where one of the game's functions is, and how many of its first bytes a hook moves. null when it wasn't found.
	template < typename pointer_t >
	struct found_function_t : found_signature_t {};

	template < typename function_t >
	using function_address_t = found_function_t< function_t* >;

	template < typename function_t >
	using method_address_t = found_function_t< method_pointer_t< function_t > >;

	// a function of the game, found by its signature. what Function and Method below are made of.
	template < typename pointer_t >
	class FoundFunction {
	public:
		constexpr FoundFunction( find_module_fn_t module, const char* signature ) noexcept
		    : m_signature{ module, signature } {
		}

		constexpr FoundFunction( find_module_fn_t module, const char* signature_on_windows,
		                         const char* signature_on_linux ) noexcept
		    : m_signature{ module, signature_on_windows, signature_on_linux } {
		}

		// a function that another one calls, as in GetPlayer{ Draw.mark( 1 ) }.
		constexpr explicit FoundFunction( const Signature& signature ) noexcept : m_signature{ signature } {
		}

		// looks for it each time, so only an install asks: a function somebody has hooked by now isn't found again.
		found_function_t< pointer_t > operator&( ) {
			const found_signature_t found = m_signature.find( );
			if( found )
				remember( found.m_address );

			return { found };
		}

		const Signature& signature( ) const noexcept {
			return m_signature;
		}

		// what a mark in its code leads to, for a function or a variable that is found that way.
		Signature mark( std::size_t number ) const noexcept {
			return m_signature.mark( number );
		}

	protected:
		// the first call looks for it, so its module must be there by then. on any thread. null when it isn't found.
		pointer_t function( ) {
			if( !m_looked_for.load( std::memory_order_acquire ) )
				remember( m_signature.find( ).m_address );

			return m_function.load( std::memory_order_relaxed );
		}

	private:
		// for the calls from now on, also once a hook has changed the bytes the signature looks for.
		void remember( Address function ) noexcept {
			m_function.store( function.as< pointer_t >( ), std::memory_order_relaxed );
			m_looked_for.store( true, std::memory_order_release );
		}

		Signature                m_signature;
		std::atomic< pointer_t > m_function{ };
		std::atomic_bool         m_looked_for{ };
	};

	// a function that belongs to no class. it is called like any function, and & gives where it is, for a hook. a call
	// of one that isn't found does nothing and returns an empty value.
	template < typename function_t >
	class Function;

	template < typename return_t, typename... args_t >
	class Function< return_t( args_t... ) > : public FoundFunction< return_t ( * )( args_t... ) > {
	public:
		using Function::FoundFunction::FoundFunction;

		return_t operator( )( args_t... arguments ) {
			const auto function = this->function( );
			return function ? function( arguments... ) : return_t( );
		}
	};

	// one that takes a format and what goes into it. nothing calls such a one yet, so it is only there to be hooked.
	template < typename return_t, typename... args_t >
	class Function< return_t( args_t..., ... ) >
	    : public FoundFunction< return_t ( * )( args_t..., ... ) > {
	public:
		using Function::FoundFunction::FoundFunction;
	};

	// a member function, the same way; the object is its first argument.
	template < typename function_t >
	class Method;

	template < typename return_t, typename object_t, typename... args_t >
	class Method< return_t( object_t*, args_t... ) >
	    : public FoundFunction< method_pointer_t< return_t( object_t*, args_t... ) > > {
	public:
		using Method::FoundFunction::FoundFunction;

		return_t operator( )( object_t* object, args_t... arguments ) {
			const auto function = this->function( );
			return function ? function( object, arguments... ) : return_t( );
		}
	};

}
