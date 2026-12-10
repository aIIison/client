#include "stamp_format.h"

#include "clock.h"
#include "demo_reader.h"
#include "demos.h"
#include "files.h"
#include "sha256.h"
#include "text.h"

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

		// a frame's head and cursor: custom data at tick -1, slot 0,
		// callback 0, the cursor -1, -1 (it never plays: it comes after the
		// stop).
		constexpr std::size_t frame_head_size{ 1 + 4 + 1 + 4 + 4 + cursor_bytes };

		void put_u32( std::uint8_t* out, std::uint32_t value ) noexcept {
			for( int shift = 0; shift < 32; shift += 8 )
				*out++ = static_cast< std::uint8_t >( value >> shift );
		}

		void frame_head( std::uint8_t* out, std::size_t message_size ) noexcept {
			out[ 0 ] = command_custom_data;
			put_u32( out + 1, 0xffffffffu );
			out[ 5 ] = 0;
			put_u32( out + 6, 0 );
			put_u32( out + 10, static_cast< std::uint32_t >( cursor_bytes + message_size ) );
			put_u32( out + 14, 0xffffffffu );
			put_u32( out + 18, 0xffffffffu );
		}

		void append_frame( std::vector< std::uint8_t >& out, const MessageWriter& message ) {
			const std::size_t start = out.size( );
			out.resize( start + frame_head_size + message.size( ) );
			frame_head( out.data( ) + start, message.size( ) );
			std::memcpy( out.data( ) + start + frame_head_size, message.data( ), message.size( ) );
		}

		// what the signature signs: signed_text, the offset where the fields
		// start, the client binaries' checksum the checksum frame carries,
		// the demo's hash before the fields, then the fields' frames.
		std::vector< std::uint8_t > signed_message( const std::uint8_t* bytes, std::uint32_t offset, std::uint32_t client_crc, const std::uint8_t* fields, std::size_t fields_size ) {
			Sha256 running;
			running.update( bytes, offset );
			const sha256_digest_t       hash = running.finish( );
			std::vector< std::uint8_t > message( signed_text, signed_text + sizeof( signed_text ) );
			const std::size_t           at = message.size( );
			message.resize( at + 8 );
			put_u32( message.data( ) + at, offset );
			put_u32( message.data( ) + at + 4, client_crc );
			message.insert( message.end( ), hash.begin( ), hash.end( ) );
			message.insert( message.end( ), fields, fields + fields_size );
			return message;
		}

		// a field's value, short enough for one message.
		std::string field( const std::string& value ) {
			return value.size( ) > 1900 ? value.substr( 0, 1900 ) : value;
		}

		// the signature in front of the checksum: report.m_signed, and the
		// fields it covers into report.m_sealed. the offset where they
		// start, or size when the demo has no signature that holds.
		std::size_t read_signature( const std::uint8_t* bytes, std::size_t size, const signature::trusted_keys_t& keys, report_t& report ) {
			if( size < header_size + checksum_frame_size + signature_frame_size )
				return size;

			// the signature frame is there when its head or its name is: a
			// changed byte in either is an edit, not a demo without one.
			const std::size_t at = size - checksum_frame_size - signature_frame_size;
			std::uint8_t      head[ frame_head_size + 1 ]{ };
			frame_head( head, signature_frame_size - frame_head_size );
			head[ frame_head_size ] = message_variable;
			const bool head_found   = std::memcmp( bytes + at, head, sizeof( head ) ) == 0;
			const bool name_found   = std::memcmp( bytes + at + sizeof( head ), signature_entry, std::strlen( signature_entry ) + 1 ) == 0;
			if( !head_found && !name_found )
				return size;

			// the checksum must hold and its frame be exactly the one a seal
			// writes, so no byte after the signature can change either.
			report.m_signed     = signed_t::invalid;
			const auto checksum = checksum_frame( report.m_stored_crc, report.m_client_crc );
			if( !head_found || !name_found || report.m_checksum != checksum_t::valid || std::memcmp( bytes + size - checksum.size( ), checksum.data( ), checksum.size( ) ) != 0 )
				return size;

			// "1 <offset> <signature>"
			const char*            value = reinterpret_cast< const char* >( bytes + at + sizeof( head ) + std::strlen( signature_entry ) + 1 );
			std::uint8_t           offset_bytes[ 4 ]{ };
			signature::signature_t signature{ };
			if( value[ 0 ] != '1' || value[ 1 ] != ' ' || value[ 10 ] != ' ' || value[ signature_value_size ] != '\0' || !parse_hex( value + 2, 8, offset_bytes, sizeof( offset_bytes ) ) ||
			    !parse_hex( value + 11, signature.size( ) * 2, signature.data( ), signature.size( ) ) )
				return size;
			const std::uint32_t offset = static_cast< std::uint32_t >( offset_bytes[ 0 ] ) << 24 | static_cast< std::uint32_t >( offset_bytes[ 1 ] ) << 16 |
			                             static_cast< std::uint32_t >( offset_bytes[ 2 ] ) << 8 | offset_bytes[ 3 ];
			if( offset < header_size || offset > at )
				return size;

			// the fields: variable messages only, up to the signature.
			std::vector< entry_t > sealed;
			bool                   fields = true;
			const bool             walked = walk_frames( bytes, at, offset, true, [ & ]( const frame_t& frame ) {
                message_reader_t reader{ frame.m_body, frame.m_body_size, cursor_bytes + 1 };
                entry_t          entry{ frame.m_tick, message_variable, { }, { }, false };
                fields = fields && frame.m_command == command_custom_data && frame.m_number == 0 && frame.m_body_size > cursor_bytes &&
                         frame.m_body[ cursor_bytes ] == message_variable && reader.text( entry.m_name ) && reader.text( entry.m_value );
                if( fields )
                    sealed.push_back( std::move( entry ) );
                return fields;
            } );
			if( !walked || !fields )
				return size;

			const std::vector< std::uint8_t > message = signed_message( bytes, offset, report.m_client_crc, bytes + offset, at - offset );
			signature::key_kind_t             kind{ };
			if( !signature::check( signature, keys, message.data( ), message.size( ), kind ) )
				return size;

			report.m_signed = kind == signature::key_kind_t::release ? signed_t::release : signed_t::development;
			report.m_sealed = std::move( sealed );
			return offset;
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
		frame_head( frame.data( ), 9 );
		frame[ frame_head_size ] = message_checksum;
		put_u32( frame.data( ) + frame_head_size + 1, demo_crc );
		put_u32( frame.data( ) + frame_head_size + 5, client_crc );
		return frame;
	}

	std::vector< std::uint8_t > seal( const std::uint8_t* bytes, std::size_t size, const seal_fields_t& fields, const signature::signing_key_t& key, std::uint32_t client_crc ) {
		std::vector< std::uint8_t > tail;
		const auto                  offset = static_cast< std::uint32_t >( size );
		append_frame( tail, variable( build_entry, key.m_kind == signature::key_kind_t::release ? "release" : "development" ) );
		append_frame( tail, variable( badge_entry, field( fields.m_badge ).c_str( ) ) );
		append_frame( tail, variable( badge_reasons_entry, field( fields.m_badge_reasons ).c_str( ) ) );
		append_frame( tail, variable( test_mode_entry, field( fields.m_test_mode ).c_str( ) ) );
		append_frame( tail, variable( mods_entry, field( fields.m_mods ).c_str( ) ) );

		const std::vector< std::uint8_t > message   = signed_message( bytes, offset, client_crc, tail.data( ), tail.size( ) );
		const signature::signature_t      signature = signature::sign( key.m_seed, message.data( ), message.size( ) );
		char                              value[ signature_value_size + 1 ]{ };
		std::snprintf( value, sizeof( value ), "1 %08x %s", static_cast< unsigned >( offset ), hex_text( signature.data( ), signature.size( ) ).c_str( ) );
		append_frame( tail, variable( signature_entry, value ) );

		const auto frame = checksum_frame( crc32( tail.data( ), tail.size( ), crc32( bytes, size ) ), client_crc );
		tail.insert( tail.end( ), frame.begin( ), frame.end( ) );
		return tail;
	}

	bool seal_file( const std::string& path, std::uint32_t client_crc, const seal_fields_t& fields ) {
		std::string bytes;
		if( !p2sr::read_file( path, bytes, 512 * 1024 * 1024 ) )
			return false;

		signature::signing_key_t          key  = signature::build_key( );
		const std::vector< std::uint8_t > tail = seal( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ), fields, key, client_crc );
		key.m_seed                             = { };
		std::ofstream file{ std::filesystem::u8path( path ), std::ios::binary | std::ios::app };
		return file && file.write( reinterpret_cast< const char* >( tail.data( ) ), static_cast< std::streamsize >( tail.size( ) ) );
	}

	bool read( const std::uint8_t* bytes, std::size_t size, report_t& report, const signature::trusted_keys_t& keys ) {
		report = { };

		// the checksum is the file's last 31 bytes, read from there so an
		// edit that breaks the frames, or the header, still fails it.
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
		// the signature in front of it; the fields it covers are read
		// there, not as entries.
		const std::size_t sealed = read_signature( bytes, size, keys, report );
		demo_header_t     header{ };
		if( !parse_header( bytes, size, header ) )
			return false;

		// the snapshot is what the recording's first messages hold; anything
		// at a later tick is a change.
		bool         started{ };
		std::int32_t start_tick{ };
		report.m_demo = walk_frames( bytes, size, header_size, true, [ & ]( const frame_t& frame ) {
			if( frame.m_command != command_custom_data || frame.m_offset >= sealed )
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

		return report.m_demo;
	}

	bool read( const std::uint8_t* bytes, std::size_t size, report_t& report ) {
		return read( bytes, size, report, signature::trusted_keys( ) );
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
