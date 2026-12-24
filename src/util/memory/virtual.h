#pragma once

#include "abi.h"
#include "address.h"
#include "linux_build.h"
#include "module.h"
#include "on_linux.h"
#include "vmt.h"

namespace p2sr {

	// the entry of a virtual function in its class's method table. null for an object without one, and for a function
	// this OS doesn't have.
	template < typename function_t >
	struct slot_address_t {
		void** m_slot{ };

		explicit operator bool( ) const noexcept {
			return m_slot != nullptr;
		}

		// the function in the entry now, which may be a hook's.
		Address function( ) const noexcept {
			return Address{ m_slot ? *m_slot : nullptr };
		}

		// whether the entry and the function in it are the module's own, and the function starts with this code.
		bool starts_with( const char* code, const Module& module ) const {
			return module.contains( Address{ m_slot }, sizeof( void* ) ) && module.matches( Address{ *m_slot }, code );
		}
	};

	template < typename function_t, int slot_on_windows, int slot_on_linux = slot_on_windows >
	class Virtual;

	// a virtual function of one of the game's classes, by its slot: called like a method, and & gives its entry, for a
	// Hook. it finds its object by standing at its start: all of a class's are in one union with nothing before it,
	// which a static_assert on the class's size makes sure of. on an OS without the function, a call does nothing.
	template < typename return_t, typename... args_t, int slot_on_windows, int slot_on_linux >
	class Virtual< return_t( args_t... ), slot_on_windows, slot_on_linux > {
	public:
		return_t operator( )( [[maybe_unused]] args_t... arguments ) const {
			if constexpr( slot >= 0 )
				return call_virtual< return_t, args_t... >( object( ), slot, arguments... );
			else
				return return_t( );
		}

		slot_address_t< return_t( args_t... ) > operator&( ) const noexcept {
			if constexpr( slot >= 0 )
				return { vmt_slot( object( ), slot ) };
			else
				return { };
		}

		// whether this OS has it.
		static constexpr bool ported( ) noexcept {
			return slot >= 0;
		}

	private:
		static constexpr int slot{ os::linux_build ? slot_on_linux : slot_on_windows };

		void* object( ) const noexcept {
			return const_cast< Virtual* >( this );
		}
	};

	// one that takes a format and what goes into it. both compilers pass such a one its object as the first argument.
	template < typename return_t, typename... args_t, int slot_on_windows, int slot_on_linux >
	class Virtual< return_t( args_t..., ... ), slot_on_windows, slot_on_linux > {
	public:
		template < typename... values_t >
		return_t operator( )( args_t... arguments, values_t... values ) const {
			using function_t = return_t( P2SR_CDECL* )( void*, args_t..., ... );

			return vfunc< function_t >( object( ), slot )( object( ), arguments..., values... );
		}

		slot_address_t< return_t( args_t..., ... ) > operator&( ) const noexcept {
			return { vmt_slot( object( ), slot ) };
		}

	private:
		static constexpr int slot{ os::linux_build ? slot_on_linux : slot_on_windows };

		void* object( ) const noexcept {
			return const_cast< Virtual* >( this );
		}
	};

}
