#pragma once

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
		Address( ) noexcept : m_address{ } {
		}

		Address( std::uintptr_t address ) noexcept : m_address{ address } {
		}

		Address( const void* address ) noexcept
		    : m_address{ reinterpret_cast< std::uintptr_t >( address ) } {
		}

		template < typename t, std::enable_if_t< std::is_pointer_v< t >, int > = 0 >
		Address( t address ) noexcept : m_address{ reinterpret_cast< std::uintptr_t >( address ) } {
		}

		operator bool( ) const noexcept {
			return m_address != 0;
		}

		operator std::uintptr_t( ) const noexcept {
			return m_address;
		}

		bool operator==( Address address ) const noexcept {
			return m_address == address.m_address;
		}

		bool operator!=( Address address ) const noexcept {
			return m_address != address.m_address;
		}

		// the address as a pointer or a number.
		template < typename t = Address >
		t as( ) const noexcept {
			if constexpr( std::is_same_v< t, Address > )
				return Address{ m_address };
			else if constexpr( std::is_pointer_v< t > )
				return m_address ? reinterpret_cast< t >( m_address ) : nullptr;
			else
				return static_cast< t >( m_address );
		}

		Address add( std::ptrdiff_t offset ) const noexcept {
			return m_address ? Address{ m_address + static_cast< std::uintptr_t >( offset ) } : Address{ };
		}

		Address sub( std::ptrdiff_t offset ) const noexcept {
			return m_address ? Address{ m_address - static_cast< std::uintptr_t >( offset ) } : Address{ };
		}

		// the value stored at a byte offset from here; zero for a null address.
		template < typename t = Address >
		t at( std::ptrdiff_t offset = 0 ) const noexcept {
			static_assert( std::is_trivially_copyable_v< t >, "Address::at requires a trivial type" );

			t out{ };

			if( m_address )
				std::memcpy( &out, add( offset ).as< const void* >( ), sizeof( out ) );

			return out;
		}

		// the value an instruction carries at a byte offset into it (an absolute address, a displacement or an
		// immediate): code bytes, never a game object's fields.
		template < typename t = Address >
		t operand( std::ptrdiff_t offset ) const noexcept {
			return at< t >( offset );
		}

		// the value stored right here.
		template < typename t = Address >
		t to( ) const noexcept {
			return at< t >( );
		}

		// where the relative operand at a byte offset leads: it counts from the end of its own four bytes.
		Address rel32( std::ptrdiff_t offset = 0 ) const noexcept {
			if( !m_address )
				return { };

			Address displacement{ add( offset ) };
			return displacement.add( sizeof( std::int32_t ) ).add( displacement.at< std::int32_t >( ) );
		}

		// the target of the direct call at this address, or null when the instruction here is anything else, so a
		// changed game build never sends a hook through an unrelated displacement.
		Address call_target( ) const noexcept {
			return at< std::uint8_t >( ) == x86::call_rel32 ? rel32( 1 ) : Address{ };
		}

	protected:
		std::uintptr_t m_address;
	};
}
