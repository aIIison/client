#include "demo_positions.h"

#include "demo_reader.h"
#include "demos.h"
#include "files.h"

#include <cstring>

namespace p2sr::demos {
	namespace {
		// the frame commands of demo protocol 4.
		enum command_t : std::uint8_t {
			command_signon       = 1,
			command_packet       = 2,
			command_sync_tick    = 3,
			command_console      = 4,
			command_user_command = 5,
			command_data_tables  = 6,
			command_stop         = 7,
			command_custom_data  = 8,
			command_string_table = 9,
		};

		constexpr std::size_t command_info_bytes{ 76 };  // flags, then view origin and angles for two views
		constexpr std::size_t command_infos{ 2 };        // one per split-screen slot

		// walks the frames after the header in file order, calling
		// visit( command, tick, info ) for each packet, sign-on and sync tick
		// frame (info: a packet's or sign-on's first command info, else
		// null); visit returns false to stop there. false for a file that
		// isn't a Portal 2 demo or ends inside a frame.
		template < typename visit_t >
		bool walk_frames( const std::uint8_t* bytes, std::size_t size, visit_t&& visit ) {
			demo_header_t header{ };
			if( !parse_header( bytes, size, header ) )
				return false;

			reader_t reader{ bytes, size, header_size };
			while( reader.m_offset < reader.m_size ) {
				std::uint8_t command{ };
				std::int32_t tick{ };
				std::uint8_t slot{ };
				if( !reader.read( command ) || !reader.read( tick ) || !reader.read( slot ) )
					return false;

				switch( command ) {
				case command_signon:
				case command_packet: {
					const std::size_t info = reader.m_offset;
					if( !reader.skip( command_info_bytes * command_infos ) || !reader.skip( 8 ) || !reader.skip_body( ) )
						return false;
					if( !visit( command, tick, bytes + info ) )
						return true;
					break;
				}
				case command_sync_tick:
					if( !visit( command, tick, nullptr ) )
						return true;
					break;
				case command_console:
				case command_data_tables:
				case command_string_table:
					if( !reader.skip_body( ) )
						return false;
					break;
				case command_user_command:
				case command_custom_data:
					if( !reader.skip( 4 ) || !reader.skip_body( ) )
						return false;
					break;
				case command_stop:
					return true;
				default:
					return false;
				}
			}

			return true;
		}
	}

	bool read_positions( const std::uint8_t* bytes, std::size_t size, std::vector< demo_position_t >& positions ) {
		positions.clear( );
		return walk_frames( bytes, size, [ & ]( std::uint8_t command, std::int32_t tick, const std::uint8_t* info ) {
			if( command == command_packet && tick >= 0 ) {
				demo_position_t position{ };
				position.m_tick = tick;
				std::memcpy( &position.m_origin, info + 4, sizeof( position.m_origin ) );
				positions.push_back( position );
			}
			return true;
		} );
	}

	bool first_packet_tick( const std::uint8_t* bytes, std::size_t size, std::int32_t& tick ) {
		tick        = -1;
		bool synced = false;
		walk_frames( bytes, size, [ & ]( std::uint8_t command, std::int32_t frame_tick, const std::uint8_t* ) {
			if( command == command_sync_tick )
				synced = true;
			else if( synced && frame_tick > 0 )
				tick = frame_tick;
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
