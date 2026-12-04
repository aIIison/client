#pragma once

#include "abi.h"
#include "address.h"
#include "vmt.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	// common, data-free view over a Source interface returned by CreateInterface.
	class Interface {
	public:
		// wrappers are reached through engine pointers that may be null. the
		// address is compared as an integer because Clang rejects a null test
		// of this outright.
		bool valid( ) const noexcept {
			return reinterpret_cast< std::uintptr_t >( this ) != 0 && methods( );
		}

	protected:
		// expose one engine-owned method only through a named wrapper below.
		Address method( std::size_t index ) const noexcept {
			return valid( ) ? methods( )[ index ] : Address{ };
		}

		// hooks replace a slot, while ordinary wrappers invoke its current target.
		void** method_slot( std::size_t index ) noexcept {
			return valid( ) ? methods( ) + index : nullptr;
		}

		// a field of the object at an offset that differs per OS, so it can't
		// be a struct member. only a named accessor below uses it.
		template < typename value_t >
		value_t& field( std::ptrdiff_t offset ) noexcept {
			return *Address{ this }.add( offset ).as< value_t* >( );
		}

	private:
		void** methods( ) const noexcept {
			return vmt_of( const_cast< Interface* >( this ) );
		}
	};

}
