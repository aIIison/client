#pragma once

#include "abi.h"
#include "address.h"

namespace p2sr {

	// views one verified x86 ebp stack frame.
	class Stack : public Address {
	public:
		// default ctor.
		P2SR_FORCEINLINE Stack( ) noexcept
		    : Address{ } {
		}

		// frame ctors.
		P2SR_FORCEINLINE Stack( Address base ) noexcept
		    : Address{ base } {
		}
		P2SR_FORCEINLINE Stack( const void* base ) noexcept
		    : Address{ base } {
		}

		// get the saved return address.
		P2SR_FORCEINLINE Address ReturnAddress( ) const noexcept {
			return m_addr ? Address{ at< std::uintptr_t >( sizeof( std::uintptr_t ) ) } : Address{ };
		}

		// walk to the caller's stack frame.
		P2SR_FORCEINLINE Stack next( ) const noexcept {
			return Stack{ Address{ at< std::uintptr_t >( ) } };
		}

		// get a local variable address.
		P2SR_FORCEINLINE Address local( size_t offset ) const noexcept {
			return sub( static_cast< std::ptrdiff_t >( offset ) );
		}

		// get an argument address by index.
		P2SR_FORCEINLINE Address arg( size_t index ) const noexcept {
			return add( static_cast< std::ptrdiff_t >( ( index + 2 ) * sizeof( std::uintptr_t ) ) );
		}
	};

}
