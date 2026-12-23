#include "demo_positions.h"

#include "demo_bits.h"
#include "demo_messages.h"
#include "demo_reader.h"
#include "demos/demos.h"
#include "files.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>

// where the recording player was on each tick of a demo, and which of the server's ticks its packets hold.
namespace p2sr::demos {
	namespace {
		constexpr std::size_t message_type_bits{ 6 };
		// the sign-on starts with the server's text, then its info
		// (docs/re/ghost.md): how many bits lead up to the player's slot.
		constexpr std::size_t bits_before_slot{ 162 };
		// how much of a file has the sign-on for sure.
		constexpr std::size_t server_info_reach{ 128 * 1024 };

		// the frames of a Portal 2 demo, from after its header.
		template < typename visit_t >
		bool walk_demo( const std::uint8_t* bytes, std::size_t size, visit_t&& visit ) {
			demo_header_t header{ };
			return parse_header( bytes, size, header ) && walk_frames( bytes, size, header_size, false, visit );
		}

		// what the walks below do with each frame: true goes on to the next one.

		bool take_position( const frame_t& frame, std::vector< demo_position_t >& positions ) {
			if( frame.m_command != command_packet || frame.m_tick < 0 )
				return true;

			demo_position_t position{ };
			position.m_tick = frame.m_tick;
			std::memcpy( &position.m_origin, frame.m_info + 4, sizeof( position.m_origin ) );

			positions.push_back( position );

			return true;
		}

		// the robot whose game made the sign-on, by its player's slot.
		robot_t signon_robot( const frame_t& frame ) noexcept {
			message_bits_t message{ frame.m_body, frame.m_body_size * 8, 0 };
			std::uint32_t  type = message.read( message_type_bits );

			// pass the server's texts.
			while( type == net_print && message.m_at < message.m_bits ) {
				while( message.read( 8 ) != 0 ) {
				}

				type = message.read( message_type_bits );
			}

			// then its info: the player's slot, and how many there can be.
			if( type != net_server_info )
				return robot_t::none;

			message.skip( bits_before_slot );

			const std::uint32_t slot    = message.read( 8 );
			const std::uint32_t players = message.read( 8 );

			if( players != 2 || slot >= 2 )
				return robot_t::none;

			return slot == 0 ? robot_t::blue : robot_t::orange;
		}

		// the first sign-on frame says whose demo it is.
		bool take_robot( const frame_t& frame, robot_t& robot ) noexcept {
			if( frame.m_command != command_signon )
				return true;

			robot = signon_robot( frame );

			return false;
		}

		// the first tick message's tick goes to the context.
		bool find_tick( void* context, const net_message_t& message ) {
			if( message.m_type != net_tick )
				return true;

			*static_cast< std::int32_t* >( context ) = static_cast< std::int32_t >( message.m_tick );

			return false;
		}

		// the server's tick in a packet, also when a text or a sound comes before it.
		bool any_server_tick( const frame_t& frame, std::int32_t& tick ) {
			std::int32_t found{ -1 };

			if( frame.m_command == command_packet )
				walk_messages( frame.m_body, frame.m_body_size, &find_tick, &found );

			if( found < 0 )
				return false;

			tick = found;

			return true;
		}

		bool keep_last_tick( const frame_t& frame, std::int32_t& last ) {
			any_server_tick( frame, last );
			return true;
		}

		// every: also a tick behind another message.
		bool take_server_tick( const frame_t& frame, bool every, std::vector< server_tick_t >& ticks ) {
			if( frame.m_tick < 0 )
				return true;

			server_tick_t tick{ };
			tick.m_tick         = frame.m_tick;
			tick.m_acknowledged = frame.m_acknowledged;

			bool found = packet_server_tick( frame, tick.m_server );

			if( !found && every )
				found = any_server_tick( frame, tick.m_server );

			if( found )
				ticks.push_back( tick );

			return true;
		}

		// the first packet after the sync gives tick.
		bool before_first_packet( const frame_t& frame, bool& synced, std::int32_t& tick ) noexcept {
			if( frame.m_command == command_sync_tick ) {
				synced = true;
				return true;
			}

			const bool packet = frame.m_command == command_packet || frame.m_command == command_signon;

			if( !synced || !packet || frame.m_tick <= 0 )
				return true;

			tick = frame.m_tick;

			return false;
		}
	}

	// -- positions --

	bool read_positions( const std::uint8_t* bytes, std::size_t size, std::vector< demo_position_t >& positions ) {
		positions.clear( );

		return walk_demo( bytes, size, [ & ]( const frame_t& frame ) { return take_position( frame, positions ); } );
	}

	bool read_positions_file( const std::string& path, std::vector< demo_position_t >& positions ) {
		std::string bytes;

		if( !read_file( path, bytes ) ) {
			positions.clear( );
			return false;
		}

		return read_positions( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ), positions );
	}

	void keep_run( std::vector< demo_position_t >& positions, std::int32_t final_ticks ) {
		if( !positions.empty( ) && final_ticks > 0 )
			keep_run_from( positions, positions.back( ).m_tick - final_ticks );
	}

	void keep_run_from( std::vector< demo_position_t >& positions, std::int32_t start ) {
		if( positions.empty( ) || start > positions.back( ).m_tick )
			return;

		// a demo that starts late waits at its first position.
		const std::int32_t late = positions.front( ).m_tick - start;

		if( late > 0 && late <= max_late_start )
			positions.insert( positions.begin( ), { start, positions.front( ).m_origin } );

		if( late >= 0 )
			return;

		// one that starts early loses what comes before the run.
		const auto first =
		    std::find_if( positions.begin( ), positions.end( ),
		                  [ start ]( const demo_position_t& position ) { return position.m_tick > start; } );

		positions.erase( positions.begin( ), first - 1 );
		positions.front( ).m_tick = start;
	}

	// -- whose demo it is --

	robot_t recorded_robot( const std::uint8_t* bytes, std::size_t size ) {
		robot_t robot{ robot_t::none };
		walk_demo( bytes, size, [ & ]( const frame_t& frame ) { return take_robot( frame, robot ); } );

		return robot;
	}

	robot_t recorded_robot_file( const std::string& path ) {
		std::ifstream file{ std::filesystem::u8path( path ), std::ios::binary };
		std::string   bytes( server_info_reach, '\0' );

		file.read( bytes.data( ), static_cast< std::streamsize >( bytes.size( ) ) );

		return recorded_robot( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ),
		                       static_cast< std::size_t >( file.gcount( ) ) );
	}

	// -- the server's ticks --

	bool packet_server_tick( const frame_t& frame, std::int32_t& tick ) noexcept {
		message_bits_t message{ frame.m_body, frame.m_body_size * 8, 0 };

		if( frame.m_command != command_packet || message.read( message_type_bits ) != net_tick )
			return false;

		tick = static_cast< std::int32_t >( message.read( 32 ) );

		return true;
	}

	void read_server_ticks( const std::uint8_t* bytes, std::size_t size, std::vector< server_tick_t >& ticks,
	                        bool every ) {
		ticks.clear( );
		walk_demo( bytes, size, [ & ]( const frame_t& frame ) { return take_server_tick( frame, every, ticks ); } );
	}

	void read_server_ticks_file( const std::string& path, std::vector< server_tick_t >& ticks ) {
		std::string bytes;

		if( read_file( path, bytes ) )
			read_server_ticks( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ), ticks );
		else
			ticks.clear( );
	}

	std::int32_t last_server_tick( const std::uint8_t* bytes, std::size_t size ) {
		std::int32_t last{ -1 };
		walk_demo( bytes, size, [ & ]( const frame_t& frame ) { return keep_last_tick( frame, last ); } );

		return last;
	}

	std::int32_t demo_tick_at( const std::vector< server_tick_t >& ticks, std::int32_t server_tick ) noexcept {
		std::int32_t found{ -1 };
		std::int32_t nearest{ };

		for( const server_tick_t& tick : ticks ) {
			const std::int32_t distance = std::abs( tick.m_server - server_tick );

			// is it the first, or nearer than those before?
			if( found < 0 || distance < nearest ) {
				found   = tick.m_tick;
				nearest = distance;
			}
		}

		return found;
	}

	bool first_packet_tick( const std::uint8_t* bytes, std::size_t size, std::int32_t& tick ) {
		tick = -1;

		bool synced{ };
		walk_demo( bytes, size, [ & ]( const frame_t& frame ) { return before_first_packet( frame, synced, tick ); } );

		return tick > 0;
	}

	bool first_packet_tick_file( const std::string& path, std::int32_t& tick ) {
		std::string bytes;

		if( !read_file( path, bytes ) ) {
			tick = -1;
			return false;
		}

		return first_packet_tick( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ), tick );
	}
}
