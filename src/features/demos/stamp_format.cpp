#include "stamp_format.h"

#include "clock.h"
#include "demo_files/demo_reader.h"
#include "demos.h"
#include "files.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace p2sr::demos::stamp {
	namespace {
		// a frame's head: command, tick, slot, callback, size.
		constexpr std::size_t frame_head_size{ 1 + 4 + 1 + 4 + 4 };

		// the signature block's body before its entries: the cursor, the id,
		// the spec version and the count; after them the checksum and the
		// signature.
		constexpr std::size_t block_head_size{ cursor_bytes + 3 };
		constexpr std::size_t signature_size{ 64 };
		constexpr std::size_t block_tail_size{ 4 + signature_size };

		void put_u32( std::uint8_t* out, std::uint32_t value ) noexcept {
			for( int shift = 0; shift < 32; shift += 8 )
				*out++ = static_cast< std::uint8_t >( value >> shift );
		}

		void put_entry( MessageWriter& message, const plugin_entry_t& entry ) noexcept {
			message.byte( entry.m_kind );
			message.short_text( entry.m_name );
			message.short_text( entry.m_file );
			message.bytes( entry.m_hash.data( ), entry.m_hash.size( ) );
		}

		std::size_t entry_size( const plugin_entry_t& entry ) noexcept {
			return 1 + 1 + std::min< std::size_t >( entry.m_name.size( ), 255 ) + 1 +
			       std::min< std::size_t >( entry.m_file.size( ), 255 ) + entry.m_hash.size( );
		}

		void put_modpack( MessageWriter& message, const modpack_t& pack ) noexcept {
			message.text( pack.m_name.c_str( ) );
			message.bytes( pack.m_manifest.data( ), pack.m_manifest.size( ) );
		}

		std::size_t modpack_size( const modpack_t& pack ) noexcept {
			return pack.m_name.size( ) + 1 + pack.m_manifest.size( );
		}

		// items as a message of type first, then of type more, each with a
		// count byte and as many items as fit; an item too big for any
		// message is left out rather than loop.
		template < typename item_t >
		std::vector< MessageWriter > counted_messages( message_t first_type, message_t more_type,
		                                               const std::vector< item_t >& items,
		                                               std::size_t ( *size_of )( const item_t& ) noexcept,
		                                               void ( *put )( MessageWriter&, const item_t& ) noexcept ) {
			std::vector< MessageWriter > messages;
			std::size_t                  next = 0;
			do {
				MessageWriter     out   = message( messages.empty( ) ? first_type : more_type );
				std::size_t       count = 0;
				std::size_t       room  = max_message - out.size( ) - 1;
				const std::size_t first = next;
				while( next < items.size( ) && count < 255 && size_of( items[ next ] ) <= room ) {
					room -= size_of( items[ next ] );
					++next;
					++count;
				}
				out.byte( static_cast< std::uint8_t >( count ) );
				for( std::size_t index = first; index < next; ++index )
					put( out, items[ index ] );
				messages.push_back( out );
				if( count == 0 && next < items.size( ) )
					++next;
			} while( next < items.size( ) );

			return messages;
		}

		std::string hex( std::uint32_t value ) {
			char text[ 12 ]{ };
			std::snprintf( text, sizeof( text ), "%08x", static_cast< unsigned >( value ) );
			return text;
		}

		// a cursor over one message's bytes.
		struct message_reader_t {
			const std::uint8_t* m_bytes;
			std::size_t         m_size;
			std::size_t         m_offset;

			bool done( ) const noexcept {
				return m_offset == m_size;
			}

			bool byte( std::uint8_t& value ) noexcept {
				if( m_offset >= m_size )
					return false;
				value = m_bytes[ m_offset++ ];
				return true;
			}

			bool u32( std::uint32_t& value ) noexcept {
				if( m_size - m_offset < 4 )
					return false;
				value = static_cast< std::uint32_t >( m_bytes[ m_offset ] ) |
				        static_cast< std::uint32_t >( m_bytes[ m_offset + 1 ] ) << 8 |
				        static_cast< std::uint32_t >( m_bytes[ m_offset + 2 ] ) << 16 |
				        static_cast< std::uint32_t >( m_bytes[ m_offset + 3 ] ) << 24;
				m_offset += 4;
				return true;
			}

			bool bytes( void* out, std::size_t size ) noexcept {
				if( m_size - m_offset < size )
					return false;
				std::memcpy( out, m_bytes + m_offset, size );
				m_offset += size;
				return true;
			}

			// up to the terminator, which must be inside the message.
			bool text( std::string& value ) {
				const auto* start = m_bytes + m_offset;
				const auto* end   = static_cast< const std::uint8_t* >( std::memchr( start, '\0', m_size - m_offset ) );
				if( !end )
					return false;
				value.assign( reinterpret_cast< const char* >( start ), static_cast< std::size_t >( end - start ) );
				m_offset += static_cast< std::size_t >( end - start ) + 1;
				return true;
			}

			bool short_text( std::string& value ) {
				std::uint8_t length{ };
				if( !byte( length ) || m_size - m_offset < length )
					return false;
				value.assign( reinterpret_cast< const char* >( m_bytes + m_offset ), length );
				m_offset += length;
				return true;
			}

			bool entry( plugin_entry_t& entry ) {
				std::uint8_t kind{ };
				if( !byte( kind ) || kind > kind_first_party || !short_text( entry.m_name ) ||
				    !short_text( entry.m_file ) )
					return false;
				entry.m_kind = static_cast< kind_t >( kind );
				return bytes( entry.m_hash.data( ), entry.m_hash.size( ) );
			}

			// a count byte and that many entries.
			bool entries( std::vector< plugin_entry_t >& out ) {
				std::uint8_t count{ };
				if( !byte( count ) )
					return false;
				for( std::uint8_t index = 0; index < count; ++index ) {
					plugin_entry_t read{ };
					if( !entry( read ) )
						return false;
					out.push_back( std::move( read ) );
				}
				return true;
			}
		};

		bool printable( const std::string& name ) noexcept {
			return !name.empty( ) && name.size( ) <= max_name &&
			       std::all_of( name.begin( ), name.end( ),
			                    []( char character ) { return character > 0x20 && character < 0x7f; } );
		}

		// a run's splits: each segment's name and ticks to segment( ).
		template < typename segment_fn_t >
		bool speedrun_segments( message_reader_t& reader, segment_fn_t&& segment ) {
			std::uint32_t splits{ };
			if( !reader.u32( splits ) || splits > 4096 )
				return false;
			for( std::uint32_t split = 0; split < splits; ++split ) {
				std::string   name;
				std::uint32_t segments{ };
				if( !reader.text( name ) || !reader.u32( segments ) || segments > 4096 )
					return false;
				for( std::uint32_t index = 0; index < segments; ++index ) {
					std::string   segment_name;
					std::uint32_t ticks{ };
					if( !reader.text( segment_name ) || !reader.u32( ticks ) )
						return false;
					segment( segment_name, static_cast< std::int32_t >( ticks ) );
				}
			}
			return true;
		}

		// a run's splits as "name ticks, name ticks; total N".
		bool speedrun_text( message_reader_t& reader, std::string& out ) {
			std::int64_t total{ };
			if( !speedrun_segments( reader, [ & ]( const std::string& name, std::int32_t ticks ) {
				    out += ( out.empty( ) ? "" : ", " ) + name + " " + std::to_string( ticks );
				    total += ticks;
			    } ) )
				return false;
			out += ( out.empty( ) ? "total " : "; total " ) + std::to_string( total ) + " ticks";

			return true;
		}

		// one of the client's messages (after its type byte) as an entry.
		bool client_entry( std::uint8_t type, message_reader_t& reader, entry_t& entry ) {
			switch( type ) {
			case message_variable:
			case message_feature:
			case message_badge:
			case message_setting:
			case message_input:
				return reader.text( entry.m_name ) && reader.text( entry.m_value );
			case message_picture: {
				std::string     file;
				blake3_digest_t digest{ };
				if( !reader.text( entry.m_name ) || !reader.text( file ) ||
				    !reader.bytes( digest.data( ), digest.size( ) ) )
					return false;
				entry.m_value = file + " " +
				                ( digest == blake3_digest_t{ } ? std::string{ "unreadable" } : blake3_hex( digest ) );
				return true;
			}
			case message_place: {
				// "<value> (<place> holds; <trigger>)", or "(own value; ...)".
				std::string value, place, trigger;
				if( !reader.text( entry.m_name ) || !reader.text( value ) || !reader.text( place ) ||
				    !reader.text( trigger ) )
					return false;
				entry.m_value = value + " (" + ( place.empty( ) ? std::string{ "own value" } : place + " holds" ) +
				                "; " + trigger + ")";
				return true;
			}
			case message_modpacks:
			case message_modpacks_more: {
				// "<name> <manifest BLAKE3 hash>" each, "; " between them (a
				// modpack's name has no ';'), or "none".
				std::uint8_t count{ };
				if( !reader.byte( count ) )
					return false;
				for( std::uint8_t index = 0; index < count; ++index ) {
					std::string     name;
					blake3_digest_t digest{ };
					if( !reader.text( name ) || name.empty( ) || !reader.bytes( digest.data( ), digest.size( ) ) )
						return false;
					entry.m_value += ( entry.m_value.empty( ) ? "" : "; " ) + name + " " + blake3_hex( digest );
				}
				entry.m_name = "modpacks";
				if( entry.m_value.empty( ) )
					entry.m_value = "none";
				return true;
			}
			case message_hash_missing:
				return reader.text( entry.m_name ) && reader.text( entry.m_value );
			case message_dropped: {
				std::uint32_t count{ };
				std::string   from, to;
				if( !reader.u32( count ) || !reader.text( from ) || !reader.text( to ) )
					return false;
				entry.m_name  = "dropped";
				entry.m_value = std::to_string( count ) + " messages, " +
				                ( from.empty( ) ? std::string{ "?" } : from ) + " to " +
				                ( to.empty( ) ? std::string{ "?" } : to );
				return true;
			}
			case message_run_save: {
				// "<start>, <ticks> ticks, <file> <BLAKE3 or unreadable>"
				std::string     start, file;
				std::uint32_t   ticks{ };
				blake3_digest_t digest{ };
				if( !reader.text( start ) || !reader.u32( ticks ) || !reader.text( file ) ||
				    !reader.bytes( digest.data( ), digest.size( ) ) )
					return false;
				entry.m_name  = "run save";
				entry.m_value = start + ", " + std::to_string( static_cast< std::int32_t >( ticks ) ) + " ticks, " +
				                file + " " +
				                ( digest == blake3_digest_t{ } ? std::string{ "unreadable" } : blake3_hex( digest ) );
				return true;
			}
			case message_mode:
			case message_run_status:
			case message_timer:
			case message_test_mode:
				entry.m_name = type == message_mode         ? "mode"
				               : type == message_run_status ? "run status"
				               : type == message_timer      ? "timer"
				                                            : "test mode";
				return reader.text( entry.m_value );
			case message_client: {
				std::uint32_t crc{ };
				std::string   build, version;
				if( !reader.u32( crc ) || !reader.text( build ) || !reader.text( version ) )
					return false;
				entry.m_name  = "client";
				entry.m_value = version + " (" + build + " build), binaries " + hex( crc );
				return true;
			}
			case message_timestamp: {
				std::uint8_t time[ 7 ]{ };
				if( !reader.bytes( time, sizeof( time ) ) )
					return false;
				char text[ 40 ]{ };
				std::snprintf( text, sizeof( text ), "%04u-%02u-%02u %02u:%02u:%02u UTC",
				               static_cast< unsigned >( time[ 0 ] | time[ 1 ] << 8 ), time[ 2 ] + 1u, time[ 3 ],
				               time[ 4 ], time[ 5 ], time[ 6 ] );
				entry.m_name  = "timestamp";
				entry.m_value = text;
				return true;
			}
			case message_file: {
				std::uint32_t crc{ };
				const bool    read = reader.u32( crc ) && reader.text( entry.m_name );
				entry.m_value      = hex( crc );
				return read;
			}
			case message_pause: {
				// "<ticks> ticks paused, timed: <counted> ticks counted" or
				// "..., untimed"; a demo from before #1341 has no count.
				std::uint32_t ticks{ }, counted{ };
				std::uint8_t  timed{ };
				if( !reader.u32( ticks ) || !reader.byte( timed ) )
					return false;
				entry.m_name = "pause";
				if( reader.u32( counted ) )
					entry.m_value = std::to_string( ticks ) + " ticks paused, " +
					                ( timed ? "timed: " + std::to_string( counted ) + " ticks counted"
					                        : std::string{ "untimed" } );
				else
					entry.m_value = std::to_string( ticks ) + " ticks" + ( timed ? ", timed" : "" );
				return true;
			}
			case message_speedrun:
			case message_reset:
				entry.m_name = type == message_speedrun ? "finished" : "reset";
				return speedrun_text( reader, entry.m_value );
			default:
				return false;
			}
		}

		// what a record's entry says, for a problem's text.
		std::string describe( const plugin_entry_t& entry ) {
			return std::string( kind_name( entry.m_kind ) ) + " " +
			       ( entry.m_name.empty( ) ? "" : entry.m_name + " " ) + entry.m_file + " " +
			       blake3_hex( entry.m_hash ).substr( 0, 16 );
		}

		void problem( report_t& report, std::int32_t tick, const std::string& text ) {
			// one line per kind of problem is enough to say what's wrong.
			if( report.m_problems.size( ) < 64 )
				report.m_problems.push_back( ( tick == INT32_MIN ? "" : "tick " + std::to_string( tick ) + ": " ) +
				                             text );
		}

		// the PLUGIN_SIGNATURE frame after the stop: its fields into report,
		// and whether its signature holds.
		void read_signature( const std::uint8_t* bytes, std::size_t size, const frame_t& frame,
		                     const signature::trusted_keys_t& keys, report_t& report ) {
			report.m_signed = signed_t::invalid;
			if( frame.m_command != command_custom_data || frame.m_tick != -1 || frame.m_slot != 0 ||
			    frame.m_number != 0 ) {
				problem(
				    report, INT32_MIN,
				    "the frame after the stop isn't a PLUGIN_SIGNATURE (custom data at tick -1, slot 0, callback 0)" );
				return;
			}

			message_reader_t reader{ frame.m_body, frame.m_body_size, 0 };
			std::uint8_t     cursor[ cursor_bytes ]{ };
			std::uint8_t     id{ }, version{ };
			const bool head = reader.bytes( cursor, sizeof( cursor ) ) && reader.byte( id ) && reader.byte( version );
			if( !head || id != plugin_signature_id ||
			    std::any_of( std::begin( cursor ), std::end( cursor ),
			                 []( std::uint8_t byte ) { return byte != 0xff; } ) ) {
				problem( report, INT32_MIN, "the frame after the stop isn't a PLUGIN_SIGNATURE (0xFF cursor, 0x16)" );
				return;
			}
			if( version != spec_version ) {
				problem( report, INT32_MIN,
				         "the signature block is of spec version " + std::to_string( version ) + ", not " +
				             std::to_string( spec_version ) );
				return;
			}

			signature::signature_t signature{ };
			if( !reader.entries( report.m_summary ) || !reader.u32( report.m_client_crc ) ||
			    !reader.bytes( signature.data( ), signature.size( ) ) || !reader.done( ) ) {
				problem( report, INT32_MIN, "the signature block is malformed" );
				return;
			}

			// every byte of the file before the signature: the demo, then the
			// block's head, the summary and the checksum.
			signature::key_kind_t kind{ };
			if( !signature::check( signature, keys, bytes, size - signature.size( ), kind ) ) {
				problem( report, INT32_MIN, "the signature doesn't hold: the demo changed after it was signed" );
				return;
			}
			report.m_signed = kind == signature::key_kind_t::release ? signed_t::release : signed_t::development;
		}
	}

	bool valid_name( const char* name ) noexcept {
		return name && printable( name );
	}

	const char* kind_name( kind_t kind ) noexcept {
		switch( kind ) {
		case kind_server_plugin:
			return "server plugin";
		case kind_registered:
			return "registered";
		case kind_first_party:
			return "first-party";
		}
		return "unknown";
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

	void MessageWriter::bytes( const void* data, std::size_t size ) noexcept {
		const auto* from = static_cast< const std::uint8_t* >( data );
		for( std::size_t index = 0; index < size; ++index )
			byte( from[ index ] );
	}

	void MessageWriter::text( const char* value ) noexcept {
		for( const char* character = value ? value : ""; *character; ++character )
			byte( static_cast< std::uint8_t >( *character ) );
		byte( 0 );
	}

	void MessageWriter::short_text( const std::string& value ) noexcept {
		const std::size_t length = std::min< std::size_t >( value.size( ), 255 );
		byte( static_cast< std::uint8_t >( length ) );
		bytes( value.data( ), length );
	}

	MessageWriter plugin_data( const char* name, std::uint8_t version ) noexcept {
		MessageWriter     message;
		const std::size_t length = name ? std::strlen( name ) : 0;
		message.byte( plugin_data_id );
		message.byte( static_cast< std::uint8_t >( length ) );
		message.bytes( name, length );
		message.byte( version );
		return message;
	}

	MessageWriter message( message_t type ) noexcept {
		MessageWriter message = plugin_data( client_name, format_version );
		message.byte( type );
		return message;
	}

	MessageWriter text_message( message_t type, const char* value ) noexcept {
		MessageWriter out = message( type );
		out.text( value );
		return out;
	}

	MessageWriter pair_message( message_t type, const char* first, const char* second ) noexcept {
		MessageWriter out = message( type );
		out.text( first );
		out.text( second );
		return out;
	}

	MessageWriter variable( const char* name, const char* value ) noexcept {
		return pair_message( message_variable, name, value );
	}

	MessageWriter input( bool pressed, const char* key, const char* actions ) noexcept {
		char event[ 48 ]{ };
		std::snprintf( event, sizeof( event ), "%s %s", pressed ? "press" : "release", key );
		return pair_message( message_input, event, actions );
	}

	MessageWriter place( const place_t& place ) noexcept {
		MessageWriter out = message( message_place );
		out.text( place.m_setting.c_str( ) );
		out.text( place.m_value.c_str( ) );
		out.text( place.m_place.c_str( ) );
		out.text( place.m_trigger.c_str( ) );
		return out;
	}

	MessageWriter setting( const char* name, const char* value ) noexcept {
		return pair_message( message_setting, name, value );
	}

	MessageWriter picture( const char* setting, const char* file, const blake3_digest_t& digest ) noexcept {
		MessageWriter out = message( message_picture );
		out.text( setting );
		out.text( file );
		out.bytes( digest.data( ), digest.size( ) );
		return out;
	}

	MessageWriter client( std::uint32_t binaries_crc, const char* build, const char* version ) noexcept {
		MessageWriter out = message( message_client );
		out.u32( binaries_crc );
		out.text( build );
		out.text( version );
		return out;
	}

	MessageWriter timestamp( std::int64_t unix_time ) noexcept {
		int                year{ };
		unsigned           month{ }, day{ };
		const std::int64_t days    = ( unix_time >= 0 ? unix_time : unix_time - 86399 ) / 86400;
		const std::int64_t seconds = unix_time - days * 86400;
		civil_date( days, year, month, day );

		// the month counts from 0, as C's struct tm does.
		MessageWriter out = message( message_timestamp );
		out.u16( static_cast< std::uint16_t >( year ) );
		out.byte( static_cast< std::uint8_t >( month - 1 ) );
		out.byte( static_cast< std::uint8_t >( day ) );
		out.byte( static_cast< std::uint8_t >( seconds / 3600 ) );
		out.byte( static_cast< std::uint8_t >( seconds / 60 % 60 ) );
		out.byte( static_cast< std::uint8_t >( seconds % 60 ) );
		return out;
	}

	MessageWriter file_checksum( std::uint32_t crc, const char* path ) noexcept {
		MessageWriter out = message( message_file );
		out.u32( crc );
		out.text( path );
		return out;
	}

	MessageWriter pause( std::uint32_t ticks, std::uint32_t counted ) noexcept {
		MessageWriter out = message( message_pause );
		out.u32( ticks );
		out.byte( counted > 0 ? 1 : 0 );
		out.u32( counted );
		return out;
	}

	MessageWriter hash_missing( const char* file, const char* reason ) noexcept {
		MessageWriter out = message( message_hash_missing );
		out.text( file );
		out.text( reason );
		return out;
	}

	MessageWriter dropped( std::uint32_t count, const char* from, const char* to ) noexcept {
		MessageWriter out = message( message_dropped );
		out.u32( count );
		out.text( from );
		out.text( to );
		return out;
	}

	MessageWriter run_save( const char* start, std::int32_t ticks, const char* file,
	                        const blake3_digest_t& digest ) noexcept {
		MessageWriter out = message( message_run_save );
		out.text( start );
		out.u32( static_cast< std::uint32_t >( ticks ) );
		out.text( file );
		out.bytes( digest.data( ), digest.size( ) );
		return out;
	}

	MessageWriter speedrun( bool finished, const segment_t* segments, std::size_t count ) noexcept {
		MessageWriter out = message( finished ? message_speedrun : message_reset );
		out.u32( static_cast< std::uint32_t >( count ) );
		for( std::size_t index = 0; index < count; ++index ) {
			out.text( segments[ index ].m_name );
			out.u32( 1 );
			out.text( segments[ index ].m_name );
			out.u32( static_cast< std::uint32_t >( segments[ index ].m_ticks ) );
		}
		// the rules' version, then none.
		out.u32( 1 );
		out.u32( 0 );
		return out;
	}

	std::vector< MessageWriter > record( const std::vector< plugin_entry_t >& entries ) {
		return counted_messages( message_record, message_record_more, entries, &entry_size, &put_entry );
	}

	std::vector< MessageWriter > modpacks( const std::vector< modpack_t >& packs ) {
		return counted_messages( message_modpacks, message_modpacks_more, packs, &modpack_size, &put_modpack );
	}

	void timer_text( char* out, std::size_t size, const char* event, std::int64_t unix_milliseconds,
	                 const char* fields ) noexcept {
		if( !out || size == 0 )
			return;

		const std::int64_t unix_time = unix_milliseconds >= 0 ? unix_milliseconds / 1000
		                                                      : ( unix_milliseconds - 999 ) / 1000;
		const std::int64_t days      = ( unix_time >= 0 ? unix_time : unix_time - 86399 ) / 86400;
		const std::int64_t seconds   = unix_time - days * 86400;
		int                year{ };
		unsigned           month{ }, day{ };
		civil_date( days, year, month, day );
		std::snprintf( out, size, "%s %04d-%02u-%02u %02u:%02u:%02u.%03u UTC%s%s", event ? event : "", year, month, day,
		               static_cast< unsigned >( seconds / 3600 ), static_cast< unsigned >( seconds / 60 % 60 ),
		               static_cast< unsigned >( seconds % 60 ),
		               static_cast< unsigned >( unix_milliseconds - unix_time * 1000 ),
		               fields && fields[ 0 ] ? " " : "", fields ? fields : "" );
	}

	std::vector< std::uint8_t > seal( const std::uint8_t* bytes, std::size_t size,
	                                  const std::vector< plugin_entry_t >& summary, const signature::signing_key_t& key,
	                                  std::uint32_t client_crc ) {
		std::vector< std::uint8_t > body( block_head_size, 0xff );
		const std::size_t           count = std::min( summary.size( ), max_summary );
		body[ cursor_bytes ]              = plugin_signature_id;
		body[ cursor_bytes + 1 ]          = spec_version;
		body[ cursor_bytes + 2 ]          = static_cast< std::uint8_t >( count );
		for( std::size_t index = 0; index < count; ++index ) {
			MessageWriter entry;
			put_entry( entry, summary[ index ] );
			body.insert( body.end( ), entry.data( ), entry.data( ) + entry.size( ) );
		}
		const std::size_t crc_at = body.size( );
		body.resize( crc_at + block_tail_size );
		put_u32( body.data( ) + crc_at, client_crc );

		// the frame: custom data at tick -1, slot 0, callback 0.
		std::vector< std::uint8_t > tail( frame_head_size );
		tail[ 0 ] = command_custom_data;
		put_u32( tail.data( ) + 1, 0xffffffffu );
		tail[ 5 ] = 0;
		put_u32( tail.data( ) + 6, 0 );
		put_u32( tail.data( ) + 10, static_cast< std::uint32_t >( body.size( ) ) );
		tail.insert( tail.end( ), body.begin( ), body.end( ) );

		// signed: the demo, then the block up to the signature.
		std::vector< std::uint8_t > message( bytes, bytes + size );
		message.insert( message.end( ), tail.begin( ), tail.end( ) - signature_size );
		const signature::signature_t signature = signature::sign( key.m_seed, message.data( ), message.size( ) );
		std::copy( signature.begin( ), signature.end( ), tail.end( ) - signature_size );
		return tail;
	}

	bool seal_file( const std::string& path, const std::vector< plugin_entry_t >& summary, std::uint32_t client_crc ) {
		std::string bytes;
		if( !p2sr::read_file( path, bytes, 512 * 1024 * 1024 ) )
			return false;

		// the frames must end with the stop and nothing after it.
		const auto* data = reinterpret_cast< const std::uint8_t* >( bytes.data( ) );
		bool        stopped{ }, after{ };
		const bool  walked = bytes.size( ) >= header_size &&
		                    walk_frames( data, bytes.size( ), header_size, true, [ & ]( const frame_t& frame ) {
			                    after   = after || stopped;
			                    stopped = stopped || frame.m_command == command_stop;
			                    return true;
		                    } );
		if( !walked || !stopped || after )
			return false;

		signature::signing_key_t          key  = signature::build_key( );
		const std::vector< std::uint8_t > tail = seal( data, bytes.size( ), summary, key, client_crc );
		key.m_seed                             = { };
		std::ofstream file{ std::filesystem::u8path( path ), std::ios::binary | std::ios::app };
		return file && file.write( reinterpret_cast< const char* >( tail.data( ) ),
		                           static_cast< std::streamsize >( tail.size( ) ) );
	}

	bool valid( const report_t& report ) noexcept {
		return report.m_demo && report.m_problems.empty( ) &&
		       ( report.m_signed == signed_t::release || report.m_signed == signed_t::development );
	}

	bool read( const std::uint8_t* bytes, std::size_t size, report_t& report, const signature::trusted_keys_t& keys ) {
		report = { };
		demo_header_t header{ };
		if( !parse_header( bytes, size, header ) )
			return false;

		// step 1: the frames up to the stop, and what comes after it.
		bool                   stopped{ };
		std::vector< frame_t > after;
		std::vector< frame_t > data;
		report.m_demo = walk_frames( bytes, size, header_size, true, [ & ]( const frame_t& frame ) {
			if( stopped )
				after.push_back( frame );
			else if( frame.m_command == command_stop )
				stopped = true;
			else if( frame.m_command == command_custom_data )
				data.push_back( frame );
			return true;
		} );
		if( !report.m_demo || !stopped ) {
			report.m_demo = false;
			problem( report, INT32_MIN, "the demo's frames don't read to its stop" );
			return false;
		}

		// steps 2 and 3: exactly one PLUGIN_SIGNATURE after the stop, and its
		// signature holds.
		if( after.size( ) == 1 )
			read_signature( bytes, size, after.front( ), keys, report );
		else if( after.empty( ) )
			problem( report, INT32_MIN, "no PLUGIN_SIGNATURE after the stop" );
		else {
			report.m_signed = signed_t::invalid;
			problem( report, INT32_MIN,
			         std::to_string( after.size( ) ) +
			             " frames after the stop; the format allows one PLUGIN_SIGNATURE only" );
		}

		// steps 5 and 6: every record's entries are in the summary, and every
		// PLUGIN_DATA comes from a name the record in effect lists.
		bool         started{ };
		std::int32_t first_tick{ };
		for( const frame_t& frame : data ) {
			// -1 is the engine's own table of callback names, at the start.
			if( frame.m_number == -1 )
				continue;
			if( frame.m_number != 0 ) {
				problem( report, frame.m_tick,
				         "custom data on callback " + std::to_string( frame.m_number ) +
				             "; the format uses callback 0 only" );
				continue;
			}
			// the radial menu's own cursor.
			if( frame.m_body_size <= cursor_bytes )
				continue;

			message_reader_t reader{ frame.m_body, frame.m_body_size, cursor_bytes };
			std::uint8_t     id{ };
			reader.byte( id );
			if( id != plugin_data_id ) {
				if( ( id >= 0x01 && id <= 0x14 ) || id == 0xfe || id == 0xff )
					++report.m_legacy;
				problem( report, frame.m_tick,
				         id == plugin_signature_id
				             ? "a PLUGIN_SIGNATURE before the stop"
				             : "message id " + std::to_string( id ) + " isn't PLUGIN_DATA (legacy or unknown)" );
				continue;
			}
			if( frame.m_tick < 0 )
				problem( report, frame.m_tick, "PLUGIN_DATA while the demo tick is below 0" );

			plugin_message_t plugin{ frame.m_tick, { }, 0, {} };
			if( !reader.short_text( plugin.m_name ) || !printable( plugin.m_name ) ||
			    !reader.byte( plugin.m_version ) ) {
				problem( report, frame.m_tick, "a malformed PLUGIN_DATA envelope" );
				continue;
			}

			// the record in effect lists the name as registered.
			const bool   client_message = plugin.m_name == client_name;
			std::uint8_t type{ };
			const bool   is_record = client_message && reader.m_offset < reader.m_size &&
			                       ( frame.m_body[ reader.m_offset ] == message_record ||
			                         frame.m_body[ reader.m_offset ] == message_record_more );
			if( !is_record ) {
				const bool listed =
				    !report.m_records.empty( ) &&
				    std::any_of( report.m_records.back( ).m_entries.begin( ), report.m_records.back( ).m_entries.end( ),
				                 [ & ]( const plugin_entry_t& entry ) {
					                 return entry.m_kind == kind_registered && entry.m_name == plugin.m_name;
				                 } );
				if( !listed )
					problem( report, frame.m_tick,
					         "PLUGIN_DATA from \"" + plugin.m_name +
					             "\", which the loaded-plugin record in effect doesn't list" );
			}
			if( !client_message ) {
				plugin.m_data.assign( frame.m_body + reader.m_offset, frame.m_body + frame.m_body_size );
				report.m_plugin_data.push_back( std::move( plugin ) );
				continue;
			}

			if( plugin.m_version != format_version || !reader.byte( type ) ) {
				problem( report, frame.m_tick,
				         "a client message of format version " + std::to_string( plugin.m_version ) +
				             " this reader doesn't know" );
				continue;
			}
			if( type == message_record || type == message_record_more ) {
				if( type == message_record || report.m_records.empty( ) )
					report.m_records.push_back( { frame.m_tick, {} } );
				if( !reader.entries( report.m_records.back( ).m_entries ) || !reader.done( ) )
					problem( report, frame.m_tick, "a malformed loaded-plugin record" );
				continue;
			}

			entry_t entry{ frame.m_tick, static_cast< message_t >( type ), { }, { }, false };
			if( !client_entry( type, reader, entry ) ) {
				problem( report, frame.m_tick,
				         "a client message of type " + std::to_string( type ) + " that doesn't read" );
				continue;
			}
			// more of the modpacks just listed: their entry goes on.
			if( type == message_modpacks_more ) {
				entry_t* list = report.m_entries.empty( ) || report.m_entries.back( ).m_type != message_modpacks
				                    ? nullptr
				                    : &report.m_entries.back( );
				if( !list || list->m_value == "none" )
					problem( report, frame.m_tick, "more modpacks without a list of them just before" );
				else if( entry.m_value != "none" )
					list->m_value += "; " + entry.m_value;
				continue;
			}
			if( !started ) {
				started    = true;
				first_tick = frame.m_tick;
			}
			entry.m_change = frame.m_tick > first_tick;
			report.m_entries.push_back( std::move( entry ) );
		}

		// a signed demo's record entries are all in its summary.
		if( report.m_signed == signed_t::development || report.m_signed == signed_t::release ) {
			for( const record_t& record : report.m_records ) {
				for( const plugin_entry_t& entry : record.m_entries ) {
					if( std::find( report.m_summary.begin( ), report.m_summary.end( ), entry ) ==
					    report.m_summary.end( ) )
						problem( report, record.m_tick,
						         "the record lists " + describe( entry ) + ", which the signature's summary doesn't" );
				}
			}
		}
		if( report.m_records.empty( ) && report.m_signed != signed_t::missing )
			problem( report, INT32_MIN, "a signed demo without a loaded-plugin record" );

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

	bool run_segments( const std::uint8_t* bytes, std::size_t size, std::vector< std::int32_t >& ticks ) {
		ticks.clear( );
		demo_header_t header{ };
		bool          found{ };
		if( !parse_header( bytes, size, header ) )
			return false;
		walk_frames( bytes, size, header_size, false, [ & ]( const frame_t& frame ) {
			if( frame.m_command != command_custom_data || frame.m_number != 0 || frame.m_body_size <= cursor_bytes )
				return true;
			message_reader_t reader{ frame.m_body, frame.m_body_size, cursor_bytes };
			std::uint8_t     id{ };
			std::string      name;
			std::uint8_t     version{ };
			std::uint8_t     type{ };
			reader.byte( id );
			const bool legacy = id == message_speedrun;
			const bool client = id == plugin_data_id && reader.short_text( name ) && name == client_name &&
			                    reader.byte( version ) && version == format_version && reader.byte( type ) &&
			                    type == message_speedrun;
			std::vector< std::int32_t > read;
			if( ( legacy || client ) && speedrun_segments( reader, [ & ]( const std::string&, std::int32_t segment ) {
				    read.push_back( segment );
			    } ) ) {
				ticks = std::move( read );
				found = true;
			}
			return true;
		} );
		return found;
	}

	bool hash_available( const plugin_entry_t& entry ) noexcept {
		return entry.m_hash != blake3_digest_t{ };
	}

	std::vector< missing_hash_t > missing_hashes( const report_t& report ) {
		std::vector< missing_hash_t > missing;
		for( const plugin_entry_t& entry : report.m_summary ) {
			if( hash_available( entry ) )
				continue;
			const entry_t* reason = find( report, message_hash_missing, entry.m_file.c_str( ) );
			missing.push_back( { entry, reason ? reason->m_value : "no reason recorded" } );
		}

		return missing;
	}

	const entry_t* find( const report_t& report, message_t type, const char* name ) noexcept {
		for( auto entry = report.m_entries.rbegin( ); entry != report.m_entries.rend( ); ++entry ) {
			if( entry->m_type == type && ( !name || entry->m_name == name ) )
				return &*entry;
		}

		return nullptr;
	}

	std::vector< std::string > input_flags( const report_t& report ) {
		std::vector< std::string > flags;
		for( const entry_t& entry : report.m_entries ) {
			if( entry.m_type != message_input )
				continue;
			std::size_t actions = 1;
			for( std::size_t at = entry.m_value.find( "; " ); at != std::string::npos;
			     at             = entry.m_value.find( "; ", at + 2 ) )
                ++actions;
			if( actions > 1 )
				flags.push_back( "tick " + std::to_string( entry.m_tick ) + ": " + entry.m_name + " ran " +
				                 std::to_string( actions ) + " Action commands: " + entry.m_value );
		}

		return flags;
	}
}
