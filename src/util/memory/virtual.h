#pragma once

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

		// whether the entry and the function in it are the module's own, and the function starts with this code.
		bool starts_with( const char* code, const Module& module ) const {
			return module.contains( Address{ m_slot }, sizeof( void* ) ) && module.matches( Address{ *m_slot }, code );
		}
	};

	template < typename function_t, int slot_on_windows, int slot_on_linux = slot_on_windows >
	class Virtual;

	// a virtual function of one of the game's classes, by its slot: called like a method, and & gives its entry, for a
	// Hook. it holds no data, and all of a class's stand in one union at the object's start, which is how each finds
	// its object. so nothing goes before them, which a static_assert that the class has size 1 makes sure of. on the OS
	// that doesn't have the function, a call does nothing and returns an empty value.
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

}
