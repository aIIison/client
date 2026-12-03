#include "demo_positions.h"

#include "demo_reader.h"
#include "demos.h"
#include "files.h"

#include <cstring>

namespace p2sr::demos {
	namespace {
		// the frames of a Portal 2 demo, from after its header.
		template < typename visit_t >
		bool walk_demo( const std::uint8_t* bytes, std::size_t size, visit_t&& visit ) {
			demo_header_t header{ };
			return parse_header( bytes, size, header ) && walk_frames( bytes, size, header_size, false, visit );
		}
	}

	bool read_positions( const std::uint8_t* bytes, std::size_t size, std::vector< demo_position_t >& positions ) {
		positions.clear( );
		return walk_demo( bytes, size, [ & ]( const frame_t& frame ) {
			if( frame.m_command == command_packet && frame.m_tick >= 0 ) {
				demo_position_t position{ };
				position.m_tick = frame.m_tick;
				std::memcpy( &position.m_origin, frame.m_info + 4, sizeof( position.m_origin ) );
				positions.push_back( position );
			}
			return true;
		} );
	}

	bool first_packet_tick( const std::uint8_t* bytes, std::size_t size, std::int32_t& tick ) {
		tick        = -1;
		bool synced = false;
		walk_demo( bytes, size, [ & ]( const frame_t& frame ) {
			if( frame.m_command == command_sync_tick )
				synced = true;
			else if( synced && frame.m_tick > 0 && ( frame.m_command == command_packet || frame.m_command == command_signon ) )
				tick = frame.m_tick;
			return tick < 0;
		} );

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

	bool read_positions_file( const std::string& path, std::vector< demo_position_t >& positions ) {
		std::string bytes;
		if( !read_file( path, bytes ) ) {
			positions.clear( );
			return false;
		}
		return read_positions( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ), positions );
	}
}
