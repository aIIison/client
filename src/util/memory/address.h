#pragma once

#include "abi.h"
#include "opcodes.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>

namespace p2sr {

	// an address in this process. null goes through every step (add( ), rel32( ), at( ) of null is null or
	// zero), so a chain needs only one check at its end.
	class Address {
	public:
		P2SR_FORCEINLINE Address( ) noexcept : m_addr{ } {
		}

		P2SR_FORCEINLINE Address( std::uintptr_t address ) noexcept : m_addr{ address } {
		}

		P2SR_FORCEINLINE Address( const void* address ) noexcept
		    : m_addr{ reinterpret_cast< std::uintptr_t >( address ) } {
		}

		template < typename t, std::enable_if_t< std::is_pointer_v< t >, int > = 0 >
		P2SR_FORCEINLINE Address( t address ) noexcept : m_addr{ reinterpret_cast< std::uintptr_t >( address ) } {
		}

		P2SR_FORCEINLINE operator bool( ) const noexcept {
			return m_addr != 0;
		}

		P2SR_FORCEINLINE operator std::uintptr_t( ) const noexcept {
			return m_addr;
		}

		P2SR_FORCEINLINE bool operator==( Address address ) const noexcept {
			return m_addr == address.m_addr;
		}

		P2SR_FORCEINLINE bool operator!=( Address address ) const noexcept {
			return m_addr != address.m_addr;
		}

		// the address as a pointer or a number.
		template < typename t = Address >
		P2SR_FORCEINLINE t as( ) const noexcept {
			if constexpr( std::is_same_v< t, Address > )
				return Address{ m_addr };
			else if constexpr( std::is_pointer_v< t > )
				return m_addr ? reinterpret_cast< t >( m_addr ) : nullptr;
			else
				return static_cast< t >( m_addr );
		}

		P2SR_FORCEINLINE Address add( std::ptrdiff_t offset ) const noexcept {
			return m_addr ? Address{ m_addr + static_cast< std::uintptr_t >( offset ) } : Address{ };
		}

		P2SR_FORCEINLINE Address sub( std::ptrdiff_t offset ) const noexcept {
			return m_addr ? Address{ m_addr - static_cast< std::uintptr_t >( offset ) } : Address{ };
		}

		// the value stored at a byte offset from here; zero for a null address.
		template < typename t = Address >
		P2SR_FORCEINLINE t at( std::ptrdiff_t offset = 0 ) const noexcept {
			static_assert( std::is_trivially_copyable_v< t >, "Address::at requires a trivial type" );

			t out{ };

			if( m_addr )
				std::memcpy( &out, add( offset ).as< const void* >( ), sizeof( out ) );

			return out;
		}

		// the value an instruction carries at a byte offset into it (an absolute address, a displacement or an
		// immediate): code bytes, never a game object's fields.
		template < typename t = Address >
		P2SR_FORCEINLINE t operand( std::ptrdiff_t offset ) const noexcept {
			return at< t >( offset );
		}

		// the value stored right here.
		template < typename t = Address >
		P2SR_FORCEINLINE t to( ) const noexcept {
			return at< t >( );
		}

		// where the relative operand at a byte offset leads: it counts from the end of its own four bytes.
		P2SR_FORCEINLINE Address rel32( std::ptrdiff_t offset = 0 ) const noexcept {
			if( !m_addr )
				return { };

			Address displacement{ add( offset ) };
			return displacement.add( sizeof( std::int32_t ) ).add( displacement.at< std::int32_t >( ) );
		}

		// the target of the direct call at this address, or null when the instruction here is anything else, so a
		// changed game build never sends a hook through an unrelated displacement.
		P2SR_FORCEINLINE Address call_target( ) const noexcept {
			return at< std::uint8_t >( ) == x86::call_rel32 ? rel32( 1 ) : Address{ };
		}

		// the same for a direct jump.
		P2SR_FORCEINLINE Address jump_target( ) const noexcept {
			return at< std::uint8_t >( ) == x86::jmp_rel32 ? rel32( 1 ) : Address{ };
		}

	protected:
		std::uintptr_t m_addr;
	};
}
