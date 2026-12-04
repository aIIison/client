#pragma once

#include "address.h"

#include <cstdint>

namespace p2sr::sdk {

	// a field of a game entity whose place the game says itself: a networked
	// variable's table on the client, a data map on the server, or an
	// instruction that reads the field. found once, then read by type.
	template < typename value_t >
	class entity_field_t {
	public:
		entity_field_t( ) = default;

		// 0 or less: not found.
		entity_field_t( std::ptrdiff_t offset ) noexcept
		    : m_offset{ static_cast< std::int32_t >( offset ) } {
		}

		bool known( ) const noexcept {
			return m_offset > 0;
		}

		std::int32_t offset( ) const noexcept {
			return m_offset;
		}

		// only a known field of an entity that is there.
		value_t& of( void* entity ) const noexcept {
			return *Address{ entity }.add( m_offset ).as< value_t* >( );
		}

		const value_t& of( const void* entity ) const noexcept {
			return *Address{ entity }.add( m_offset ).as< const value_t* >( );
		}

	private:
		std::int32_t m_offset{ -1 };
	};

}
