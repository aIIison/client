#include "stamp_format.h"

#include "bytes.h"
#include "clock.h"
#include "demo_files/demo_reader.h"
#include "demos.h"
#include "files.h"
#include "user_data.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

// writes what the client puts in a demo: its messages, the loaded-plugin record and the signature after the
// stop. stamp_reading.cpp reads them back.
namespace p2sr::demos::stamp {
	namespace {
		// a frame's head: command, tick, slot, callback, size.
		constexpr std::size_t frame_head_size{ 1 + 4 + 1 + 4 + 4 };

		// the signature block's body before its entries: the cursor, the id, the spec version and the count.
		constexpr std::size_t block_head_size{ cursor_bytes + 3 };

		// and after them: the checksum and the signature.
		constexpr std::size_t signature_size{ 64 };
		constexpr std::size_t block_tail_size{ 4 + signature_size };

	}

	// -- building a message --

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

	// -- lists that may take several messages --

	namespace {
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

		void put_content_mod( MessageWriter& message, const content_mod_t& mod ) noexcept {
			message.text( mod.m_id.c_str( ) );
			message.byte( mod.m_approved ? 1 : 0 );
			message.bytes( mod.m_hash.data( ), mod.m_hash.size( ) );
		}

		std::size_t content_mod_size( const content_mod_t& mod ) noexcept {
			return mod.m_id.size( ) + 1 + 1 + mod.m_hash.size( );
		}

		void put_element( MessageWriter& message, const content_element_t& element ) noexcept {
			message.text( element.m_id.c_str( ) );
			message.text( element.m_place.c_str( ) );
		}

		std::size_t element_size( const content_element_t& element ) noexcept {
			return element.m_id.size( ) + 1 + element.m_place.size( ) + 1;
		}

		// items as a message of type first, then of type more, each with a count byte and as many items as fit.
		template < typename item_t >
		std::vector< MessageWriter > counted_messages( message_t first_type, message_t more_type,
		                                               const std::vector< item_t >& items,
		                                               std::size_t ( *size_of )( const item_t& ) noexcept,
		                                               void ( *put )( MessageWriter&, const item_t& ) noexcept ) {
			std::vector< MessageWriter > messages;
			std::size_t                  next = 0;

			do {
				MessageWriter out = message( messages.empty( ) ? first_type : more_type );

				// how many of the next items fit after the count byte?
				const std::size_t first = next;
				std::size_t       count = 0;
				std::size_t       room  = max_message - out.size( ) - 1;

				while( next < items.size( ) && count < 255 && size_of( items[ next ] ) <= room ) {
					room -= size_of( items[ next ] );
					++next;
					++count;
				}

				// the count, then those items.
				out.byte( static_cast< std::uint8_t >( count ) );

				for( std::size_t index = first; index < next; ++index )
					put( out, items[ index ] );

				messages.push_back( out );

				// an item too big for any message makes one that isn't ok, so the demo says that it is missing.
				if( count == 0 && next < items.size( ) ) {
					put( out, items[ next++ ] );
					messages.push_back( out );
				}
			} while( next < items.size( ) );

			return messages;
		}
	}

	std::vector< MessageWriter > record( const std::vector< plugin_entry_t >& entries ) {
		return counted_messages( message_record, message_record_more, entries, &entry_size, &put_entry );
	}

	std::vector< MessageWriter > modpacks( const std::vector< modpack_t >& packs ) {
		return counted_messages( message_modpacks, message_modpacks_more, packs, &modpack_size, &put_modpack );
	}

	std::vector< MessageWriter > content_mods( const std::vector< content_mod_t >& mods ) {
		return counted_messages( message_content_mods, message_content_mods_more, mods, &content_mod_size,
		                         &put_content_mod );
	}

	std::vector< MessageWriter > content_hud( const std::vector< content_element_t >& elements ) {
		return counted_messages( message_content_hud, message_content_hud_more, elements, &element_size, &put_element );
	}

	// -- the client's messages --

	namespace {
		// "<yyyy-mm-dd hh:mm:ss.mmm> UTC".
		void utc_text( char* out, std::size_t size, std::int64_t unix_milliseconds ) noexcept {
			// seconds round down, before 1970 too.
			const std::int64_t unix_time = unix_milliseconds >= 0 ? unix_milliseconds / 1000
			                                                      : ( unix_milliseconds - 999 ) / 1000;

			const utc_t moment       = utc( unix_time );
			const auto  hours        = static_cast< unsigned >( moment.m_seconds / seconds_per_hour );
			const auto  minutes      = static_cast< unsigned >( moment.m_seconds / 60 % 60 );
			const auto  seconds      = static_cast< unsigned >( moment.m_seconds % 60 );
			const auto  milliseconds = static_cast< unsigned >( unix_milliseconds - unix_time * 1000 );

			std::snprintf( out, size, "%04d-%02u-%02u %02u:%02u:%02u.%03u UTC", moment.m_year, moment.m_month,
			               moment.m_day, hours, minutes, seconds, milliseconds );
		}

		// "<UTC>, tick <n> of <map>", or "<UTC>" before any map.
		void put_moment( MessageWriter& message, const moment_t& moment ) noexcept {
			char time[ 48 ]{ };
			utc_text( time, sizeof( time ), moment.m_unix_milliseconds );

			char text[ 144 ]{ };

			if( moment.m_map[ 0 ] )
				std::snprintf( text, sizeof( text ), "%s, tick %d of %s", time, static_cast< int >( moment.m_tick ),
				               moment.m_map );

			message.text( moment.m_map[ 0 ] ? text : time );
		}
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
		const utc_t moment = utc( unix_time );

		// the date; the month counts from 0, as C's struct tm does.
		MessageWriter out = message( message_timestamp );
		out.u16( static_cast< std::uint16_t >( moment.m_year ) );
		out.byte( static_cast< std::uint8_t >( moment.m_month - 1 ) );
		out.byte( static_cast< std::uint8_t >( moment.m_day ) );

		// the time of day.
		out.byte( static_cast< std::uint8_t >( moment.m_seconds / seconds_per_hour ) );
		out.byte( static_cast< std::uint8_t >( moment.m_seconds / 60 % 60 ) );
		out.byte( static_cast< std::uint8_t >( moment.m_seconds % 60 ) );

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

	MessageWriter held( const moment_t& moment ) noexcept {
		MessageWriter out = message( message_held );
		put_moment( out, moment );

		return out;
	}

	MessageWriter dropped( std::uint32_t count, const char* stream, const char* reason, const moment_t& first,
	                       const moment_t& last ) noexcept {
		MessageWriter out = message( message_dropped );
		out.u32( count );
		out.text( first.m_map );
		out.text( last.m_map );
		out.text( stream );
		out.text( reason );
		put_moment( out, first );
		put_moment( out, last );

		return out;
	}

	MessageWriter file_end( bool level_over ) noexcept {
		return text_message( message_end, level_over ? "level over" : "stopped" );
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

	MessageWriter run_id( const run_id_t& id, const char* category ) noexcept {
		MessageWriter out = message( message_run_id );
		out.bytes( id.data( ), id.size( ) );
		out.text( category );

		return out;
	}

	namespace {
		MessageWriter splits_message( message_t type, const segment_t* segments, std::size_t count ) noexcept {
			MessageWriter out = message( type );
			out.u32( static_cast< std::uint32_t >( count ) );

			// a split each, with one segment of the same name.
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
	}

	std::vector< MessageWriter > speedrun( bool finished, const segment_t* segments, std::size_t count ) {
		std::vector< MessageWriter > messages;
		std::size_t                  next = 0;

		do {
			const message_t first = finished ? message_speedrun : message_splits;
			const message_t type  = messages.empty( ) ? first : message_splits_more;

			// as many as fit, and at least one.
			std::size_t   fit = count - next;
			MessageWriter out = splits_message( type, segments + next, fit );

			while( !out.ok( ) && fit > 1 )
				out = splits_message( type, segments + next, --fit );

			messages.push_back( out );
			next += fit;
		} while( next < count );

		return messages;
	}

	void timer_text( char* out, std::size_t size, const char* event, std::int64_t unix_milliseconds,
	                 const char* fields ) noexcept {
		if( !out || size == 0 )
			return;

		const char* separator = fields && fields[ 0 ] ? " " : "";
		char        time[ 48 ]{ };
		utc_text( time, sizeof( time ), unix_milliseconds );

		std::snprintf( out, size, "%s %s%s%s", event ? event : "", time, separator, fields ? fields : "" );
	}

	// -- the signature --

	std::vector< std::uint8_t > seal( const std::uint8_t* bytes, std::size_t size,
	                                  const std::vector< plugin_entry_t >& summary, const signature::signing_key_t& key,
	                                  std::uint32_t client_crc ) {
		// the block's head, after a cursor of 0xff bytes.
		std::vector< std::uint8_t > body( block_head_size, 0xff );
		const std::size_t           count = std::min( summary.size( ), max_summary );

		body[ cursor_bytes ]     = plugin_signature_id;
		body[ cursor_bytes + 1 ] = spec_version;
		body[ cursor_bytes + 2 ] = static_cast< std::uint8_t >( count );

		// the summary.
		for( std::size_t index = 0; index < count; ++index ) {
			MessageWriter entry;
			put_entry( entry, summary[ index ] );
			body.insert( body.end( ), entry.data( ), entry.data( ) + entry.size( ) );
		}

		// the checksum, and room for the signature.
		const std::size_t crc_at = body.size( );
		body.resize( crc_at + block_tail_size );
		put_u32( body.data( ) + crc_at, client_crc );

		// the frame: custom data at tick -1, slot 0, callback 0.
		std::vector< std::uint8_t > tail( frame_head_size );
		tail[ 0 ] = sdk::dem_customdata;
		put_u32( tail.data( ) + 1, 0xffffffffu );
		tail[ 5 ] = 0;
		put_u32( tail.data( ) + 6, 0 );
		put_u32( tail.data( ) + 10, static_cast< std::uint32_t >( body.size( ) ) );
		tail.insert( tail.end( ), body.begin( ), body.end( ) );

		// signed: the demo, then the block up to the signature.
		std::vector< std::uint8_t > message( bytes, bytes + size );
		message.insert( message.end( ), tail.begin( ), tail.end( ) - signature_size );

		// the signature goes into its room at the end.
		const signature::signature_t signature = signature::sign( key.m_seed, message.data( ), message.size( ) );
		std::copy( signature.begin( ), signature.end( ), tail.end( ) - signature_size );

		return tail;
	}

	namespace {
		// the frames read to the stop, and nothing comes after it.
		struct demo_end_t {
			bool m_stopped{ };
			bool m_more{ };

			// always true: every frame is looked at.
			bool take( const frame_t& frame ) noexcept {
				m_more    = m_more || m_stopped;
				m_stopped = m_stopped || frame.m_command == sdk::dem_stop;

				return true;
			}
		};

		bool ends_with_stop( const std::uint8_t* bytes, std::size_t size ) {
			if( size < sizeof( sdk::demoheader_t ) )
				return false;

			demo_end_t end;
			const bool walked = walk_frames( bytes, size, sizeof( sdk::demoheader_t ), true,
			                                 [ & ]( const frame_t& frame ) { return end.take( frame ); } );

			return walked && end.m_stopped && !end.m_more;
		}
	}

	bool seal_file( const std::string& path, const std::vector< plugin_entry_t >& summary, std::uint32_t client_crc ) {
		std::string bytes;

		if( !p2sr::read_file( path, bytes, 512 * 1024 * 1024 ) )
			return false;

		// a demo cut short, or one that is sealed already, stays as it is.
		const auto* data = reinterpret_cast< const std::uint8_t* >( bytes.data( ) );

		if( !ends_with_stop( data, bytes.size( ) ) )
			return false;

		// sign it; the key doesn't stay in memory.
		signature::signing_key_t          key  = signature::build_key( );
		const std::vector< std::uint8_t > tail = seal( data, bytes.size( ), summary, key, client_crc );

		key.m_seed = { };

		// the block goes after the demo's own bytes.
		return os::append_file( path, reinterpret_cast< const char* >( tail.data( ) ), tail.size( ) );
	}
}
