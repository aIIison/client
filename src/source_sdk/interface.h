#pragma once

#include "address.h"
#include "virtual.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	// for a class of the game with a virtual destructor above its Virtuals: "using VirtualDtor::Virtual;" in that place.
	// GCC gives a destructor two slots and MSVC one, so each function after it is a slot later on Linux.
	class VirtualDtor {
	protected:
		template < typename function_t, int slot_on_windows, int slot_on_linux = slot_on_windows + 1 >
		using Virtual = p2sr::Virtual< function_t, slot_on_windows, slot_on_linux >;
	};

	// what every wrapper of one of the engine's objects shares: calls go through the object's own VMT. it has no data
	// of its own.
	class Interface : public VirtualDtor {
	public:
		// false for a null pointer from the engine too. the address is compared as an integer, because Clang rejects a
		// null test of this.
		bool valid( ) const noexcept {
			return reinterpret_cast< std::uintptr_t >( this ) != 0 && Address{ this }.to< void** >( );
		}

	protected:
		// the slot is the same on both systems, unless the class says it has a VirtualDtor.
		template < typename function_t, int slot_on_windows, int slot_on_linux = slot_on_windows >
		using Virtual = p2sr::Virtual< function_t, slot_on_windows, slot_on_linux >;

		// a field of the object at an offset that differs per OS, so it can't be a struct member. only the wrappers'
		// named accessors use it.
		template < typename value_t >
		value_t& field( std::ptrdiff_t offset ) noexcept {
			return *Address{ this }.add( offset ).as< value_t* >( );
		}
	};

}
