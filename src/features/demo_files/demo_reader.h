#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

// reading a demo file's bytes; for the files in this folder only.
namespace p2sr::demos {
	// a cursor over the file that refuses to read past its end.
	struct reader_t {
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

		// -- the file --

		const std::uint8_t* m_bytes;
		std::size_t         m_size;
		std::size_t         m_offset;  // the next byte to read
	};

	// -- frames --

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
	struct frame_t {
		std::uint8_t m_command;
		std::int32_t m_tick;
		std::uint8_t m_slot;

		// a packet's or sign-on's: its first command info (else null), and
		// the newest command number the server had.
		const std::uint8_t* m_info;
		std::int32_t        m_acknowledged;

		// a user command's number, or a custom data's callback.
		std::int32_t m_number;

		// what is in it.
		const std::uint8_t* m_body;
		std::size_t         m_body_size;

		// where the frame starts in the file.
		std::size_t m_offset;
	};

	inline constexpr std::size_t command_info_bytes{ 76 };  // flags, then view origin and angles for two views
	inline constexpr std::size_t command_infos{ 2 };        // one per split-screen slot

	// a packet's or sign-on's: two command infos (the view origin at +4), two
	// sequence numbers (the last the server's acknowledgement) and a body.
	inline bool read_packet_frame( reader_t& reader, frame_t& frame ) noexcept {
		frame.m_info = reader.m_bytes + reader.m_offset;

		if( !reader.skip( command_info_bytes * command_infos ) )
			return false;

		if( !reader.skip( 4 ) || !reader.read( frame.m_acknowledged ) )
			return false;

		return reader.read_body( frame.m_body, frame.m_body_size );
	}

	// the frame that starts here; false for one cut short or an unknown command.
	inline bool read_next_frame( reader_t& reader, frame_t& frame ) noexcept {
		frame.m_offset = reader.m_offset;

		// what every frame starts with.
		if( !reader.read( frame.m_command ) || !reader.read( frame.m_tick ) || !reader.read( frame.m_slot ) )
			return false;

		// then what its command has.
		switch( frame.m_command ) {
		case command_signon:
		case command_packet:
			return read_packet_frame( reader, frame );

		case command_console:
		case command_data_tables:
		case command_string_table:
			return reader.read_body( frame.m_body, frame.m_body_size );

		case command_user_command:
		case command_custom_data:
			return reader.read( frame.m_number ) && reader.read_body( frame.m_body, frame.m_body_size );

		case command_sync_tick:
		case command_stop:
			return true;

		default:
			return false;
		}
	}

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

			if( !read_next_frame( reader, frame ) )
				return false;

			// the visitor may have seen enough, and most walks end at the stop frame.
			const bool go_on = visit( frame );
			const bool last  = frame.m_command == command_stop && !past_stop;

			if( !go_on || last )
				return true;
		}

		return true;
	}
}
