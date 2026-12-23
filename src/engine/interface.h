#pragma once

#include "abi.h"
#include "address.h"
#include "vmt.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	// what every wrapper of one of the engine's objects shares: calls go through the object's own VMT. it has no data
	// of its own.
	class Interface {
	public:
		// false for a null pointer from the engine too. the address is compared as an integer, because Clang rejects a
		// null test of this.
		bool valid( ) const noexcept {
			return reinterpret_cast< std::uintptr_t >( this ) != 0 && methods( );
		}

	protected:
		// what is in one slot now, a hook included. only the wrappers' named methods call it.
		Address method( std::size_t index ) const noexcept {
			return valid( ) ? methods( )[ index ] : Address{ };
		}

		// the slot itself, for a hook to replace.
		void** method_slot( std::size_t index ) noexcept {
			return valid( ) ? methods( ) + index : nullptr;
		}

		// a field of the object at an offset that differs per OS, so it can't be a struct member. only the wrappers'
		// named accessors use it.
		template < typename value_t >
		value_t& field( std::ptrdiff_t offset ) noexcept {
			return *Address{ this }.add( offset ).as< value_t* >( );
		}

	private:
		void** methods( ) const noexcept {
			return Address{ this }.to< void** >( );
		}
	};

}
