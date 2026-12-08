#pragma once

#include "demos/demos.h"
#include "files.h"
#include "game_state.h"
#include "triggers/triggers.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

// Portal 2 demo files built byte by byte, for the areas whose tests read
// demos: the demos' header and positions and a watched demo's run
// (test_demos), and board runs replayed from a downloaded demo (test_boards).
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

	// a packet that starts with the server's tick.
	inline void add_server_packet( std::vector< std::uint8_t >& bytes, std::int32_t tick, std::uint32_t server_tick, const vector_t& origin ) {
		add_packet( bytes, 2, tick, origin, 8 );
		const std::uint64_t message = 4u | static_cast< std::uint64_t >( server_tick ) << 6;
		for( std::size_t index = 0; index < 8; ++index )
			bytes[ bytes.size( ) - 8 + index ] = static_cast< std::uint8_t >( message >> ( 8 * index ) );
	}

	// a demo whose player walks 10 units along x per tick from the
	// origin (the feet), on the floor, for 30 ticks.
	inline std::string walking_demo( const char* map ) {
		std::vector< std::uint8_t > bytes = demo_bytes( map, 30 );
		for( std::int32_t tick = 0; tick < 30; ++tick )
			add_packet( bytes, 2, tick, { static_cast< float >( tick ) * 10.0f, 0.0f, 0.0f }, 0 );
		add_frame( bytes, 7, 30 );
		return std::string( bytes.begin( ), bytes.end( ) );
	}

	// the player's own split set for a map: a load start, then zones at x 100 and 200.
	inline bool write_walk_set( const char* user_data, const char* map ) {
		const std::string text = std::string{ R"({ "version": 1, "name": "Walk", "maps": [ ")" } + map +
		                         R"(" ], "rules": [ { "name": "Start", "kind": "load", "action": "force_start" },)"
		                         R"( { "name": "Door", "kind": "zone", "center": [ 100, 0, 0 ], "size": [ 20, 200, 64 ], "angle": 0 },)"
		                         R"( { "name": "Exit", "kind": "zone", "center": [ 200, 0, 0 ], "size": [ 20, 200, 64 ], "angle": 0 } ] })";
		const std::string path = triggers::user_path( user_data, map );
		std::error_code   error;
		std::filesystem::create_directories( std::filesystem::u8path( path ).parent_path( ), error );
		return write_file( path, text );
	}
}
