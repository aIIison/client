#pragma once

#include "demos/demos.h"
#include "game_state.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

// Portal 2 demo files built byte by byte, for the areas whose tests read
// demos: the demos' header and positions (test_demos), and board runs
// replayed from a downloaded demo (test_boards).
namespace p2sr::tests {
	// a demo file's first bytes, as the game writes them.
	inline std::vector< std::uint8_t > demo_bytes( const char* map, std::int32_t ticks ) {
		std::vector< std::uint8_t > bytes( demos::header_size, 0 );
		std::memcpy( bytes.data( ), "HL2DEMO", 8 );
		const std::int32_t protocols[]{ 4, 2001 };
		std::memcpy( bytes.data( ) + 8, protocols, sizeof( protocols ) );
		std::snprintf( reinterpret_cast< char* >( bytes.data( ) ) + 16, 260, "localhost:27015" );
		std::snprintf( reinterpret_cast< char* >( bytes.data( ) ) + 16 + 260, 260, "player" );
		std::snprintf( reinterpret_cast< char* >( bytes.data( ) ) + 16 + 520, 260, "%s", map );
		std::snprintf( reinterpret_cast< char* >( bytes.data( ) ) + 16 + 780, 260, "portal2" );
		const float        seconds = static_cast< float >( ticks ) / 60.0f;
		const std::int32_t counts[]{ ticks, ticks / 2, 12345 };
		std::memcpy( bytes.data( ) + 16 + 1040, &seconds, sizeof( seconds ) );
		std::memcpy( bytes.data( ) + 16 + 1044, counts, sizeof( counts ) );
		return bytes;
	}

	// one frame: command, tick, slot.
	inline void add_frame( std::vector< std::uint8_t >& bytes, std::uint8_t command, std::int32_t tick ) {
		bytes.push_back( command );
		const auto* tick_bytes = reinterpret_cast< const std::uint8_t* >( &tick );
		bytes.insert( bytes.end( ), tick_bytes, tick_bytes + sizeof( tick ) );
		bytes.push_back( 0 );
	}

	inline void add_int( std::vector< std::uint8_t >& bytes, std::int32_t value ) {
		const auto* value_bytes = reinterpret_cast< const std::uint8_t* >( &value );
		bytes.insert( bytes.end( ), value_bytes, value_bytes + sizeof( value ) );
	}

	// a packet or sign-on frame: two command infos (the first's view
	// origin at +4), two sequence numbers, then a body of body_size bytes.
	inline void add_packet( std::vector< std::uint8_t >& bytes, std::uint8_t command, std::int32_t tick, const vector_t& origin, std::int32_t body_size ) {
		add_frame( bytes, command, tick );
		std::uint8_t info[ 2 * 76 ]{ };
		std::memcpy( info + 4, &origin, sizeof( origin ) );
		bytes.insert( bytes.end( ), info, info + sizeof( info ) );
		add_int( bytes, 1 );
		add_int( bytes, 2 );
		add_int( bytes, body_size );
		bytes.insert( bytes.end( ), static_cast< std::size_t >( body_size ), 0xAB );
	}
}
