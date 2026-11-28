#include "files.h"

#include "clock.h"

#include <filesystem>
#include <fstream>
#include <system_error>

namespace p2sr {
	namespace fs = std::filesystem;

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

	bool write_file( const std::string& path, const std::string& text ) {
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

		std::error_code error;
		fs::rename( temporary, target, error );
		if( !error )
			return true;

		fs::remove( temporary, error );
		return false;
	}

	std::string move_aside( const std::string& path ) {
		const fs::path file = fs::u8path( path );
		for( int suffix = 0; suffix <= 100; ++suffix ) {
			fs::path target = file;
			target += ".corrupt-" + std::to_string( unix_time( ) ) + ( suffix ? "-" + std::to_string( suffix ) : std::string{ } );

			std::error_code error;
			if( fs::exists( target, error ) )
				continue;

			fs::rename( file, target, error );
			return error ? std::string{ } : target.u8string( );
		}

		return { };
	}
}
