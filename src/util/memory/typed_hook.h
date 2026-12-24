#pragma once

#include "abi.h"
#include "address.h"
#include "detour.h"
#include "function.h"
#include "hook.h"
#include "module.h"
#include "virtual.h"

namespace p2sr {

	template < typename function_t >
	class Hook;

	// replaces a member function of the game with a plain function of ours, which gets the object first and calls on to
	// original( ). a Hook is static: when another tool patched the function after us, ours is still called after its
	// removal.
	template < typename return_t, typename object_t, typename... args_t >
	class Hook< return_t( object_t*, args_t... ) > {
	public:
		using callback_fn_t = return_t ( * )( object_t*, args_t... );

		Hook( ) : m_parts{ } {
		}

		// takes nothing out: at the game's exit a static may go before the feature that removes it.
		~Hook( ) {
		}

		Hook( const Hook& )            = delete;
		Hook& operator=( const Hook& ) = delete;

		// from the function's first bytes on. false, changing nothing, when it wasn't found or can't be patched.
		template < callback_fn_t callback >
		bool install( function_address_t< return_t( object_t*, args_t... ) > function ) {
			if( next( ) )
				return false;

			return m_parts.m_detour.install( function.m_function, function.m_prologue,
			                                 reinterpret_cast< void* >( &called_by_game< callback > ) );
		}

		// in its class's method table. false, changing nothing, when the table's entry or the function in it isn't in
		// the module they belong to.
		template < callback_fn_t callback >
		bool install( slot_address_t< return_t( args_t... ) > entry, const Module& module ) {
			if( next( ) || !module.contains( Address{ entry.m_slot }, sizeof( void* ) ) )
				return false;

			return module.contains( Address{ *entry.m_slot } ) &&
			       m_parts.m_method.install( entry.m_slot, reinterpret_cast< void* >( &called_by_game< callback > ) );
		}

		// false when another tool changed it after us: then it stays, and so does the way to the original.
		bool remove( ) {
			return m_parts.m_detour.remove( ) && m_parts.m_method.remove( );
		}

		bool installed( ) const noexcept {
			return m_parts.m_detour.installed( ) || m_parts.m_method.installed( );
		}

		// what the function did before. does nothing and returns an empty value once the hook is out.
		return_t original( object_t* object, args_t... arguments ) const {
			const auto function = reinterpret_cast< original_fn_t >( next( ) );
			return function ? function( object, arguments... ) : return_t( );
		}

	private:
		using original_fn_t = return_t( P2SR_THISCALL* )( object_t*, args_t... );

		// what the game calls: its calling convention outside, a plain function inside.
		template < callback_fn_t callback >
		static return_t P2SR_THISCALL_HOOK called_by_game( object_t* object P2SR_EDX, args_t... arguments ) {
			return callback( object, arguments... );
		}

		// both are set before the game can reach ours.
		void* next( ) const noexcept {
			void* const trampoline = m_parts.m_detour.trampoline( );
			return trampoline ? trampoline : m_parts.m_method.previous( );
		}

		// only the one it was installed with is used.
		struct parts_t {
			Detour  m_detour;
			VmtHook m_method;
		};

		// in a union, so that nothing destroys them.
		union {
			parts_t m_parts;
		};
	};

}
