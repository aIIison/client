#pragma once

#include "tier1/convar.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>

namespace p2sr::tests {
	// an engine CCommand as callbacks receive it: argc first, argv at 1032.
	struct fake_command_t {
		alignas( 8 ) std::uint8_t m_bytes[ sizeof( sdk::CCommand ) ]{ };

		fake_command_t( std::initializer_list< const char* > arguments ) {
			const int count = static_cast< int >( arguments.size( ) );
			std::memcpy( m_bytes, &count, sizeof( count ) );
			std::size_t index = 0;

			for( const char* argument : arguments )
				std::memcpy( m_bytes + 1032 + index++ * sizeof( const char* ), &argument, sizeof( argument ) );
		}

		const sdk::CCommand& command( ) const noexcept {
			return *reinterpret_cast< const sdk::CCommand* >( m_bytes );
		}
	};
}
