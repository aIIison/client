#include "stamp_format.h"

#include "clock.h"
#include "demo_reader.h"
#include "demos.h"
#include "files.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace p2sr::demos::stamp {
	namespace {
		// what the reader calls a message it shows no fields of.
		const char* message_label( std::uint8_t type ) noexcept {
			switch( type ) {
			case message_timescale:
				return "timescale";
			case message_entity_input:
			case message_entity_input_slot:
				return "entity input";
			case message_portal_placement:
				return "portal placement";
			case message_cm_flags:
				return "cm flags";
			case message_crouch_fly:
				return "crouch fly";
			case message_wait_run:
			case message_hwait_run:
				return "wait";
			case message_entity_serial:
				return "entity serial";
			case message_frametime:
				return "frame time";
			case message_queued_command:
				return "queued command";
			case message_vpk_checksum:
				return "vpk checksum";
			case message_speedrun_id:
				return "speedrun id";
			default:
				return nullptr;
			}
		}

		// a cursor over one message's bytes after its type.
		struct message_reader_t {
			const std::uint8_t* m_bytes;
			std::size_t         m_size;
			std::size_t         m_offset;

			bool u32( std::uint32_t& value ) noexcept {
				if( m_size - m_offset < 4 )
					return false;
				value = static_cast< std::uint32_t >( m_bytes[ m_offset ] ) | static_cast< std::uint32_t >( m_bytes[ m_offset + 1 ] ) << 8 |
				        static_cast< std::uint32_t >( m_bytes[ m_offset + 2 ] ) << 16 | static_cast< std::uint32_t >( m_bytes[ m_offset + 3 ] ) << 24;
				m_offset += 4;
				return true;
			}

			// up to the terminator, which must be inside the message.
			bool text( std::string& value ) noexcept {
				const auto* start = m_bytes + m_offset;
				const auto* end   = static_cast< const std::uint8_t* >( std::memchr( start, '\0', m_size - m_offset ) );
				if( !end )
					return false;
				value.assign( reinterpret_cast< const char* >( start ), static_cast< std::size_t >( end - start ) );
				m_offset += static_cast< std::size_t >( end - start ) + 1;
				return true;
			}
		};

		std::string hex( std::uint32_t value ) {
			char text[ 12 ]{ };
			std::snprintf( text, sizeof( text ), "%08x", static_cast< unsigned >( value ) );
			return text;
		}

		// a run's splits as "name ticks, name ticks; total N".
		bool speedrun_text( message_reader_t& reader, std::string& out ) {
			std::uint32_t splits{ };
			std::int64_t  total{ };
			if( !reader.u32( splits ) || splits > 4096 )
				return false;
			for( std::uint32_t split = 0; split < splits; ++split ) {
				std::string   name;
				std::uint32_t segments{ };
				if( !reader.text( name ) || !reader.u32( segments ) || segments > 4096 )
					return false;
				for( std::uint32_t segment = 0; segment < segments; ++segment ) {
					std::string   segment_name;
					std::uint32_t ticks{ };
					if( !reader.text( segment_name ) || !reader.u32( ticks ) )
						return false;
					out += ( out.empty( ) ? "" : ", " ) + segment_name + " " + std::to_string( static_cast< std::int32_t >( ticks ) );
					total += static_cast< std::int32_t >( ticks );
				}
			}
			out += ( out.empty( ) ? "total " : "; total " ) + std::to_string( total ) + " ticks";

			return true;
		}

		// one custom data body (cursor, type, message) into report.
		void read_message( const frame_t& frame, report_t& report ) {
			if( frame.m_number != 0 || frame.m_body_size <= cursor_bytes ) {
				// the radial menu's own cursor (8 bytes) or another callback.
				if( frame.m_number != 0 || frame.m_body_size != cursor_bytes )
					++report.m_unknown;
				return;
			}

			const std::uint8_t* data = frame.m_body + cursor_bytes;
			const std::size_t   size = frame.m_body_size - cursor_bytes;
			message_reader_t    reader{ data, size, 1 };
			entry_t             entry{ frame.m_tick, static_cast< message_t >( data[ 0 ] ), { }, { }, false };
			bool                read = true;
			switch( data[ 0 ] ) {
			case message_variable:
				read = reader.text( entry.m_name ) && reader.text( entry.m_value );
				break;
			case message_timestamp:
				if( size == 8 ) {
					char text[ 40 ]{ };
					std::snprintf( text, sizeof( text ), "%04u-%02u-%02u %02u:%02u:%02u UTC", static_cast< unsigned >( data[ 1 ] | data[ 2 ] << 8 ), data[ 3 ] + 1u, data[ 4 ], data[ 5 ],
					               data[ 6 ], data[ 7 ] );
					entry.m_name  = "timestamp";
					entry.m_value = text;
				} else {
					read = false;
				}
				break;
			case message_file_checksum:
			case message_vscript_checksum: {
				std::uint32_t crc{ };
				read          = reader.u32( crc ) && reader.text( entry.m_name );
				entry.m_value = hex( crc );
				break;
			}
			case message_pause: {
				std::uint32_t ticks{ };
				read          = reader.u32( ticks );
				entry.m_name  = "pause";
				entry.m_value = std::to_string( ticks ) + " ticks" + ( size > 5 && data[ 5 ] ? ", timed" : "" );
				break;
			}
			case message_speedrun_time:
			case message_speedrun_reset:
				entry.m_name = data[ 0 ] == message_speedrun_time ? "finished" : "reset";
				read         = speedrun_text( reader, entry.m_value );
				break;
			case message_signed_checksum:
				report.m_sar_signature = true;
				return;
			case message_checksum:
				// read with the file's end below.
				return;
			case message_entity_input:
			case message_queued_command: {
				const char* label = message_label( data[ 0 ] );
				entry.m_name      = label;
				read              = reader.text( entry.m_value );
				break;
			}
			default:
				if( const char* label = message_label( data[ 0 ] ) )
					entry.m_name = label;
				else
					read = false;
				break;
			}

			if( read )
				report.m_entries.push_back( std::move( entry ) );
			else
				++report.m_unknown;
		}
	}

	MessageWriter::MessageWriter( message_t type ) noexcept {
		byte( type );
	}

	void MessageWriter::byte( std::uint8_t value ) noexcept {
		if( m_size >= m_bytes.size( ) ) {
			m_full = true;
			return;
		}
		m_bytes[ m_size++ ] = value;
	}

	void MessageWriter::u16( std::uint16_t value ) noexcept {
		byte( static_cast< std::uint8_t >( value ) );
		byte( static_cast< std::uint8_t >( value >> 8 ) );
	}

	void MessageWriter::u32( std::uint32_t value ) noexcept {
		u16( static_cast< std::uint16_t >( value ) );
		u16( static_cast< std::uint16_t >( value >> 16 ) );
	}

	void MessageWriter::text( const char* value ) noexcept {
		for( const char* character = value ? value : ""; *character; ++character )
			byte( static_cast< std::uint8_t >( *character ) );
		byte( 0 );
	}

	MessageWriter variable( const char* name, const char* value ) noexcept {
		MessageWriter message{ message_variable };
		message.text( name );
		message.text( value );
		return message;
	}

	MessageWriter timestamp( std::int64_t unix_time ) noexcept {
		int                year{ };
		unsigned           month{ }, day{ };
		const std::int64_t days    = ( unix_time >= 0 ? unix_time : unix_time - 86399 ) / 86400;
		const std::int64_t seconds = unix_time - days * 86400;
		civil_date( days, year, month, day );

		// the month counts from 0, as C's struct tm does.
		MessageWriter message{ message_timestamp };
		message.u16( static_cast< std::uint16_t >( year ) );
		message.byte( static_cast< std::uint8_t >( month - 1 ) );
		message.byte( static_cast< std::uint8_t >( day ) );
		message.byte( static_cast< std::uint8_t >( seconds / 3600 ) );
		message.byte( static_cast< std::uint8_t >( seconds / 60 % 60 ) );
		message.byte( static_cast< std::uint8_t >( seconds % 60 ) );
		return message;
	}

	MessageWriter file_checksum( std::uint32_t crc, const char* path ) noexcept {
		MessageWriter message{ message_file_checksum };
		message.u32( crc );
		message.text( path );
		return message;
	}

	MessageWriter pause( std::uint32_t ticks, bool timed ) noexcept {
		MessageWriter message{ message_pause };
		message.u32( ticks );
		message.byte( timed ? 1 : 0 );
		return message;
	}

	MessageWriter speedrun( bool finished, const segment_t* segments, std::size_t count ) noexcept {
		MessageWriter message{ finished ? message_speedrun_time : message_speedrun_reset };
		message.u32( static_cast< std::uint32_t >( count ) );
		for( std::size_t index = 0; index < count; ++index ) {
			message.text( segments[ index ].m_name );
			message.u32( 1 );
			message.text( segments[ index ].m_name );
			message.u32( static_cast< std::uint32_t >( segments[ index ].m_ticks ) );
		}
		// the rules' version, then none.
		message.u32( 1 );
		message.u32( 0 );
		return message;
	}

	void timer_text( char* out, std::size_t size, const char* event, std::int64_t unix_milliseconds, const char* fields ) noexcept {
		if( !out || size == 0 )
			return;

		const std::int64_t unix_time = unix_milliseconds >= 0 ? unix_milliseconds / 1000 : ( unix_milliseconds - 999 ) / 1000;
		const std::int64_t days      = ( unix_time >= 0 ? unix_time : unix_time - 86399 ) / 86400;
		const std::int64_t seconds   = unix_time - days * 86400;
		int                year{ };
		unsigned           month{ }, day{ };
		civil_date( days, year, month, day );
		std::snprintf( out, size, "%s %04d-%02u-%02u %02u:%02u:%02u.%03u UTC%s%s", event ? event : "", year, month, day, static_cast< unsigned >( seconds / 3600 ),
		               static_cast< unsigned >( seconds / 60 % 60 ), static_cast< unsigned >( seconds % 60 ), static_cast< unsigned >( unix_milliseconds - unix_time * 1000 ),
		               fields && fields[ 0 ] ? " " : "", fields ? fields : "" );
	}

	std::array< std::uint8_t, checksum_frame_size > checksum_frame( std::uint32_t demo_crc, std::uint32_t client_crc ) noexcept {
		std::array< std::uint8_t, checksum_frame_size > frame{ };
		std::size_t                                     at  = 0;
		const auto                                      put = [ & ]( std::uint32_t value ) {
            for( int shift = 0; shift < 32; shift += 8 )
                frame[ at++ ] = static_cast< std::uint8_t >( value >> shift );
		};
		// custom data at tick -1, slot 0, callback 0; the cursor is -1, -1
		// (it never plays: it comes after the stop).
		frame[ at++ ] = command_custom_data;
		put( 0xffffffffu );
		frame[ at++ ] = 0;
		put( 0 );
		put( static_cast< std::uint32_t >( cursor_bytes + 9 ) );
		put( 0xffffffffu );
		put( 0xffffffffu );
		frame[ at++ ] = message_checksum;
		put( demo_crc );
		put( client_crc );
		return frame;
	}

	bool seal_file( const std::string& path, std::uint32_t client_crc ) {
		std::uint32_t crc{ };
		if( !file_crc32( path, crc ) )
			return false;

		const auto    frame = checksum_frame( crc, client_crc );
		std::ofstream file{ std::filesystem::u8path( path ), std::ios::binary | std::ios::app };
		return file && file.write( reinterpret_cast< const char* >( frame.data( ) ), static_cast< std::streamsize >( frame.size( ) ) );
	}

	bool read( const std::uint8_t* bytes, std::size_t size, report_t& report ) {
		report = { };
		demo_header_t header{ };
		if( !parse_header( bytes, size, header ) )
			return false;

		// the snapshot is what the recording's first messages hold; anything
		// at a later tick is a change.
		bool         started{ };
		std::int32_t start_tick{ };
		report.m_demo = walk_frames( bytes, size, header_size, true, [ & ]( const frame_t& frame ) {
			if( frame.m_command != command_custom_data )
				return true;

			const std::size_t before = report.m_entries.size( );
			read_message( frame, report );
			if( report.m_entries.size( ) > before && frame.m_tick >= 0 ) {
				if( !started ) {
					started    = true;
					start_tick = frame.m_tick;
				}
				report.m_entries.back( ).m_change = frame.m_tick > start_tick;
			}
			return true;
		} );

		// the checksum is the file's last 31 bytes, read from there so an
		// edit that breaks the frames still fails it.
		if( size >= header_size + checksum_frame_size ) {
			const std::uint8_t* tail = bytes + size - checksum_frame_size;
			message_reader_t    reader{ tail, checksum_frame_size, 6 };
			std::uint32_t       callback{ }, length{ };
			reader.u32( callback );
			reader.u32( length );
			if( tail[ 0 ] == command_custom_data && callback == 0 && length == cursor_bytes + 9 && tail[ 14 + cursor_bytes ] == message_checksum ) {
				reader.m_offset = 14 + cursor_bytes + 1;
				reader.u32( report.m_stored_crc );
				reader.u32( report.m_client_crc );
				report.m_computed_crc = crc32( bytes, size - checksum_frame_size );
				report.m_checksum     = report.m_computed_crc == report.m_stored_crc ? checksum_t::valid : checksum_t::invalid;
			}
		}

		return report.m_demo;
	}

	bool read_file( const std::string& path, report_t& report ) {
		std::string bytes;
		if( !p2sr::read_file( path, bytes, 512 * 1024 * 1024 ) ) {
			report = { };
			return false;
		}

		return read( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ), report );
	}

	const entry_t* find( const report_t& report, const char* name ) noexcept {
		for( auto entry = report.m_entries.rbegin( ); entry != report.m_entries.rend( ); ++entry ) {
			if( entry->m_type == message_variable && name && entry->m_name == name )
				return &*entry;
		}

		return nullptr;
	}
}
