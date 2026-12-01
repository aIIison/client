#include "demo_positions.h"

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

		// a cursor over the file that refuses to read past its end.
		struct reader_t {
			const std::uint8_t* m_bytes;
			std::size_t         m_size;
			std::size_t         m_offset;

			bool skip( std::size_t count ) noexcept {
				if( count > m_size - m_offset )
					return false;
				m_offset += count;
				return true;
			}

			template < typename value_t >
			bool read( value_t& value ) noexcept {
				if( sizeof( value_t ) > m_size - m_offset )
					return false;
				std::memcpy( &value, m_bytes + m_offset, sizeof( value_t ) );
				m_offset += sizeof( value_t );
				return true;
			}

			// an int32 length, then that many bytes.
			bool skip_body( ) noexcept {
				std::int32_t length{ };
				return read( length ) && length >= 0 && skip( static_cast< std::size_t >( length ) );
			}
		};
	}

	bool read_positions( const std::uint8_t* bytes, std::size_t size, std::vector< demo_position_t >& positions ) {
		positions.clear( );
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
				if( command == command_packet && tick >= 0 ) {
					demo_position_t position{ };
					position.m_tick = tick;
					std::memcpy( &position.m_origin, bytes + info + 4, sizeof( position.m_origin ) );
					positions.push_back( position );
				}
				break;
			}
			case command_sync_tick:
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

	bool read_positions_file( const std::string& path, std::vector< demo_position_t >& positions ) {
		std::string bytes;
		if( !read_file( path, bytes ) ) {
			positions.clear( );
			return false;
		}
		return read_positions( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ), positions );
	}
}
