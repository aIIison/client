#pragma once

#include "abi.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>

namespace p2sr {

	// stores one native process address without losing its type.
	class Address {
	protected:
		std::uintptr_t m_addr;

	public:
		// default ctor.
		P2SR_FORCEINLINE Address( ) noexcept
		    : m_addr{ } {
		}

		// native address ctors.
		P2SR_FORCEINLINE Address( std::uintptr_t address ) noexcept
		    : m_addr{ address } {
		}
		P2SR_FORCEINLINE Address( const void* address ) noexcept
		    : m_addr{ reinterpret_cast< std::uintptr_t >( address ) } {
		}

		template < typename t, std::enable_if_t< std::is_pointer_v< t >, int > = 0 >
		P2SR_FORCEINLINE Address( t address ) noexcept
		    : m_addr{ reinterpret_cast< std::uintptr_t >( address ) } {
		}

		// native conversions.
		P2SR_FORCEINLINE operator bool( ) const noexcept {
			return m_addr != 0;
		}

		P2SR_FORCEINLINE operator std::uintptr_t( ) const noexcept {
			return m_addr;
		}

		// compare native addresses.
		P2SR_FORCEINLINE bool operator==( Address address ) const noexcept {
			return m_addr == address.m_addr;
		}

		P2SR_FORCEINLINE bool operator!=( Address address ) const noexcept {
			return m_addr != address.m_addr;
		}

		// cast the stored address.
		template < typename t = Address >
		P2SR_FORCEINLINE t as( ) const noexcept {
			if constexpr( std::is_same_v< t, Address > )
				return Address{ m_addr };
			else if constexpr( std::is_pointer_v< t > )
				return m_addr ? reinterpret_cast< t >( m_addr ) : nullptr;
			else
				return static_cast< t >( m_addr );
		}

		// add a byte offset.
		P2SR_FORCEINLINE Address add( std::ptrdiff_t offset ) const noexcept {
			return m_addr ? Address{ m_addr + static_cast< std::uintptr_t >( offset ) } : Address{ };
		}

		// subtract a byte offset.
		P2SR_FORCEINLINE Address sub( std::ptrdiff_t offset ) const noexcept {
			return m_addr ? Address{ m_addr - static_cast< std::uintptr_t >( offset ) } : Address{ };
		}

		// read a trivial value at a byte offset.
		template < typename t = Address >
		P2SR_FORCEINLINE t at( std::ptrdiff_t offset = 0 ) const noexcept {
			static_assert( std::is_trivially_copyable_v< t >, "Address::at requires a trivial type" );

			t out{ };
			if( m_addr )
				std::memcpy( &out, add( offset ).as< const void* >( ), sizeof( out ) );

			return out;
		}

		// the value an instruction carries at a byte offset into it (an
		// absolute address, a displacement or an immediate): code bytes, never
		// a game object's fields.
		template < typename t = Address >
		P2SR_FORCEINLINE t operand( std::ptrdiff_t offset ) const noexcept {
			return at< t >( offset );
		}

		// dereference the stored address.
		template < typename t = Address >
		P2SR_FORCEINLINE t to( ) const noexcept {
			return at< t >( );
		}

		// follow a signed x86 rel32 operand.
		P2SR_FORCEINLINE Address rel32( std::ptrdiff_t offset = 0 ) const noexcept {
			if( !m_addr )
				return { };

			Address displacement{ add( offset ) };
			return displacement.add( sizeof( std::int32_t ) ).add( displacement.at< std::int32_t >( ) );
		}

		// the target of the direct call (E8 rel32) at this address, or null when
		// the instruction here is anything else. failing closed keeps a changed
		// game build from sending a hook through an unrelated displacement.
		P2SR_FORCEINLINE Address call_target( ) const noexcept {
			return at< std::uint8_t >( ) == 0xe8 ? rel32( 1 ) : Address{ };
		}

		// the same for a direct jump (E9 rel32).
		P2SR_FORCEINLINE Address jump_target( ) const noexcept {
			return at< std::uint8_t >( ) == 0xe9 ? rel32( 1 ) : Address{ };
		}
	};

}
