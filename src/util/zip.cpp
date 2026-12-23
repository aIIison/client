#include "zip.h"

#include "files.h"

#include <stb_image.h>

#include <climits>

namespace p2sr::zip {
	std::uint32_t u16_at( const std::string& data, std::size_t at ) noexcept {
		const auto* bytes = reinterpret_cast< const unsigned char* >( data.data( ) ) + at;

		return static_cast< std::uint32_t >( bytes[ 0 ] | bytes[ 1 ] << 8 );
	}

	std::uint32_t u32_at( const std::string& data, std::size_t at ) noexcept {
		const auto* bytes = reinterpret_cast< const unsigned char* >( data.data( ) ) + at;

		return static_cast< std::uint32_t >( bytes[ 0 ] ) | static_cast< std::uint32_t >( bytes[ 1 ] ) << 8 |
		       static_cast< std::uint32_t >( bytes[ 2 ] ) << 16 | static_cast< std::uint32_t >( bytes[ 3 ] ) << 24;
	}

	bool inflate_raw( const char* data, std::size_t length, std::string& out, std::uint32_t size ) {
		out.assign( size, '\0' );

		if( size == 0 )
			return true;

		if( length > INT_MAX || size > INT_MAX )
			return false;

		return stbi_zlib_decode_noheader_buffer( out.data( ), static_cast< int >( size ), data,
		                                         static_cast< int >( length ) ) == static_cast< int >( size );
	}

	bool safe_path( std::string path, std::string& out ) {
		for( char& character : path ) {
			if( character == '\\' )
				character = '/';
		}
		while( path.compare( 0, 2, "./" ) == 0 )
			path.erase( 0, 2 );

		if( path.empty( ) || path[ 0 ] == '/' || path.find( ':' ) != std::string::npos )
			return false;

		std::size_t start = 0;
		while( start <= path.size( ) ) {
			std::size_t end = path.find( '/', start );
			if( end == std::string::npos )
				end = path.size( );

			const std::string part = path.substr( start, end - start );
			if( part == "." || part == ".." || ( part.empty( ) && end != path.size( ) ) )
				return false;

			start = end + 1;
		}

		out = path;

		return true;
	}

	bool looks_like_zip( const void* bytes, std::size_t size ) noexcept {
		const auto* head = static_cast< const unsigned char* >( bytes );

		return size >= 4 && head[ 0 ] == 'P' && head[ 1 ] == 'K' && head[ 2 ] == 3 && head[ 3 ] == 4;
	}

	bool read( const std::string& archive, entry_fn_t visit, void* context, std::string& problem,
	           std::uint32_t max_entry, want_fn_t want ) {
		// the end of central directory record: 22 bytes, then a comment of
		// at most 64 KB.
		constexpr std::uint32_t end_signature{ 0x06054b50 }, entry_signature{ 0x02014b50 },
		    local_signature{ 0x04034b50 };

		if( archive.size( ) < 22 ) {
			problem = "it isn't a zip";
			return false;
		}

		std::size_t end = archive.size( ) - 22;
		while( u32_at( archive, end ) != end_signature ) {
			if( end == 0 || archive.size( ) - end > 22 + 0xFFFF ) {
				problem = "it isn't a zip";
				return false;
			}

			--end;
		}

		const std::uint32_t count = u16_at( archive, end + 10 );
		std::size_t         at    = u32_at( archive, end + 16 );

		const std::size_t directory = at + u32_at( archive, end + 12 );
		if( directory > end ) {
			problem = "the zip's directory is broken";
			return false;
		}

		entry_t entry;

		for( std::uint32_t index = 0; index < count; ++index ) {
			if( at + 46 > directory || u32_at( archive, at ) != entry_signature ) {
				problem = "the zip's directory is broken";
				return false;
			}

			const std::uint32_t flags  = u16_at( archive, at + 8 );
			const std::uint32_t method = u16_at( archive, at + 10 );
			const std::uint32_t crc    = u32_at( archive, at + 16 );
			const std::uint32_t packed = u32_at( archive, at + 20 );
			const std::uint32_t size   = u32_at( archive, at + 24 );
			const std::size_t   name   = u16_at( archive, at + 28 );
			const std::size_t   skip   = name + u16_at( archive, at + 30 ) + u16_at( archive, at + 32 );
			const std::size_t   local  = u32_at( archive, at + 42 );
			const std::string   path   = at + 46 + name <= directory ? archive.substr( at + 46, name ) : std::string{ };
			at += 46 + skip;

			if( path.empty( ) || at > directory ) {
				problem = "the zip's directory is broken";
				return false;
			}

			// a folder's own entry: its files make it.
			if( path.back( ) == '/' || path.back( ) == '\\' )
				continue;

			if( !safe_path( path, entry.m_path ) ) {
				problem = "the zip holds a path outside its folder: " + path;
				return false;
			}

			if( want && !want( context, entry.m_path ) )
				continue;

			if( ( flags & 1 ) || ( method != 0 && method != 8 ) || size > max_entry ) {
				problem = "the zip holds " + entry.m_path + " in a form the client can't read";
				return false;
			}

			if( local + 30 > archive.size( ) || u32_at( archive, local ) != local_signature ) {
				problem = "the zip's entries are broken";
				return false;
			}

			const std::size_t data = local + 30 + u16_at( archive, local + 26 ) + u16_at( archive, local + 28 );
			if( data + packed > archive.size( ) || ( method == 0 && packed != size ) ) {
				problem = "the zip's entries are broken";
				return false;
			}

			const bool read = method == 0 ? ( entry.m_data.assign( archive, data, size ), true )
			                              : inflate_raw( archive.data( ) + data, packed, entry.m_data, size );
			if( !read || crc32( entry.m_data.data( ), entry.m_data.size( ) ) != crc ) {
				problem = "the zip's " + entry.m_path + " is damaged";
				return false;
			}

			if( !visit( context, entry ) ) {
				problem = "the zip's " + entry.m_path + " couldn't be unpacked";
				return false;
			}
		}

		return true;
	}
}
