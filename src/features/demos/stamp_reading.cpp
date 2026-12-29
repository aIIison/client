#include "stamp_format.h"

#include "demo_files/demo_reader.h"
#include "demos.h"
#include "files.h"
#include "run_messages.h"
#include "stamp_messages.h"

#include <algorithm>
#include <cstring>
#include <utility>

// reads the data and the signature in a demo back and checks them against the format, as a verifier does.
// a broken file is a problem in the report, never an error.
namespace p2sr::demos::stamp {
	namespace {
		// a problem of the demo, not of one tick.
		constexpr std::int32_t no_tick{ INT32_MIN };

		// one line per kind of problem is enough to say what's wrong.
		constexpr std::size_t max_problems{ 64 };

		void problem( report_t& report, std::int32_t tick, const std::string& text ) {
			if( report.m_problems.size( ) >= max_problems )
				return;

			const std::string where = tick == no_tick ? "" : "tick " + std::to_string( tick ) + ": ";
			report.m_problems.push_back( where + text );
		}

		bool printable( char character ) noexcept {
			return character > 0x20 && character < 0x7f;
		}

		bool allowed_name( const std::string& name ) noexcept {
			return !name.empty( ) && name.size( ) <= max_name && std::all_of( name.begin( ), name.end( ), &printable );
		}
	}

	bool valid_name( const char* name ) noexcept {
		return name && allowed_name( name );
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

	// -- the signature after the stop --

	namespace {
		// custom data at tick -1, slot 0, callback 0.
		bool signature_frame( const frame_t& frame ) noexcept {
			const bool placed = frame.m_tick == -1 && frame.m_slot == 0 && frame.m_number == 0;

			return frame.m_command == sdk::dem_customdata && placed;
		}

		// the block's head up to its spec version: a cursor of 0xFF bytes, then the id.
		bool signature_head( message_reader_t& reader, std::uint8_t& version ) noexcept {
			std::array< std::uint8_t, cursor_bytes > cursor{ };
			std::uint8_t                             id{ };

			if( !reader.bytes( cursor.data( ), cursor.size( ) ) || !reader.byte( id ) || !reader.byte( version ) )
				return false;

			const bool no_cursor = std::all_of( cursor.begin( ), cursor.end( ),
			                                    []( std::uint8_t byte ) { return byte == 0xff; } );

			return no_cursor && id == plugin_signature_id;
		}

		// the summary, the checksum and the signature, with nothing after them.
		bool signature_body( message_reader_t& reader, report_t& report, signature::signature_t& signature ) {
			if( !reader.entries( report.m_summary ) || !reader.u32( report.m_client_crc ) )
				return false;

			return reader.bytes( signature.data( ), signature.size( ) ) && reader.done( );
		}

		// the PLUGIN_SIGNATURE frame after the stop: its fields into report, and whether its signature holds.
		void read_signature( const std::uint8_t* bytes, std::size_t size, const frame_t& frame,
		                     const signature::trusted_keys_t& keys, report_t& report ) {
			report.m_signed = signed_t::invalid;

			if( !signature_frame( frame ) ) {
				problem(
				    report, no_tick,
				    "the frame after the stop isn't a PLUGIN_SIGNATURE (custom data at tick -1, slot 0, callback 0)" );
				return;
			}

			// its head.
			message_reader_t reader{ frame.m_body, frame.m_body_size, 0 };
			std::uint8_t     version{ };

			if( !signature_head( reader, version ) ) {
				problem( report, no_tick, "the frame after the stop isn't a PLUGIN_SIGNATURE (0xFF cursor, 0x16)" );
				return;
			}

			if( version != spec_version ) {
				problem( report, no_tick,
				         "the signature block is of spec version " + std::to_string( version ) + ", not " +
				             std::to_string( spec_version ) );
				return;
			}

			// what it signs with.
			signature::signature_t signature{ };

			if( !signature_body( reader, report, signature ) ) {
				problem( report, no_tick, "the signature block is malformed" );
				return;
			}

			// it covers every byte of the file before it: the demo, then the block's head, the summary and the
			// checksum.
			signature::key_kind_t kind{ };

			if( !signature::check( signature, keys, bytes, size - signature.size( ), kind ) ) {
				problem( report, no_tick, "the signature doesn't hold: the demo changed after it was signed" );
				return;
			}

			report.m_signed = kind == signature::key_kind_t::release ? signed_t::release : signed_t::development;
		}

		// steps 2 and 3 of the check: exactly one PLUGIN_SIGNATURE after the stop, and its signature holds.
		void check_end( const std::uint8_t* bytes, std::size_t size, const std::vector< frame_t >& after,
		                const signature::trusted_keys_t& keys, report_t& report ) {
			if( after.empty( ) ) {
				problem( report, no_tick, "no PLUGIN_SIGNATURE after the stop" );
				return;
			}

			if( after.size( ) == 1 ) {
				read_signature( bytes, size, after.front( ), keys, report );
				return;
			}

			report.m_signed = signed_t::invalid;
			problem( report, no_tick,
			         std::to_string( after.size( ) ) +
			             " frames after the stop; the format allows one PLUGIN_SIGNATURE only" );
		}
	}

	// -- the messages before the stop --

	namespace {
		// SourceAutoRecord's message ids from before the format.
		bool legacy_id( std::uint8_t id ) noexcept {
			return ( id >= 0x01 && id <= 0x14 ) || id >= 0xfe;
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

			// another message has no place here.
			if( legacy_id( id ) )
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

			for( const plugin_entry_t& entry : report.m_records.back( ).m_entries ) {
				if( entry.m_kind == kind_registered && entry.m_name == name )
					return true;
			}

			return false;
		}

		// a loaded-plugin record, or more of the one before.
		void read_record( std::int32_t tick, std::uint8_t type, message_reader_t& reader, report_t& report ) {
			if( type == message_record || report.m_records.empty( ) )
				report.m_records.push_back( { tick, {} } );

			if( !reader.entries( report.m_records.back( ).m_entries ) || !reader.done( ) )
				problem( report, tick, "a malformed loaded-plugin record" );
		}

		// a list that may take several messages, by the type of its further ones; message_record (no such list) for any
		// other type.
		message_t list_of( std::uint8_t more_type ) noexcept {
			switch( more_type ) {
			case message_modpacks_more:
				return message_modpacks;

			case message_content_mods_more:
				return message_content_mods;

			case message_content_hud_more:
				return message_content_hud;

			case message_mounts_more:
				return message_mounts;

			default:
				return message_record;
			}
		}

		// more of the list just before: its entry goes on.
		void add_to_list( std::int32_t tick, message_t list, const entry_t& more, report_t& report ) {
			const bool after_list = !report.m_entries.empty( ) && report.m_entries.back( ).m_type == list;

			if( !after_list || report.m_entries.back( ).m_value == "none" ) {
				problem( report, tick, "more " + more.m_name + " without a list of them just before" );
				return;
			}

			// a mount may have any character in its name but the end of a line.
			if( more.m_value != "none" )
				report.m_entries.back( ).m_value += ( list == message_mounts ? "\n" : "; " ) + more.m_value;
		}

		// "<splits>; total <n> ticks" without the total, which it gives.
		std::string splits_alone( const std::string& value, std::int64_t& total ) {
			constexpr std::string_view label{ "; total " };
			const std::size_t          at = value.rfind( label );

			if( at == std::string::npos )
				return { };

			total += std::strtoll( value.c_str( ) + at + label.size( ), nullptr, 10 );

			return value.substr( 0, at );
		}

		// more of the run's splits just before: they are one list, with one total.
		void add_splits( std::int32_t tick, const entry_t& more, report_t& report ) {
			const message_t before = report.m_entries.empty( ) ? message_record : report.m_entries.back( ).m_type;

			if( before != message_speedrun && before != message_splits ) {
				problem( report, tick, "more splits without a run's just before" );
				return;
			}

			std::int64_t      total{ };
			std::string&      splits = report.m_entries.back( ).m_value;
			const std::string head   = splits_alone( splits, total );
			const std::string rest   = splits_alone( more.m_value, total );

			splits = head + ", " + rest + "; total " + std::to_string( total ) + " ticks";
		}

		// what message_held says of the next message, and whether what the file starts with was late itself.
		struct held_reading_t {
			std::string m_moment;
			file_part_t m_part{ };
			bool        m_late_start{ };
		};

		bool read_held( message_reader_t& reader, held_reading_t& held ) {
			std::uint8_t part{ };

			if( !reader.text( held.m_moment ) || !reader.byte( part ) ||
			    part >= static_cast< std::uint8_t >( file_part_t::count ) )
				return false;

			held.m_part       = static_cast< file_part_t >( part );
			held.m_late_start = held.m_late_start || held.m_part == file_part_t::start;

			return true;
		}

		// a message of the client's own, from its type byte on.
		void read_client_message( std::int32_t tick, std::uint8_t version, message_reader_t& reader, held_reading_t& held,
		                          report_t& report ) {
			const std::string moment = std::exchange( held.m_moment, { } );
			std::uint8_t      type{ };

			if( version != format_version || !reader.byte( type ) ) {
				problem( report, tick,
				         "a client message of format version " + std::to_string( version ) +
				             " this reader doesn't know" );
				return;
			}

			if( type == message_record || type == message_record_more ) {
				read_record( tick, type, reader, report );
				return;
			}

			if( type == message_held ) {
				if( !read_held( reader, held ) )
					problem( report, tick, "a moment that doesn't read" );

				return;
			}

			// any other message is an entry.
			entry_t entry{ tick, static_cast< message_t >( type ), { }, { }, false, moment };
			tell_run( type, reader, report.m_runs );

			if( !client_entry( type, reader, entry ) ) {
				problem( report, tick, "a client message of type " + std::to_string( type ) + " that doesn't read" );
				return;
			}

			if( type == message_splits_more ) {
				add_splits( tick, entry, report );
				return;
			}

			if( const message_t list = list_of( type ); list != message_record ) {
				add_to_list( tick, list, entry, report );
				return;
			}

			if( moment.empty( ) ) {
				// the ones at the first tick are the snapshot, later ones its changes. a snapshot that was late is whole
				// when they come.
				const bool first = report.m_entries.empty( );
				entry.m_change   = !first && ( held.m_late_start || tick > report.m_entries.front( ).m_tick );
			}
			else {
				entry.m_before = held.m_part == file_part_t::before;
				entry.m_change = held.m_part != file_part_t::start;
			}

			report.m_entries.push_back( std::move( entry ) );
		}

		// a client message whose type byte, the next one, is a record's.
		bool record_next( const message_reader_t& reader ) noexcept {
			if( reader.m_offset >= reader.m_size )
				return false;

			const std::uint8_t type = reader.m_bytes[ reader.m_offset ];

			return type == message_record || type == message_record_more;
		}

		// steps 5 and 6: a custom data frame before the stop. every PLUGIN_DATA comes from a name the record in
		// effect lists.
		void read_plugin_data( const frame_t& frame, held_reading_t& held, report_t& report ) {
			message_reader_t reader{ frame.m_body, frame.m_body_size, cursor_bytes };

			if( !holds_plugin_data( frame, reader, report ) )
				return;

			if( frame.m_tick < 0 )
				problem( report, frame.m_tick, "PLUGIN_DATA while the demo tick is below 0" );

			// whose is it?
			plugin_message_t plugin{ frame.m_tick, { }, 0, {} };

			if( !reader.short_text( plugin.m_name ) || !allowed_name( plugin.m_name ) ||
			    !reader.byte( plugin.m_version ) ) {
				problem( report, frame.m_tick, "a malformed PLUGIN_DATA envelope" );
				return;
			}

			// a record is what lists the client, so it comes before the client is listed.
			const bool from_client = plugin.m_name == client_name;
			const bool is_record   = from_client && record_next( reader );

			if( !is_record && !listed( report, plugin.m_name ) )
				problem( report, frame.m_tick,
				         "PLUGIN_DATA from \"" + plugin.m_name +
				             "\", which the loaded-plugin record in effect doesn't list" );

			if( from_client ) {
				read_client_message( frame.m_tick, plugin.m_version, reader, held, report );
				return;
			}

			// another plugin's data is kept as it is.
			held.m_moment.clear( );
			plugin.m_data.assign( frame.m_body + reader.m_offset, frame.m_body + frame.m_body_size );
			report.m_plugin_data.push_back( std::move( plugin ) );
		}
	}

	// -- the records against the signature --

	namespace {
		// what a record's entry says, for a problem's text.
		std::string describe( const plugin_entry_t& entry ) {
			const std::string name = entry.m_name.empty( ) ? "" : entry.m_name + " ";
			const std::string hash = blake3_hex( entry.m_hash ).substr( 0, 16 );

			return std::string( kind_name( entry.m_kind ) ) + " " + name + entry.m_file + " " + hash;
		}

		void check_record( const record_t& record, report_t& report ) {
			const std::vector< plugin_entry_t >& summary = report.m_summary;

			for( const plugin_entry_t& entry : record.m_entries ) {
				if( std::find( summary.begin( ), summary.end( ), entry ) != summary.end( ) )
					continue;

				problem( report, record.m_tick,
				         "the record lists " + describe( entry ) + ", which the signature's summary doesn't" );
			}
		}

		bool signature_holds( const report_t& report ) noexcept {
			return report.m_signed == signed_t::release || report.m_signed == signed_t::development;
		}

		// a signed demo's record entries are all in its summary.
		void check_records( report_t& report ) {
			if( signature_holds( report ) ) {
				for( const record_t& record : report.m_records )
					check_record( record, report );
			}

			if( report.m_records.empty( ) && report.m_signed != signed_t::missing )
				problem( report, no_tick, "a signed demo without a loaded-plugin record" );
		}
	}

	bool valid( const report_t& report ) noexcept {
		return report.m_demo && report.m_problems.empty( ) && signature_holds( report );
	}

	// -- a whole demo --

	namespace {
		// step 1: the custom data up to the stop, and every frame after it.
		struct sorted_frames_t {
			bool                   m_stopped{ };
			std::vector< frame_t > m_data;
			std::vector< frame_t > m_after;

			// always true: every frame is looked at.
			bool take( const frame_t& frame ) {
				if( m_stopped )
					m_after.push_back( frame );
				else if( frame.m_command == sdk::dem_stop )
					m_stopped = true;
				else if( frame.m_command == sdk::dem_customdata )
					m_data.push_back( frame );

				return true;
			}
		};
	}

	bool read( const std::uint8_t* bytes, std::size_t size, report_t& report, const signature::trusted_keys_t& keys ) {
		report = { };

		sdk::demoheader_t header{ };

		if( !parse_header( bytes, size, header ) )
			return false;

		// do its frames read to the stop, and to the file's end?
		sorted_frames_t frames;
		const bool      whole = walk_frames( bytes, size, sizeof( sdk::demoheader_t ), true,
		                                     [ & ]( const frame_t& frame ) { return frames.take( frame ); } );

		report.m_demo = whole && frames.m_stopped;

		if( !report.m_demo ) {
			problem( report, no_tick, "the demo's frames don't read to its stop" );
			return false;
		}

		// the signature first, then the messages, then one against the other.
		check_end( bytes, size, frames.m_after, keys, report );

		held_reading_t held;

		for( const frame_t& frame : frames.m_data )
			read_plugin_data( frame, held, report );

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

	// -- what a report says --

	const entry_t* find( const report_t& report, message_t type, const char* name ) noexcept {
		for( auto entry = report.m_entries.rbegin( ); entry != report.m_entries.rend( ); ++entry ) {
			if( !entry->m_before && entry->m_type == type && ( !name || entry->m_name == name ) )
				return &*entry;
		}

		return nullptr;
	}

	bool hash_available( const plugin_entry_t& entry ) noexcept {
		return entry.m_hash != blake3_digest_t{ };
	}

	std::vector< missing_hash_t > missing_hashes( const report_t& report ) {
		std::vector< missing_hash_t > missing;

		for( const plugin_entry_t& entry : report.m_summary ) {
			if( hash_available( entry ) )
				continue;

			// the client said why as it recorded.
			const entry_t* reason = find( report, message_hash_missing, entry.m_file.c_str( ) );
			missing.push_back( { entry, reason ? reason->m_value : "no reason recorded" } );
		}

		return missing;
	}

	history_t history( const report_t& report ) noexcept {
		for( const entry_t& entry : report.m_entries ) {
			if( entry.m_type == message_dropped || entry.m_lacks )
				return history_t::incomplete;
		}

		const bool ended = !report.m_entries.empty( ) && report.m_entries.back( ).m_type == message_end;

		return ended ? history_t::complete : history_t::unknown;
	}

	namespace {
		// how many Action commands a key ran: "; " stands between them.
		std::size_t count_actions( const std::string& actions ) noexcept {
			std::size_t count = 1;
			std::size_t at    = actions.find( "; " );

			while( at != std::string::npos ) {
				++count;
				at = actions.find( "; ", at + 2 );
			}

			return count;
		}
	}

	std::vector< std::string > input_flags( const report_t& report ) {
		std::vector< std::string > flags;

		for( const entry_t& entry : report.m_entries ) {
			if( entry.m_type != message_input )
				continue;

			const std::size_t actions = count_actions( entry.m_value );

			if( actions <= 1 )
				continue;

			const std::string when = entry.m_held.empty( ) ? "tick " + std::to_string( entry.m_tick ) : entry.m_held;

			flags.push_back( when + ": " + entry.m_name + " ran " + std::to_string( actions ) +
			                 " Action commands: " + entry.m_value );
		}

		return flags;
	}

	// -- a run's demo times --

	namespace {
		// a PLUGIN_DATA message of the client's that has a run's splits; reader is past its type byte then.
		bool client_speedrun( std::uint8_t id, message_reader_t& reader, std::uint8_t& type ) {
			std::string  name;
			std::uint8_t version{ };

			if( id != plugin_data_id )
				return false;

			if( !reader.short_text( name ) || name != client_name )
				return false;

			if( !reader.byte( version ) || version != format_version )
				return false;

			return reader.byte( type ) &&
			       ( type == message_speedrun || type == message_splits || type == message_splits_more );
		}

		// the last run's end wins, written by SourceAutoRecord or the client.
		struct run_end_t {
			std::vector< std::int32_t >& m_ticks;
			bool                         m_found{ };
			bool                         m_ended{ };  // the splits before are a finished run's, not the ones so far

			// always true: every frame is looked at.
			bool take( const frame_t& frame ) {
				if( frame.m_command == sdk::dem_customdata && frame.m_number == 0 && frame.m_body_size > cursor_bytes )
					take_message( { frame.m_body, frame.m_body_size, cursor_bytes } );

				return true;
			}

		private:
			void take_message( message_reader_t reader ) {
				std::uint8_t id{ };
				std::uint8_t type{ message_speedrun };
				reader.byte( id );

				// SAR's legacy message id is the client's type byte too.
				if( id != message_speedrun && !client_speedrun( id, reader, type ) )
					return;

				if( type != message_splits_more )
					m_ended = type == message_speedrun;

				std::vector< run_segment_t > segments;

				if( !m_ended || !speedrun_segments( reader, segments ) )
					return;

				if( type == message_speedrun )
					m_ticks.clear( );

				for( const run_segment_t& segment : segments )
					m_ticks.push_back( segment.m_ticks );

				m_found = true;
			}
		};
	}

	bool run_segments( const std::uint8_t* bytes, std::size_t size, std::vector< std::int32_t >& ticks ) {
		ticks.clear( );

		sdk::demoheader_t header{ };

		if( !parse_header( bytes, size, header ) )
			return false;

		// a demo cut short still has the runs that ended before.
		run_end_t end{ ticks };
		walk_frames( bytes, size, sizeof( sdk::demoheader_t ), false, [ & ]( const frame_t& frame ) { return end.take( frame ); } );

		return end.m_found;
	}
}
