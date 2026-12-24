#pragma once

#include "abi.h"
#include "address.h"
#include "detour.h"
#include "function.h"
#include "hook.h"
#include "module.h"
#include "return_address.h"
#include "virtual.h"

#include <cstdint>
#include <vector>

namespace p2sr {

	// what both kinds of Hook below are made of: one change in the game, and the way to what was there.
	class HookedFunction {
	public:
		HookedFunction( ) : m_parts{ } {
		}

		// takes nothing out: at the game's exit a static may go before the feature that removes it.
		~HookedFunction( ) {
		}

		HookedFunction( const HookedFunction& )            = delete;
		HookedFunction& operator=( const HookedFunction& ) = delete;

		// false when another tool changed it after us: then it stays, and so does the way to the original.
		bool remove( ) {
			if( !m_parts.m_detour.remove( ) || !m_parts.m_method.remove( ) || !m_parts.m_call.remove( ) )
				return false;

			m_parts.m_called = nullptr;
			return true;
		}

		bool installed( ) const noexcept {
			return m_parts.m_detour.installed( ) || m_parts.m_method.installed( ) || m_parts.m_call.installed( );
		}

	protected:
		// from the function's first bytes on.
		bool replace_function( const found_signature_t& function, void* ours ) {
			return !next( ) && m_parts.m_detour.install( function.m_address.as< void* >( ), function.m_prologue, ours );
		}

		// in a method table of that module.
		bool replace_entry( void** entry, const Module& module, void* ours ) {
			return module.contains( Address{ entry }, sizeof( void* ) ) && replace_entry( entry, ours );
		}

		// in any method table.
		bool replace_entry( void** entry, void* ours ) {
			return !next( ) && *entry && m_parts.m_method.install( entry, ours );
		}

		// at one direct call.
		bool replace_call( const marked_code_t& call, void* ours ) {
			const Address target = call.m_start.call_target( );
			if( next( ) || !target )
				return false;

			// the call as it stands there.
			const auto* const                 bytes = call.m_start.as< const std::uint8_t* >( );
			const std::vector< std::uint8_t > expected( bytes, bytes + call.m_size );

			m_parts.m_called = target.as< void* >( );
			if( m_parts.m_call.install( call.m_start.as< void* >( ), expected, ours ) )
				return true;

			m_parts.m_called = nullptr;
			return false;
		}

		// what was there before. each is set before the game can reach ours.
		void* next( ) const noexcept {
			if( m_parts.m_called )
				return m_parts.m_called;

			void* const trampoline = m_parts.m_detour.trampoline( );
			return trampoline ? trampoline : m_parts.m_method.previous( );
		}

	private:
		// only the one it was installed with is used.
		struct parts_t {
			Detour        m_detour;
			VmtHook       m_method;
			CallSitePatch m_call;
			void*         m_called{ };  // the function that call goes to
		};

		// in a union, so that nothing destroys them.
		union {
			parts_t m_parts;
		};
	};

	// replaces a function of the game with a plain function of ours, which calls on to original( ). a Hook is static:
	// when another tool patched the function after us, ours is still called after its removal.
	template < typename function_t >
	class Hook;

	// a member function's callback gets the object first.
	template < typename return_t, typename object_t, typename... args_t >
	class Hook< return_t( object_t*, args_t... ) > : public HookedFunction {
	public:
		using address_t          = function_address_t< return_t( object_t*, args_t... ) >;
		using entry_t            = slot_address_t< return_t( args_t... ) >;
		using callback_fn_t      = return_t ( * )( object_t*, args_t... );
		using callback_from_fn_t = return_t ( * )( const void* caller, object_t*, args_t... );

		// from the function's first bytes on. false, changing nothing, when it wasn't found or can't be patched.
		template < callback_fn_t callback >
		bool install( const address_t& function ) {
			return replace_function( function, reinterpret_cast< void* >( &called_by_game< callback > ) );
		}

		// in its class's method table. false, changing nothing, when the table's entry or the function in it isn't in
		// the module they belong to.
		template < callback_fn_t callback >
		bool install( entry_t entry, const Module& module ) {
			return unhooked( entry, module ) && install_on_top< callback >( entry, module );
		}

		// the same for a table whose entry somebody may have hooked before us: ours calls on to theirs.
		template < callback_fn_t callback >
		bool install_on_top( entry_t entry, const Module& module ) {
			return replace_entry( entry.m_slot, module, reinterpret_cast< void* >( &called_by_game< callback > ) );
		}

		// in the method table that an object has now, which another plugin may have put there as a copy of its class's:
		// only the function in it has to be the module's.
		template < callback_fn_t callback >
		bool install_in_object( entry_t entry, const Module& module ) {
			return entry && module.contains( entry.function( ) ) &&
			       replace_entry( entry.m_slot, reinterpret_cast< void* >( &called_by_game< callback > ) );
		}

		// the same when that plugin may have put a function of its own in it: ours calls on to theirs.
		template < callback_fn_t callback >
		bool install_on_top_in_object( entry_t entry ) {
			return entry && replace_entry( entry.m_slot, reinterpret_cast< void* >( &called_by_game< callback > ) );
		}

		// the same with a callback that also gets where the game's call of it returns to.
		template < callback_from_fn_t callback >
		bool install_with_caller( entry_t entry, const Module& module ) {
			return unhooked( entry, module ) &&
			       replace_entry( entry.m_slot, module, reinterpret_cast< void* >( &called_from< callback > ) );
		}

		// in the method table too, for a function that was found and is in exactly one entry of its module.
		template < callback_fn_t callback >
		bool install_in_table( const address_t& function, const Module& module ) {
			return install< callback >( entry_t{ module.unique_slot( function.m_address ) }, module );
		}

		// at one direct call of the function, by the mark around it: its other calls stay as they are. false, changing
		// nothing, when there is no call.
		template < callback_fn_t callback >
		bool install_at_call( const marked_code_t& call ) {
			return replace_call( call, reinterpret_cast< void* >( &called_by_game< callback > ) );
		}

		// what the function did before. does nothing and returns an empty value once the hook is out.
		return_t original( object_t* object, args_t... arguments ) const {
			const auto function = reinterpret_cast< original_fn_t >( next( ) );
			return function ? function( object, arguments... ) : return_t( );
		}

	private:
		using original_fn_t = function_pointer_t< return_t( object_t*, args_t... ) >;

		static bool unhooked( entry_t entry, const Module& module ) {
			return module.contains( Address{ entry.m_slot }, sizeof( void* ) ) &&
			       module.contains( Address{ *entry.m_slot } );
		}

		// what the game calls: its calling convention outside, a plain function inside.
		template < callback_fn_t callback >
		static return_t P2SR_THISCALL_HOOK called_by_game( object_t* object P2SR_EDX, args_t... arguments ) {
			return callback( object, arguments... );
		}

		template < callback_from_fn_t callback >
		static return_t P2SR_THISCALL_HOOK called_from( object_t* object P2SR_EDX, args_t... arguments ) {
			return callback( P2SR_RETURN_ADDRESS( ), object, arguments... );
		}
	};

	// a function that belongs to no class is called as a plain one of ours is.
	template < typename return_t, typename... args_t >
	class Hook< Free< return_t( args_t... ) > > : public HookedFunction {
	public:
		using callback_fn_t = function_pointer_t< Free< return_t( args_t... ) > >;

		// from the function's first bytes on. false, changing nothing, when it wasn't found or can't be patched.
		template < callback_fn_t callback >
		bool install( const function_address_t< Free< return_t( args_t... ) > >& function ) {
			return replace_function( function, reinterpret_cast< void* >( callback ) );
		}

		// at one direct call of the function, by the mark around it. false, changing nothing, when there is no call.
		template < callback_fn_t callback >
		bool install_at_call( const marked_code_t& call ) {
			return replace_call( call, reinterpret_cast< void* >( callback ) );
		}

		// what the function did before. does nothing and returns an empty value once the hook is out.
		return_t original( args_t... arguments ) const {
			const auto function = reinterpret_cast< callback_fn_t >( next( ) );
			return function ? function( arguments... ) : return_t( );
		}
	};

	// one that takes a format and what goes into it. the callback puts the text together, and the original gets it
	// finished: original( "%s", text ).
	template < typename return_t, typename... args_t >
	class Hook< Free< return_t( args_t..., ... ) > > : public HookedFunction {
	public:
		using callback_fn_t = function_pointer_t< Free< return_t( args_t..., ... ) > >;

		// from the function's first bytes on. false, changing nothing, when it wasn't found or can't be patched.
		template < callback_fn_t callback >
		bool install( const function_address_t< Free< return_t( args_t..., ... ) > >& function ) {
			return replace_function( function, reinterpret_cast< void* >( callback ) );
		}

		// what the function did before. does nothing and returns an empty value once the hook is out.
		template < typename... values_t >
		return_t original( args_t... arguments, values_t... values ) const {
			const auto function = reinterpret_cast< callback_fn_t >( next( ) );
			return function ? function( arguments..., values... ) : return_t( );
		}
	};

	// a member function that does so; the callback gets the object first.
	template < typename return_t, typename object_t, typename... args_t >
	class Hook< return_t( object_t*, args_t..., ... ) > : public HookedFunction {
	public:
		using entry_t       = slot_address_t< return_t( args_t..., ... ) >;
		using callback_fn_t = function_pointer_t< return_t( object_t*, args_t..., ... ) >;

		// in its class's method table, whose entry somebody may have hooked before us: ours calls on to theirs. false,
		// changing nothing, when the entry isn't in the module it belongs to.
		template < callback_fn_t callback >
		bool install_on_top( entry_t entry, const Module& module ) {
			return replace_entry( entry.m_slot, module, reinterpret_cast< void* >( callback ) );
		}

		// what the function did before. does nothing and returns an empty value once the hook is out.
		template < typename... values_t >
		return_t original( object_t* object, args_t... arguments, values_t... values ) const {
			const auto function = reinterpret_cast< callback_fn_t >( next( ) );
			return function ? function( object, arguments..., values... ) : return_t( );
		}
	};

	// a function of Windows that the game keeps a pointer to.
	template < typename return_t, typename... args_t >
	class Hook< WinApi< return_t( args_t... ) > > : public HookedFunction {
	public:
		using callback_fn_t = return_t ( * )( args_t... );
		using function_fn_t = function_pointer_t< WinApi< return_t( args_t... ) > >;

		// the module's own pointer. false, changing nothing, when it isn't in the module or is null.
		template < callback_fn_t callback >
		bool install( function_fn_t* pointer, const Module& module ) {
			return replace_entry( reinterpret_cast< void** >( pointer ), module,
			                      reinterpret_cast< void* >( &called_by_game< callback > ) );
		}

		// what the function did before. does nothing and returns an empty value once the hook is out.
		return_t original( args_t... arguments ) const {
			const auto function = reinterpret_cast< function_fn_t >( next( ) );
			return function ? function( arguments... ) : return_t( );
		}

	private:
		template < callback_fn_t callback >
		static return_t P2SR_STDCALL called_by_game( args_t... arguments ) {
			return callback( arguments... );
		}
	};

}
