#include "game_stamps.h"

#include "counted_messages.h"
#include "text.h"

#include <algorithm>

namespace p2sr::demos::stamp {
	namespace {
		constexpr const char* kind_names[]{ "file", "folder", "root folder", "archive", "mounts" };

		// longer texts of others are cut, so the message always fits.
		constexpr std::size_t max_text{ 512 };

		std::string cut( const std::string& text ) {
			return text.substr( 0, whole_length( text.c_str( ), std::min( text.size( ), max_text ) ) );
		}
	}

	const char* content_kind_name( std::uint8_t kind ) noexcept {
		return kind <= content_mounts ? kind_names[ kind ] : "unknown";
	}

	// -- building --

	namespace {
		void put_mount( MessageWriter& message, const mount_t& mount ) noexcept {
			message.byte( mount.m_kind );
			message.text( mount.m_name.c_str( ) );
		}

		std::size_t mount_size( const mount_t& mount ) noexcept {
			return 1 + mount.m_name.size( ) + 1;
		}

		void put_file( MessageWriter& message, const archive_file_t& file ) noexcept {
			message.text( file.m_path.c_str( ) );
			message.u32( file.m_crc );
		}

		std::size_t file_size( const archive_file_t& file ) noexcept {
			return file.m_path.size( ) + 1 + 4;
		}
	}

	std::vector< MessageWriter > mounts( const std::vector< mount_t >& items ) {
		return counted_messages( message_mounts, message_mounts_more, items, &mount_size, &put_mount );
	}

	MessageWriter unread( content_kind_t kind, const std::string& name, const char* reason ) {
		MessageWriter out = message( message_unread );
		out.byte( kind );
		out.text( cut( name ).c_str( ) );
		out.text( reason );

		return out;
	}

	std::vector< MessageWriter > archive( const archive_t& archive ) {
		MessageWriter head = message( message_archive );
		head.text( cut( archive.m_name ).c_str( ) );
		head.u32( archive.m_count );
		head.bytes( archive.m_hash.data( ), archive.m_hash.size( ) );
		head.text( archive.m_result.c_str( ) );

		std::vector< MessageWriter > messages{ head };

		if( archive.m_files.empty( ) )
			return messages;

		const std::vector< MessageWriter > files = counted_messages( message_archive_files, message_archive_files,
		                                                             archive.m_files, &file_size, &put_file );
		messages.insert( messages.end( ), files.begin( ), files.end( ) );

		return messages;
	}

	MessageWriter files_result( const char* result, const file_counts_t& counts ) noexcept {
		MessageWriter out = message( message_files_result );
		out.text( result );
		out.u32( counts.m_files );
		out.u32( counts.m_files_unread );
		out.u32( counts.m_folders_unread );
		out.u32( counts.m_archives );
		out.u32( counts.m_archives_unread );

		return out;
	}

	MessageWriter script( const script_t& script ) {
		MessageWriter out = message( message_script );
		out.text( script.m_machine.c_str( ) );
		out.u32( script.m_number );
		out.text( script.m_phase );
		out.text( cut( script.m_name ).c_str( ) );
		out.u32( script.m_size );
		out.bytes( script.m_hash.data( ), script.m_hash.size( ) );
		out.text( script.m_problem );

		return out;
	}

	MessageWriter script_watch( const char* problem ) noexcept {
		return pair_message( message_script_watch, problem ? "not observed" : "observed", problem ? problem : "" );
	}

	// -- reading --

	namespace {
		// each item of a counted list on a line of its own, or "none".
		bool lines_entry( const char* name, message_reader_t& reader, entry_t& entry,
		                  bool ( *read_item )( message_reader_t& reader, std::string& item ) ) {
			std::uint8_t count{ };

			if( !reader.byte( count ) )
				return false;

			for( std::uint8_t index = 0; index < count; ++index ) {
				std::string item;

				if( !read_item( reader, item ) )
					return false;

				// a VPK can name a file anything.
				std::replace( item.begin( ), item.end( ), '\n', '?' );
				entry.m_value += ( index ? "\n" : "" ) + item;
			}

			entry.m_name = name;

			if( count == 0 )
				entry.m_value = "none";

			return true;
		}

		// "archive portal2/pak01_dir.vpk"
		bool mount_item( message_reader_t& reader, std::string& item ) {
			std::uint8_t kind{ };
			std::string  name;

			if( !reader.byte( kind ) || kind > content_mounts || !reader.text( name ) )
				return false;

			item = std::string{ content_kind_name( kind ) } + " " + name;

			return true;
		}

		// "<CRC-32> <path>", as a file's checksum is shown.
		bool archive_file_item( message_reader_t& reader, std::string& item ) {
			std::string   path;
			std::uint32_t crc{ };

			if( !reader.text( path ) || !reader.u32( crc ) )
				return false;

			item = crc_text( crc ) + " " + path;

			return true;
		}

		// "folder portal2/scripts" and why.
		bool unread_entry( message_reader_t& reader, entry_t& entry ) {
			std::uint8_t kind{ };
			std::string  name;

			if( !reader.byte( kind ) || kind > content_mounts || !reader.text( name ) || !reader.text( entry.m_value ) )
				return false;

			entry.m_name = std::string{ content_kind_name( kind ) } + " " + name;

			return true;
		}

		// "<entries> entries, directory <BLAKE3 or unreadable>, <result>"
		bool archive_entry( message_reader_t& reader, entry_t& entry ) {
			std::uint32_t   count{ };
			blake3_digest_t hash{ };
			std::string     result;

			if( !reader.text( entry.m_name ) || !reader.u32( count ) )
				return false;

			if( !reader.bytes( hash.data( ), hash.size( ) ) || !reader.text( result ) )
				return false;

			entry.m_value = std::to_string( count ) + " entries, directory " + digest_text( hash ) + ", " + result;

			return true;
		}

		// "<result>: <n> files with a checksum and <n> without, <n> folders not listed, <n> VPKs and <n> without a whole list"
		bool files_result_entry( message_reader_t& reader, entry_t& entry ) {
			std::uint32_t files{ }, files_unread{ }, folders_unread{ }, archives{ }, archives_unread{ };

			if( !reader.text( entry.m_value ) || !reader.u32( files ) || !reader.u32( files_unread ) )
				return false;

			if( !reader.u32( folders_unread ) || !reader.u32( archives ) || !reader.u32( archives_unread ) )
				return false;

			entry.m_name = "game files";
			entry.m_value += ": " + std::to_string( files ) + " files with a checksum and " +
			                 std::to_string( files_unread ) + " without, " + std::to_string( folders_unread ) +
			                 " folders not listed, " + std::to_string( archives ) + " VPKs with a whole list and " +
			                 std::to_string( archives_unread ) + " without";

			return true;
		}

		// "server 3, 12, loading: glados.nut, 1234 bytes, BLAKE3 <hash>", or the problem in the hash's place.
		bool script_entry( message_reader_t& reader, entry_t& entry ) {
			script_t      script;
			std::string   phase, problem;
			std::uint32_t number{ }, size{ };

			if( !reader.text( script.m_machine ) || !reader.u32( number ) || !reader.text( phase ) )
				return false;

			if( !reader.text( script.m_name ) || !reader.u32( size ) )
				return false;

			if( !reader.bytes( script.m_hash.data( ), script.m_hash.size( ) ) || !reader.text( problem ) )
				return false;

			const std::string name = script.m_name.empty( ) ? "(no name)" : script.m_name;
			const std::string hash = problem.empty( ) ? "BLAKE3 " + blake3_hex( script.m_hash ) : problem;

			entry.m_name  = script.m_machine + ", " + std::to_string( number ) + ", " + phase;
			entry.m_value = name + ", " + std::to_string( size ) + " bytes, " + hash;

			return true;
		}
	}

	bool game_entry( std::uint8_t type, message_reader_t& reader, entry_t& entry ) {
		switch( type ) {
		case message_mounts:
		case message_mounts_more:
			return lines_entry( "mounts", reader, entry, &mount_item );

		case message_unread:
			return unread_entry( reader, entry );

		case message_archive:
			return archive_entry( reader, entry );

		case message_archive_files:
			return lines_entry( "archive entries", reader, entry, &archive_file_item );

		case message_files_result:
			return files_result_entry( reader, entry );

		case message_script:
			return script_entry( reader, entry );

		case message_script_watch:
			return reader.text( entry.m_name ) && reader.text( entry.m_value );

		default:
			return false;
		}
	}

	// -- what a report says --

	std::string files_text( const report_t& report ) {
		const entry_t* result = find( report, message_files_result );

		return result ? result->m_value : "not recorded, by an older client or by none";
	}

	std::string scripts_text( const report_t& report ) {
		const entry_t* watch = find( report, message_script_watch );

		if( !watch )
			return "not recorded, by an older client or by none";

		if( !watch->m_value.empty( ) )
			return "NOT OBSERVED, " + watch->m_value;

		std::size_t inputs{ }, unhashed{ };

		for( const entry_t& entry : report.m_entries ) {
			if( entry.m_type != message_script )
				continue;

			++inputs;
			unhashed += entry.m_value.find( "NOT HASHED" ) != std::string::npos ? 1 : 0;
		}

		return "observed, " + std::to_string( inputs ) + " compile inputs, " + std::to_string( unhashed ) +
		       " of them without a hash";
	}
}
