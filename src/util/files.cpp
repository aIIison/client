#include "files.h"

#include "clock.h"
#include "file_sync.h"

#include <array>
#include <filesystem>
#include <fstream>
#include <system_error>

namespace p2sr {
	namespace fs = std::filesystem;

	namespace {
		std::array< std::uint32_t, 256 > make_crc_table( ) noexcept {
			std::array< std::uint32_t, 256 > table{ };

			for( std::uint32_t index = 0; index < 256; ++index ) {
				std::uint32_t value = index;

				for( int bit = 0; bit < 8; ++bit )
					value = ( value & 1 ) ? ( value >> 1 ) ^ 0xedb88320u : value >> 1;

				table[ index ] = value;
			}

			return table;
		}
	}

	std::uint32_t crc32( const void* data, std::size_t size, std::uint32_t crc ) noexcept {
		static const std::array< std::uint32_t, 256 > table = make_crc_table( );
		const auto*                                   bytes = static_cast< const unsigned char* >( data );
		crc                                                 = ~crc;

		for( std::size_t index = 0; index < size; ++index )
			crc = table[ ( crc ^ bytes[ index ] ) & 0xff ] ^ ( crc >> 8 );

		return ~crc;
	}

	bool file_crc32( const std::string& path, std::uint32_t& crc, std::uint64_t size ) {
		crc = 0;
		std::ifstream file{ fs::u8path( path ), std::ios::binary };
		if( !file )
			return false;

		char buffer[ 64 * 1024 ];
		while( size > 0 ) {
			const auto wanted = static_cast< std::streamsize >( size < sizeof( buffer ) ? size : sizeof( buffer ) );
			file.read( buffer, wanted );

			const auto count = file.gcount( );
			if( count <= 0 )
				break;

			crc = crc32( buffer, static_cast< std::size_t >( count ), crc );
			size -= static_cast< std::uint64_t >( count );
		}

		return !file.bad( );
	}

	bool read_file( const std::string& path, std::string& out, std::size_t max ) {
		out.clear( );
		std::ifstream file{ fs::u8path( path ), std::ios::binary };
		if( !file )
			return false;

		char buffer[ 16 * 1024 ];
		while( file.read( buffer, sizeof( buffer ) ) || file.gcount( ) > 0 ) {
			const auto count = static_cast< std::size_t >( file.gcount( ) );
			if( count > max - out.size( ) ) {
				out.clear( );
				return false;
			}

			out.append( buffer, count );
		}

		if( file.bad( ) ) {
			out.clear( );
			return false;
		}

		return true;
	}

	namespace {
		bool write_replacing( const std::string& path, const std::string& text, bool durable ) {
			const fs::path target    = fs::u8path( path );
			fs::path       temporary = target;
			temporary += ".tmp";
			{
				std::ofstream file{ temporary, std::ios::binary | std::ios::trunc };
				if( !file )
					return false;

				file.write( text.data( ), static_cast< std::streamsize >( text.size( ) ) );
				file.flush( );

				if( !file )
					return false;
			}

			if( durable && !os::sync_file( temporary.u8string( ) ) ) {
				std::error_code ignored;
				fs::remove( temporary, ignored );

				return false;
			}

			std::error_code error;
			fs::rename( temporary, target, error );

			if( !error ) {
				if( durable )
					os::sync_file( target.parent_path( ).empty( ) ? "." : target.parent_path( ).u8string( ) );

				return true;
			}

			fs::remove( temporary, error );
			return false;
		}
	}

	bool write_file( const std::string& path, const std::string& text ) {
		return write_replacing( path, text, false );
	}

	bool write_file_durable( const std::string& path, const std::string& text ) {
		return write_replacing( path, text, true );
	}

	std::string move_aside( const std::string& path ) {
		const fs::path file = fs::u8path( path );

		for( int suffix = 0; suffix <= 100; ++suffix ) {
			fs::path target = file;
			target += ".corrupt-" + std::to_string( unix_time( ) ) +
			          ( suffix ? "-" + std::to_string( suffix ) : std::string{ } );

			std::error_code error;

			if( fs::exists( target, error ) )
				continue;

			fs::rename( file, target, error );
			return error ? std::string{ } : target.u8string( );
		}

		return { };
	}
}
