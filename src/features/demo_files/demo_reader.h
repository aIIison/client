#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

// reading a demo file's bytes; for the files in this folder only.
namespace p2sr::demos {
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

		// a 260-byte string; false without a terminator inside it.
		bool read_string( char ( &out )[ 260 ] ) noexcept {
			return read( out ) && std::memchr( out, '\0', sizeof( out ) ) != nullptr;
		}

		// an int32 length, then that many bytes; body points at them.
		bool read_body( const std::uint8_t*& body, std::size_t& length ) noexcept {
			std::int32_t size{ };
			if( !read( size ) || size < 0 )
				return false;
			body   = m_bytes + m_offset;
			length = static_cast< std::size_t >( size );
			return skip( length );
		}
	};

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

	// one frame after the header (docs/re/engine_events.md has the layout):
	// a command byte, the tick, the split-screen slot, then per command.
	// packets and sign-on data carry two command infos (76 bytes each, the
	// view origin at +4), two sequence numbers (the last the server's
	// acknowledgement of the newest command it has had) and a length-prefixed
	// body; custom data and user commands an int (the callback, the command's
	// number) and a body.
	struct frame_t {
		std::uint8_t        m_command;
		std::int32_t        m_tick;
		std::uint8_t        m_slot;
		const std::uint8_t* m_info;          // a packet's or sign-on's first command info, else null
		std::int32_t        m_acknowledged;  // a packet's or sign-on's: the newest command number the server had
		std::int32_t        m_number;
		const std::uint8_t* m_body;
		std::size_t         m_body_size;
		std::size_t         m_offset;  // where the frame starts in the file
	};

	inline constexpr std::size_t command_info_bytes{ 76 };  // flags, then view origin and angles for two views
	inline constexpr std::size_t command_infos{ 2 };        // one per split-screen slot

	// walks the frames from offset (the header's end) in file order,
	// calling visit( frame ) for each; visit returns false to stop there.
	// the stop frame ends the walk unless past_stop: SourceAutoRecord's
	// checksum, and the client's, come after it. false for a file that ends
	// inside a frame or holds an unknown command.
	template < typename visit_t >
	bool walk_frames( const std::uint8_t* bytes, std::size_t size, std::size_t offset, bool past_stop,
	                  visit_t&& visit ) {
		reader_t reader{ bytes, size, offset };
		while( reader.m_offset < reader.m_size ) {
			frame_t frame{ };
			frame.m_offset = reader.m_offset;
			if( !reader.read( frame.m_command ) || !reader.read( frame.m_tick ) || !reader.read( frame.m_slot ) )
				return false;

			switch( frame.m_command ) {
			case command_signon:
			case command_packet:
				frame.m_info = bytes + reader.m_offset;
				if( !reader.skip( command_info_bytes * command_infos ) || !reader.skip( 4 ) ||
				    !reader.read( frame.m_acknowledged ) || !reader.read_body( frame.m_body, frame.m_body_size ) )
					return false;
				break;
			case command_sync_tick:
				break;
			case command_console:
			case command_data_tables:
			case command_string_table:
				if( !reader.read_body( frame.m_body, frame.m_body_size ) )
					return false;
				break;
			case command_user_command:
			case command_custom_data:
				if( !reader.read( frame.m_number ) || !reader.read_body( frame.m_body, frame.m_body_size ) )
					return false;
				break;
			case command_stop:
				if( !past_stop ) {
					visit( frame );
					return true;
				}
				break;
			default:
				return false;
			}
			if( !visit( frame ) )
				return true;
		}

		return true;
	}
}
