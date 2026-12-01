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

		// an int32 length, then that many bytes.
		bool skip_body( ) noexcept {
			std::int32_t length{ };
			return read( length ) && length >= 0 && skip( static_cast< std::size_t >( length ) );
		}
	};
}
