#pragma once

#include "address.h"

namespace p2sr {

	// one x86 stack frame, seen from its ebp: the caller's ebp is at +0, the return address at +4, the arguments
	// after it and the locals below.
	class Stack : public Address {
	public:
		Stack( ) noexcept : Address{ } {
		}

		Stack( Address base ) noexcept : Address{ base } {
		}

		Stack( const void* base ) noexcept : Address{ base } {
		}

		Address return_address( ) const noexcept {
			return m_address ? Address{ at< std::uintptr_t >( sizeof( std::uintptr_t ) ) } : Address{ };
		}

		// the caller's frame.
		Stack next( ) const noexcept {
			return Stack{ Address{ at< std::uintptr_t >( ) } };
		}

		// where a local variable is, offset bytes below ebp.
		Address local( size_t offset ) const noexcept {
			return sub( static_cast< std::ptrdiff_t >( offset ) );
		}

		// where an argument is, counted from 0.
		Address arg( size_t index ) const noexcept {
			return add( static_cast< std::ptrdiff_t >( ( index + 2 ) * sizeof( std::uintptr_t ) ) );
		}
	};
}
