#pragma once

#include "abi.h"
#include "address.h"

namespace p2sr {

	// one x86 stack frame, seen from its ebp: the caller's ebp is at +0, the return address at +4, the arguments
	// after it and the locals below.
	class Stack : public Address {
	public:
		P2SR_FORCEINLINE Stack( ) noexcept : Address{ } {
		}

		P2SR_FORCEINLINE Stack( Address base ) noexcept : Address{ base } {
		}

		P2SR_FORCEINLINE Stack( const void* base ) noexcept : Address{ base } {
		}

		P2SR_FORCEINLINE Address return_address( ) const noexcept {
			return m_addr ? Address{ at< std::uintptr_t >( sizeof( std::uintptr_t ) ) } : Address{ };
		}

		// the caller's frame.
		P2SR_FORCEINLINE Stack next( ) const noexcept {
			return Stack{ Address{ at< std::uintptr_t >( ) } };
		}

		// where a local variable is, offset bytes below ebp.
		P2SR_FORCEINLINE Address local( size_t offset ) const noexcept {
			return sub( static_cast< std::ptrdiff_t >( offset ) );
		}

		// where an argument is, counted from 0.
		P2SR_FORCEINLINE Address arg( size_t index ) const noexcept {
			return add( static_cast< std::ptrdiff_t >( ( index + 2 ) * sizeof( std::uintptr_t ) ) );
		}
	};
}
