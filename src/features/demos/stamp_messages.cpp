#include "stamp_messages.h"

#include "bytes.h"
#include "game_stamps.h"
#include "gameplay_messages.h"
#include "input_messages.h"
#include "run_messages.h"
#include "text.h"
#include "timing_messages.h"

#include <cstdio>
#include <cstring>

// reads one message of a demo: its bytes, and the client's messages as the lines a verifier sees.
namespace p2sr::demos::stamp {
	// -- the cursor --

	bool message_reader_t::byte( std::uint8_t& value ) noexcept {
		if( m_offset >= m_size )
			return false;

		value = m_bytes[ m_offset++ ];

		return true;
	}

	bool message_reader_t::u32( std::uint32_t& value ) noexcept {
		if( m_size - m_offset < 4 )
			return false;

		value = read_u32( m_bytes + m_offset );
		m_offset += 4;

		return true;
	}

	bool message_reader_t::bytes( void* out, std::size_t size ) noexcept {
		if( m_size - m_offset < size )
			return false;

		std::memcpy( out, m_bytes + m_offset, size );
		m_offset += size;

		return true;
	}

	bool message_reader_t::text( std::string& value ) {
		const auto* start = m_bytes + m_offset;
		const auto* end   = static_cast< const std::uint8_t* >( std::memchr( start, '\0', m_size - m_offset ) );

		if( !end )
			return false;

		const auto length = static_cast< std::size_t >( end - start );

		value.assign( reinterpret_cast< const char* >( start ), length );
		m_offset += length + 1;

		return true;
	}

	bool message_reader_t::short_text( std::string& value ) {
		std::uint8_t length{ };

		if( !byte( length ) || m_size - m_offset < length )
			return false;

		value.assign( reinterpret_cast< const char* >( m_bytes + m_offset ), length );
		m_offset += length;

		return true;
	}

	bool message_reader_t::entry( plugin_entry_t& entry ) {
		std::uint8_t kind{ };

		if( !byte( kind ) || kind > kind_first_party )
			return false;

		if( !short_text( entry.m_name ) || !short_text( entry.m_file ) )
			return false;

		entry.m_kind = static_cast< kind_t >( kind );

		return bytes( entry.m_hash.data( ), entry.m_hash.size( ) );
	}

	bool message_reader_t::entries( std::vector< plugin_entry_t >& out ) {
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

	// -- a run's result --

	namespace {
		// more splits, or segments in one, than this isn't a run.
		constexpr std::uint32_t max_splits{ 4096 };

		// one split's segments.
		bool split_segments( message_reader_t& reader, std::vector< run_segment_t >& segments ) {
			std::string   name;
			std::uint32_t count{ };

			if( !reader.text( name ) || !reader.u32( count ) || count > max_splits )
				return false;

			for( std::uint32_t index = 0; index < count; ++index ) {
				std::string   segment_name;
				std::uint32_t ticks{ };

				if( !reader.text( segment_name ) || !reader.u32( ticks ) )
					return false;

				segments.push_back( { std::move( segment_name ), static_cast< std::int32_t >( ticks ) } );
			}

			return true;
		}
	}

	bool speedrun_segments( message_reader_t& reader, std::vector< run_segment_t >& segments ) {
		std::uint32_t splits{ };

		if( !reader.u32( splits ) || splits > max_splits )
			return false;

		for( std::uint32_t split = 0; split < splits; ++split ) {
			if( !split_segments( reader, segments ) )
				return false;
		}

		return true;
	}

	// -- the client's messages --

	std::string crc_text( std::uint32_t crc ) {
		char text[ 12 ]{ };
		std::snprintf( text, sizeof( text ), "%08x", static_cast< unsigned >( crc ) );

		return text;
	}

	std::string digest_text( const blake3_digest_t& digest ) {
		return digest == blake3_digest_t{ } ? std::string{ "unreadable" } : blake3_hex( digest );
	}

	namespace {
		// a message whose text is all it says, under a name of ours.
		bool named_entry( const char* name, message_reader_t& reader, entry_t& entry ) {
			entry.m_name = name;

			return reader.text( entry.m_value );
		}

		// "<version> (<build> build), binaries <CRC-32>"
		bool build_entry( message_reader_t& reader, entry_t& entry ) {
			std::uint32_t crc{ };
			std::string   build, version;

			if( !reader.u32( crc ) || !reader.text( build ) || !reader.text( version ) )
				return false;

			entry.m_name  = "client";
			entry.m_value = version + " (" + build + " build), binaries " + crc_text( crc );

			return true;
		}

		bool timestamp_entry( message_reader_t& reader, entry_t& entry ) {
			std::uint8_t time[ 7 ]{ };

			if( !reader.bytes( time, sizeof( time ) ) )
				return false;

			// the year takes two bytes, and the month counts from 0.
			const auto     year  = static_cast< unsigned >( time[ 0 ] | time[ 1 ] << 8 );
			const unsigned month = time[ 2 ] + 1u;

			char text[ 40 ]{ };
			std::snprintf( text, sizeof( text ), "%04u-%02u-%02u %02u:%02u:%02u UTC", year, month, time[ 3 ], time[ 4 ],
			               time[ 5 ], time[ 6 ] );

			entry.m_name  = "timestamp";
			entry.m_value = text;

			return true;
		}

		// a game file: its path, and its CRC-32 as the value.
		bool file_entry( message_reader_t& reader, entry_t& entry ) {
			std::uint32_t crc{ };

			if( !reader.u32( crc ) || !reader.text( entry.m_name ) )
				return false;

			entry.m_value = crc_text( crc );

			return true;
		}

		// "<ticks> ticks paused, timed: <counted> ticks counted" or "..., untimed"; an older demo has no count.
		bool pause_entry( message_reader_t& reader, entry_t& entry ) {
			std::uint32_t ticks{ }, counted{ };
			std::uint8_t  timed{ };

			if( !reader.u32( ticks ) || !reader.byte( timed ) )
				return false;

			entry.m_name = "pause";

			// an older demo's.
			if( !reader.u32( counted ) ) {
				entry.m_value = std::to_string( ticks ) + " ticks" + ( timed ? ", timed" : "" );
				return true;
			}

			const std::string timing = timed ? "timed: " + std::to_string( counted ) + " ticks counted"
			                                 : std::string{ "untimed" };

			entry.m_value = std::to_string( ticks ) + " ticks paused, " + timing;

			return true;
		}

		// "name ticks, name ticks; total N ticks".
		bool speedrun_entry( const char* name, message_reader_t& reader, entry_t& entry ) {
			std::vector< run_segment_t > segments;

			if( !speedrun_segments( reader, segments ) )
				return false;

			std::string& text = entry.m_value;
			std::int64_t total{ };

			for( const run_segment_t& segment : segments ) {
				text += ( text.empty( ) ? "" : ", " ) + segment.m_name + " " + std::to_string( segment.m_ticks );
				total += segment.m_ticks;
			}

			text += ( text.empty( ) ? "total " : "; total " ) + std::to_string( total ) + " ticks";
			entry.m_name = name;

			return true;
		}

		// "<file> <BLAKE3 or unreadable>"
		bool picture_entry( message_reader_t& reader, entry_t& entry ) {
			std::string     file;
			blake3_digest_t digest{ };

			if( !reader.text( entry.m_name ) || !reader.text( file ) )
				return false;

			if( !reader.bytes( digest.data( ), digest.size( ) ) )
				return false;

			entry.m_value = file + " " + digest_text( digest );

			return true;
		}

		// "<value> (<place> holds; <trigger>)", or "(own value; ...)".
		bool place_entry( message_reader_t& reader, entry_t& entry ) {
			std::string value, place, trigger;

			if( !reader.text( entry.m_name ) || !reader.text( value ) )
				return false;

			if( !reader.text( place ) || !reader.text( trigger ) )
				return false;

			const std::string holds = place.empty( ) ? std::string{ "own value" } : place + " holds";

			entry.m_value = value + " (" + holds + "; " + trigger + ")";

			return true;
		}

		// each item of a counted list in turn, "; " between them, or "none".
		bool list_entry( const char* name, message_reader_t& reader, entry_t& entry,
		                 bool ( *read_item )( message_reader_t& reader, std::string& item ) ) {
			std::uint8_t count{ };

			if( !reader.byte( count ) )
				return false;

			for( std::uint8_t index = 0; index < count; ++index ) {
				std::string item;

				if( !read_item( reader, item ) )
					return false;

				entry.m_value += ( index ? "; " : "" ) + item;
			}

			entry.m_name = name;

			if( count == 0 )
				entry.m_value = "none";

			return true;
		}

		// "<name> <manifest BLAKE3 hash>" (a modpack's name has no ';').
		bool modpack_item( message_reader_t& reader, std::string& item ) {
			blake3_digest_t digest{ };

			if( !reader.text( item ) || item.empty( ) || !reader.bytes( digest.data( ), digest.size( ) ) )
				return false;

			item += " " + blake3_hex( digest );

			return true;
		}

		// "<id> <approved or not approved> <BLAKE3 or unreadable>"
		bool content_mod_item( message_reader_t& reader, std::string& item ) {
			std::uint8_t    approved{ };
			blake3_digest_t digest{ };

			if( !reader.text( item ) || item.empty( ) || !reader.byte( approved ) )
				return false;

			if( approved > 1 || !reader.bytes( digest.data( ), digest.size( ) ) )
				return false;

			item += ( approved ? " approved " : " not approved " ) + digest_text( digest );

			return true;
		}

		// "<id> <anchor> at <x> <y>"
		bool content_element_item( message_reader_t& reader, std::string& item ) {
			std::string place;

			if( !reader.text( item ) || item.empty( ) || !reader.text( place ) )
				return false;

			item += " " + place;

			return true;
		}

		// "<count> <stream> messages, <map> to <map> (<reason>, <moment> to <moment>)", a map "?" when it isn't known. an
		// older demo's ends after the maps.
		bool dropped_entry( message_reader_t& reader, entry_t& entry ) {
			std::uint32_t count{ };
			std::string   from, to, stream, reason, first, last;

			if( !reader.u32( count ) || !reader.text( from ) || !reader.text( to ) )
				return false;

			if( from.empty( ) )
				from = "?";

			if( to.empty( ) )
				to = "?";

			entry.m_name = "dropped";

			if( reader.done( ) ) {
				entry.m_value = std::to_string( count ) + " messages, " + from + " to " + to;
				return true;
			}

			if( !reader.text( stream ) || !reader.text( reason ) || !reader.text( first ) || !reader.text( last ) )
				return false;

			const std::string number = count == 0 ? "unknown" : std::to_string( count );

			entry.m_value = number + " " + stream + " messages, " + from + " to " + to;
			entry.m_value += " (" + reason + ", " + first + " to " + last + ")";

			return true;
		}

		// "<id in hex> <category>"
		bool run_id_entry( message_reader_t& reader, entry_t& entry ) {
			run_id_t    id{ };
			std::string category;

			if( !reader.bytes( id.data( ), id.size( ) ) || !reader.text( category ) )
				return false;

			entry.m_name  = "run id";
			entry.m_value = hex_text( id.data( ), id.size( ) ) + " " + category;

			return true;
		}

		// "<start>, <ticks> ticks, <file> <BLAKE3 or unreadable>"
		bool run_save_entry( message_reader_t& reader, entry_t& entry ) {
			std::string     start, file;
			std::uint32_t   ticks{ };
			blake3_digest_t digest{ };

			if( !reader.text( start ) || !reader.u32( ticks ) )
				return false;

			if( !reader.text( file ) || !reader.bytes( digest.data( ), digest.size( ) ) )
				return false;

			const std::string time = std::to_string( static_cast< std::int32_t >( ticks ) ) + " ticks";

			entry.m_name  = "run save";
			entry.m_value = start + ", " + time + ", " + file + " " + digest_text( digest );

			return true;
		}
	}

	bool client_entry( std::uint8_t type, message_reader_t& reader, entry_t& entry ) {
		switch( type ) {
		// a name and its value.
		case message_variable:
		case message_feature:
		case message_badge:
		case message_setting:
		case message_state:
		case message_input:
		case message_hash_missing:
			return reader.text( entry.m_name ) && reader.text( entry.m_value );

		// a value alone.
		case message_mode:
			return named_entry( "mode", reader, entry );

		case message_run_status:
			return named_entry( "run status", reader, entry );

		case message_timer:
			return named_entry( "timer", reader, entry );

		case message_test_mode:
			return named_entry( "test mode", reader, entry );

		case message_end:
			return named_entry( "end", reader, entry );

		// the ones with a layout of their own.
		case message_client:
			return build_entry( reader, entry );

		case message_timestamp:
			return timestamp_entry( reader, entry );

		case message_file:
			return file_entry( reader, entry );

		case message_pause:
			return pause_entry( reader, entry );

		case message_speedrun:
			return speedrun_entry( "finished", reader, entry );

		case message_splits:
			return speedrun_entry( "splits so far", reader, entry );

		case message_splits_more:
			return speedrun_entry( "splits", reader, entry );

		case message_run_id:
			return run_id_entry( reader, entry );

		case message_picture:
			return picture_entry( reader, entry );

		case message_place:
			return place_entry( reader, entry );

		case message_modpacks:
		case message_modpacks_more:
			return list_entry( "modpacks", reader, entry, &modpack_item );

		case message_content_mods:
		case message_content_mods_more:
			return list_entry( "content mods", reader, entry, &content_mod_item );

		case message_content_hud:
		case message_content_hud_more:
			return list_entry( "content HUD", reader, entry, &content_element_item );

		case message_dropped:
			return dropped_entry( reader, entry );

		case message_run_save:
			return run_save_entry( reader, entry );

		default:
			return timing_entry( type, reader, entry ) || game_entry( type, reader, entry ) ||
			       gameplay_entry( type, reader, entry ) || run_entry( type, reader, entry ) ||
			       input_entry( type, reader, entry );
		}
	}
}
