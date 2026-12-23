#include "stamp_format.h"

#include "demo_files/demo_reader.h"
#include "demos.h"
#include "files.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

// reads the data and the signature in a demo back and checks them against the
// format, as a verifier does. a broken file is a problem in the report, never
// an error.
namespace p2sr::demos::stamp {
	namespace {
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

		// a file's BLAKE3 as a message carries it: all zero when it couldn't be read.
		std::string digest_text( const blake3_digest_t& digest ) {
			return digest == blake3_digest_t{ } ? std::string{ "unreadable" } : blake3_hex( digest );
		}

		bool picture_entry( message_reader_t& reader, entry_t& entry ) {
			std::string     file;
			blake3_digest_t digest{ };

			if( !reader.text( entry.m_name ) || !reader.text( file ) ||
			    !reader.bytes( digest.data( ), digest.size( ) ) )
				return false;

			entry.m_value = file + " " + digest_text( digest );

			return true;
		}

		// "<value> (<place> holds; <trigger>)", or "(own value; ...)".
		bool place_entry( message_reader_t& reader, entry_t& entry ) {
			std::string value, place, trigger;

			if( !reader.text( entry.m_name ) || !reader.text( value ) || !reader.text( place ) ||
			    !reader.text( trigger ) )
				return false;

			entry.m_value = value + " (" + ( place.empty( ) ? std::string{ "own value" } : place + " holds" ) + "; " +
			                trigger + ")";

			return true;
		}

		// "<name> <manifest BLAKE3 hash>" each, "; " between them (a
		// modpack's name has no ';'), or "none".
		bool modpacks_entry( message_reader_t& reader, entry_t& entry ) {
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

		bool dropped_entry( message_reader_t& reader, entry_t& entry ) {
			std::uint32_t count{ };
			std::string   from, to;

			if( !reader.u32( count ) || !reader.text( from ) || !reader.text( to ) )
				return false;

			entry.m_name  = "dropped";
			entry.m_value = std::to_string( count ) + " messages, " + ( from.empty( ) ? std::string{ "?" } : from ) +
			                " to " + ( to.empty( ) ? std::string{ "?" } : to );

			return true;
		}

		// "<start>, <ticks> ticks, <file> <BLAKE3 or unreadable>"
		bool run_save_entry( message_reader_t& reader, entry_t& entry ) {
			std::string start, file;

			std::uint32_t   ticks{ };
			blake3_digest_t digest{ };

			if( !reader.text( start ) || !reader.u32( ticks ) || !reader.text( file ) ||
			    !reader.bytes( digest.data( ), digest.size( ) ) )
				return false;

			entry.m_name  = "run save";
			entry.m_value = start + ", " + std::to_string( static_cast< std::int32_t >( ticks ) ) + " ticks, " + file +
			                " " + digest_text( digest );

			return true;
		}

		bool build_entry( message_reader_t& reader, entry_t& entry ) {
			std::uint32_t crc{ };
			std::string   build, version;

			if( !reader.u32( crc ) || !reader.text( build ) || !reader.text( version ) )
				return false;

			entry.m_name  = "client";
			entry.m_value = version + " (" + build + " build), binaries " + hex( crc );

			return true;
		}

		bool timestamp_entry( message_reader_t& reader, entry_t& entry ) {
			std::uint8_t time[ 7 ]{ };

			if( !reader.bytes( time, sizeof( time ) ) )
				return false;

			char text[ 40 ]{ };
			std::snprintf( text, sizeof( text ), "%04u-%02u-%02u %02u:%02u:%02u UTC",
			               static_cast< unsigned >( time[ 0 ] | time[ 1 ] << 8 ), time[ 2 ] + 1u, time[ 3 ], time[ 4 ],
			               time[ 5 ], time[ 6 ] );
			entry.m_name  = "timestamp";
			entry.m_value = text;

			return true;
		}

		// "<ticks> ticks paused, timed: <counted> ticks counted" or
		// "..., untimed"; an older demo has no count.
		bool pause_entry( message_reader_t& reader, entry_t& entry ) {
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

		// one of the client's messages (after its type byte) as an entry.
		bool client_entry( std::uint8_t type, message_reader_t& reader, entry_t& entry ) {
			switch( type ) {
			case message_variable:
			case message_feature:
			case message_badge:
			case message_setting:
			case message_input:
			case message_hash_missing:
				return reader.text( entry.m_name ) && reader.text( entry.m_value );
			case message_picture:
				return picture_entry( reader, entry );
			case message_place:
				return place_entry( reader, entry );
			case message_modpacks:
			case message_modpacks_more:
				return modpacks_entry( reader, entry );
			case message_dropped:
				return dropped_entry( reader, entry );
			case message_run_save:
				return run_save_entry( reader, entry );
			case message_mode:
			case message_run_status:
			case message_timer:
			case message_test_mode:
				entry.m_name = type == message_mode         ? "mode"
				               : type == message_run_status ? "run status"
				               : type == message_timer      ? "timer"
				                                            : "test mode";
				return reader.text( entry.m_value );

			case message_client:
				return build_entry( reader, entry );
			case message_timestamp:
				return timestamp_entry( reader, entry );
			case message_file: {
				std::uint32_t crc{ };
				const bool    read = reader.u32( crc ) && reader.text( entry.m_name );

				entry.m_value = hex( crc );
				return read;
			}
			case message_pause:
				return pause_entry( reader, entry );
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

		// step 1: the custom data up to the stop, and every frame after it.
		void sort_frame( const frame_t& frame, bool& stopped, std::vector< frame_t >& data,
		                 std::vector< frame_t >& after ) {
			if( stopped )
				after.push_back( frame );
			else if( frame.m_command == command_stop )
				stopped = true;
			else if( frame.m_command == command_custom_data )
				data.push_back( frame );
		}

		// steps 2 and 3 of the check: exactly one PLUGIN_SIGNATURE after the
		// stop, and its signature holds.
		void check_end( const std::uint8_t* bytes, std::size_t size, const std::vector< frame_t >& after,
		                const signature::trusted_keys_t& keys, report_t& report ) {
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
		}

		// the custom data frame holds a PLUGIN_DATA message: reader is past its id then.
		bool holds_plugin_data( const frame_t& frame, message_reader_t& reader, report_t& report ) {
			// -1 is the engine's own table of callback names, at the start.
			if( frame.m_number == -1 )
				return false;

			if( frame.m_number != 0 ) {
				problem( report, frame.m_tick,
				         "custom data on callback " + std::to_string( frame.m_number ) +
				             "; the format uses callback 0 only" );
				return false;
			}

			// the radial menu's own cursor.
			if( frame.m_body_size <= cursor_bytes )
				return false;

			std::uint8_t id{ };
			reader.byte( id );

			if( id == plugin_data_id )
				return true;

			if( ( id >= 0x01 && id <= 0x14 ) || id == 0xfe || id == 0xff )
				++report.m_legacy;

			problem( report, frame.m_tick,
			         id == plugin_signature_id
			             ? "a PLUGIN_SIGNATURE before the stop"
			             : "message id " + std::to_string( id ) + " isn't PLUGIN_DATA (legacy or unknown)" );

			return false;
		}

		// the record in effect lists the name as registered.
		bool listed( const report_t& report, const std::string& name ) noexcept {
			if( report.m_records.empty( ) )
				return false;

			const std::vector< plugin_entry_t >& entries = report.m_records.back( ).m_entries;

			return std::any_of( entries.begin( ), entries.end( ), [ & ]( const plugin_entry_t& entry ) {
				return entry.m_kind == kind_registered && entry.m_name == name;
			} );
		}

		// a message of the client's own, from its type byte on.
		void read_client_message( std::int32_t tick, std::uint8_t version, message_reader_t& reader,
		                          report_t& report ) {
			std::uint8_t type{ };

			if( version != format_version || !reader.byte( type ) ) {
				problem( report, tick,
				         "a client message of format version " + std::to_string( version ) +
				             " this reader doesn't know" );
				return;
			}

			if( type == message_record || type == message_record_more ) {
				if( type == message_record || report.m_records.empty( ) )
					report.m_records.push_back( { tick, {} } );

				if( !reader.entries( report.m_records.back( ).m_entries ) || !reader.done( ) )
					problem( report, tick, "a malformed loaded-plugin record" );

				return;
			}

			entry_t entry{ tick, static_cast< message_t >( type ), { }, { }, false };

			if( !client_entry( type, reader, entry ) ) {
				problem( report, tick, "a client message of type " + std::to_string( type ) + " that doesn't read" );
				return;
			}

			// more of the modpacks just listed: their entry goes on.
			if( type == message_modpacks_more ) {
				entry_t* list = report.m_entries.empty( ) || report.m_entries.back( ).m_type != message_modpacks
				                    ? nullptr
				                    : &report.m_entries.back( );

				if( !list || list->m_value == "none" )
					problem( report, tick, "more modpacks without a list of them just before" );
				else if( entry.m_value != "none" )
					list->m_value += "; " + entry.m_value;

				return;
			}

			entry.m_change = !report.m_entries.empty( ) && tick > report.m_entries.front( ).m_tick;
			report.m_entries.push_back( std::move( entry ) );
		}

		// steps 5 and 6: a custom data frame before the stop. every PLUGIN_DATA
		// comes from a name the record in effect lists.
		void read_plugin_data( const frame_t& frame, report_t& report ) {
			message_reader_t reader{ frame.m_body, frame.m_body_size, cursor_bytes };

			if( !holds_plugin_data( frame, reader, report ) )
				return;

			if( frame.m_tick < 0 )
				problem( report, frame.m_tick, "PLUGIN_DATA while the demo tick is below 0" );

			plugin_message_t plugin{ frame.m_tick, { }, 0, {} };

			if( !reader.short_text( plugin.m_name ) || !printable( plugin.m_name ) ||
			    !reader.byte( plugin.m_version ) ) {
				problem( report, frame.m_tick, "a malformed PLUGIN_DATA envelope" );
				return;
			}

			const bool client_message = plugin.m_name == client_name;
			const bool is_record      = client_message && reader.m_offset < reader.m_size &&
			                       ( frame.m_body[ reader.m_offset ] == message_record ||
			                         frame.m_body[ reader.m_offset ] == message_record_more );

			if( !is_record && !listed( report, plugin.m_name ) )
				problem( report, frame.m_tick,
				         "PLUGIN_DATA from \"" + plugin.m_name +
				             "\", which the loaded-plugin record in effect doesn't list" );

			if( client_message ) {
				read_client_message( frame.m_tick, plugin.m_version, reader, report );
				return;
			}

			plugin.m_data.assign( frame.m_body + reader.m_offset, frame.m_body + frame.m_body_size );
			report.m_plugin_data.push_back( std::move( plugin ) );
		}

		// a signed demo's record entries are all in its summary.
		void check_records( report_t& report ) {
			if( report.m_signed == signed_t::development || report.m_signed == signed_t::release ) {
				for( const record_t& record : report.m_records ) {
					for( const plugin_entry_t& entry : record.m_entries ) {
						if( std::find( report.m_summary.begin( ), report.m_summary.end( ), entry ) ==
						    report.m_summary.end( ) )
							problem( report, record.m_tick,
							         "the record lists " + describe( entry ) +
							             ", which the signature's summary doesn't" );
					}
				}
			}

			if( report.m_records.empty( ) && report.m_signed != signed_t::missing )
				problem( report, INT32_MIN, "a signed demo without a loaded-plugin record" );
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

	bool valid( const report_t& report ) noexcept {
		return report.m_demo && report.m_problems.empty( ) &&
		       ( report.m_signed == signed_t::release || report.m_signed == signed_t::development );
	}

	bool read( const std::uint8_t* bytes, std::size_t size, report_t& report, const signature::trusted_keys_t& keys ) {
		report = { };

		demo_header_t header{ };

		if( !parse_header( bytes, size, header ) )
			return false;

		bool                   stopped{ };
		std::vector< frame_t > after;
		std::vector< frame_t > data;

		report.m_demo = walk_frames( bytes, size, header_size, true, [ & ]( const frame_t& frame ) {
			sort_frame( frame, stopped, data, after );
			return true;
		} );

		if( !report.m_demo || !stopped ) {
			report.m_demo = false;
			problem( report, INT32_MIN, "the demo's frames don't read to its stop" );
			return false;
		}

		check_end( bytes, size, after, keys, report );

		for( const frame_t& frame : data )
			read_plugin_data( frame, report );

		check_records( report );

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

	namespace {
		// a run's end the client or SourceAutoRecord wrote; its segments replace ticks.
		bool read_segments( const frame_t& frame, std::vector< std::int32_t >& ticks ) {
			if( frame.m_command != command_custom_data || frame.m_number != 0 || frame.m_body_size <= cursor_bytes )
				return false;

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

			if( !legacy && !client )
				return false;

			std::vector< std::int32_t > read;

			if( !speedrun_segments( reader,
			                        [ & ]( const std::string&, std::int32_t segment ) { read.push_back( segment ); } ) )
				return false;

			ticks = std::move( read );

			return true;
		}
	}

	bool run_segments( const std::uint8_t* bytes, std::size_t size, std::vector< std::int32_t >& ticks ) {
		ticks.clear( );

		demo_header_t header{ };
		bool          found{ };

		if( !parse_header( bytes, size, header ) )
			return false;

		walk_frames( bytes, size, header_size, false, [ & ]( const frame_t& frame ) {
			found = read_segments( frame, ticks ) || found;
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
