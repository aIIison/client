#pragma once

#include "demofile/demoformat.h"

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

	// one frame after the header (docs/re/engine_events.md has the layout):
	// a command byte, the tick, the split-screen slot, then per command.
	struct frame_t {
		std::uint8_t m_command;
		std::int32_t m_tick;
		std::uint8_t m_slot;

		// a packet's or sign-on's: its democmdinfo_t (else null), and the
		// newest command number the server had.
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

	// a split-screen slot's view in a packet's or sign-on's command info.
	inline sdk::democmdinfo_t::Split_t read_view( const frame_t& frame, std::size_t slot ) noexcept {
		sdk::democmdinfo_t::Split_t view;
		std::memcpy( &view, frame.m_info + slot * sizeof( view ), sizeof( view ) );

		return view;
	}

	// a packet's or sign-on's: the command info, two sequence numbers (the
	// last the server's acknowledgement) and a body.
	inline bool read_packet_frame( reader_t& reader, frame_t& frame ) noexcept {
		frame.m_info = reader.m_bytes + reader.m_offset;

		if( !reader.skip( sizeof( sdk::democmdinfo_t ) ) )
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
		case sdk::dem_signon:
		case sdk::dem_packet:
			return read_packet_frame( reader, frame );

		case sdk::dem_consolecmd:
		case sdk::dem_datatables:
		case sdk::dem_stringtables:
			return reader.read_body( frame.m_body, frame.m_body_size );

		case sdk::dem_usercmd:
		case sdk::dem_customdata:
			return reader.read( frame.m_number ) && reader.read_body( frame.m_body, frame.m_body_size );

		case sdk::dem_synctick:
		case sdk::dem_stop:
			return true;

		default:
			return false;
		}
	}

	// walks the frames from offset (the header's end) in file order, calling visit( frame ) for each; visit returns
	// false to stop there. the stop frame ends the walk unless past_stop: SourceAutoRecord's checksum, and the
	// client's, come after it. false for a file that ends inside a frame or holds an unknown command.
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
			const bool last  = frame.m_command == sdk::dem_stop && !past_stop;

			if( !go_on || last )
				return true;
		}

		return true;
	}
}
