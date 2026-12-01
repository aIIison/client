#include "run_saves.h"

#include "files.h"
#include "text.h"

#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <system_error>

namespace p2sr::fullgame {
	namespace {
		namespace fs = std::filesystem;

		// the header's five 32-bit fields.
		constexpr std::size_t header_size{ 20 };
		// more than any save's symbol table and GameHeader: Portal 2's table
		// is about 4 KB.
		constexpr std::size_t check_size{ 64 * 1024 };
		// the symbol table has a slot per hash bucket, used or not.
		constexpr std::uint32_t max_symbols{ 0x10000 };
		// GameHeader's fields after its own record; mapName is the first.
		constexpr std::size_t max_header_fields{ 8 };

		std::uint32_t read_u32( const unsigned char* at ) noexcept {
			return static_cast< std::uint32_t >( at[ 0 ] ) | static_cast< std::uint32_t >( at[ 1 ] ) << 8 | static_cast< std::uint32_t >( at[ 2 ] ) << 16 |
			       static_cast< std::uint32_t >( at[ 3 ] ) << 24;
		}

		std::uint16_t read_u16( const unsigned char* at ) noexcept {
			return static_cast< std::uint16_t >( at[ 0 ] | at[ 1 ] << 8 );
		}

		std::int64_t age_seconds( const fs::file_time_type& written ) {
			const auto age = fs::file_time_type::clock::now( ) - written;
			return std::chrono::duration_cast< std::chrono::seconds >( age ).count( );
		}

		// the first size bytes of the file (fewer when it is shorter); false
		// when it can't be opened.
		bool read_start( const std::string& path, std::string& out, std::size_t size ) {
			std::ifstream file{ fs::u8path( path ), std::ios::binary };
			if( !file )
				return false;

			out.resize( size );
			file.read( &out[ 0 ], static_cast< std::streamsize >( size ) );
			out.resize( static_cast< std::size_t >( file.gcount( ) ) );

			return true;
		}
	}

	bool input_matches( const rule_t& rule, const char* target_name, const char* input_name, const char* parameter ) noexcept {
		return rule.m_kind == rule_kind_t::entity && target_name && input_name && equal_without_case( target_name, rule.m_target_name ) &&
		       equal_without_case( input_name, rule.m_input_name ) && ( !rule.m_parameter || ( parameter && equal_without_case( parameter, rule.m_parameter ) ) );
	}

	save_check_t check_save( const void* bytes, std::size_t size ) noexcept {
		const auto* data = static_cast< const unsigned char* >( bytes );
		if( !data || size < header_size || std::memcmp( data, "JSAV", 4 ) != 0 )
			return save_check_t::not_a_save;

		const std::uint32_t symbol_count = read_u32( data + 12 );
		const std::uint32_t table_size   = read_u32( data + 16 );
		if( symbol_count == 0 || symbol_count > max_symbols || table_size > size - header_size )
			return save_check_t::not_a_save;

		// the symbols are names one after another, an empty one for each
		// unused slot; a record names its field by the symbol's index.
		const auto*   table = reinterpret_cast< const char* >( data + header_size );
		std::uint32_t game_header{ max_symbols };
		std::uint32_t map_name{ max_symbols };
		std::size_t   at = 0;
		for( std::uint32_t symbol = 0; symbol < symbol_count; ++symbol ) {
			const void* end = std::memchr( table + at, '\0', table_size - at );
			if( !end )
				return save_check_t::not_a_save;

			const char* name = table + at;
			if( std::strcmp( name, "GameHeader" ) == 0 )
				game_header = symbol;
			else if( std::strcmp( name, "mapName" ) == 0 )
				map_name = symbol;
			at = static_cast< std::size_t >( static_cast< const char* >( end ) - table ) + 1;
		}

		// records: a 16-bit size and a 16-bit symbol, then size bytes. the
		// first is GameHeader's own; mapName follows among its fields.
		std::size_t record = header_size + table_size;
		if( size - record < 4 || read_u16( data + record + 2 ) != game_header )
			return save_check_t::not_a_save;

		for( std::size_t field = 0; field <= max_header_fields; ++field ) {
			const std::size_t length = read_u16( data + record );
			const std::size_t body   = record + 4;
			if( length > size - body )
				return save_check_t::not_a_save;

			if( field > 0 && read_u16( data + record + 2 ) == map_name ) {
				const auto*       text = reinterpret_cast< const char* >( data + body );
				const void*       end  = std::memchr( text, '\0', length );
				const std::string map{ text, end ? static_cast< std::size_t >( static_cast< const char* >( end ) - text ) : length };
				return equal_without_case( map, run_save_map ) ? save_check_t::ok : save_check_t::other_map;
			}

			record = body + length;
			if( size - record < 4 )
				break;
		}

		return save_check_t::not_a_save;
	}

	save_check_t check_save_file( const std::string& path ) {
		std::string bytes;
		if( !read_start( path, bytes, check_size ) )
			return save_check_t::unreadable;

		return check_save( bytes.data( ), bytes.size( ) );
	}

	run_saves_t find_run_saves( const char* run_saves ) {
		run_saves_t found{ };
		for( std::size_t index = 0; index < start_choice_count; ++index ) {
			const char* save       = start_choices[ index ].m_save;
			found[ index ].m_found = !save;
			if( !save || !run_saves || !run_saves[ 0 ] )
				continue;

			std::error_code   error;
			const std::string file    = std::string{ run_saves } + "/" + save + ".sav";
			const auto        written = fs::last_write_time( fs::u8path( file ), error );
			if( error || check_save_file( file ) != save_check_t::ok )
				continue;

			found[ index ].m_found       = true;
			found[ index ].m_age_seconds = age_seconds( written );
		}

		return found;
	}

	own_saves_t find_own_saves( const char* saves ) {
		own_saves_t found{ };
		if( !saves || !saves[ 0 ] )
			return found;

		std::array< fs::file_time_type, start_choice_count > newest{ };
		std::error_code                                      error;
		const fs::directory_options                          options = fs::directory_options::skip_permission_denied;
		for( fs::recursive_directory_iterator it{ fs::u8path( saves ), options, error }, end; !error && it != end; it.increment( error ) ) {
			// one folder below: <saves>/<account>/<name>.sav.
			if( it.depth( ) > 0 )
				it.disable_recursion_pending( );
			if( it.depth( ) != 1 || !it->is_regular_file( error ) )
				continue;

			const fs::path& path = it->path( );
			if( !equal_without_case( path.extension( ).u8string( ), ".sav" ) )
				continue;

			const std::string stem = path.stem( ).u8string( );
			for( std::size_t index = 0; index < start_choice_count; ++index ) {
				if( !game_save_names[ index ] || !equal_without_case( stem, game_save_names[ index ] ) )
					continue;

				const fs::file_time_type written = it->last_write_time( error );
				if( error || ( found[ index ].m_found && written <= newest[ index ] ) )
					continue;

				found[ index ].m_found       = true;
				found[ index ].m_path        = path.generic_u8string( );
				found[ index ].m_age_seconds = age_seconds( written );
				newest[ index ]              = written;
			}
		}

		return found;
	}

	import_result_t import_save( const std::string& source, const char* run_saves, const char* name ) {
		if( !run_saves || !run_saves[ 0 ] || !name || !name[ 0 ] )
			return import_result_t::unwritable;

		std::string bytes;
		if( !read_file( source, bytes ) )
			return import_result_t::unreadable;

		switch( check_save( bytes.data( ), bytes.size( ) ) ) {
		case save_check_t::ok:
			break;
		case save_check_t::other_map:
			return import_result_t::other_map;
		case save_check_t::unreadable:
			return import_result_t::unreadable;
		default:
			return import_result_t::not_a_save;
		}

		std::error_code   error;
		const std::string target = std::string{ run_saves } + "/" + name + ".sav";
		fs::create_directories( fs::u8path( run_saves ), error );
		if( !write_file( target, bytes ) )
			return import_result_t::unwritable;

		// the copy keeps the time the player's save was made.
		const fs::file_time_type written = fs::last_write_time( fs::u8path( source ), error );
		if( !error )
			fs::last_write_time( fs::u8path( target ), written, error );

		return import_result_t::copied;
	}
}
