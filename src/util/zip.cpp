#include "zip.h"

#include "files.h"

#include <stb_image.h>

#include <algorithm>
#include <climits>

// reading a zip that is in memory: finding its entries, unpacking them and checking them.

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

		// stb_image counts in ints.
		if( length > INT_MAX || size > INT_MAX )
			return false;

		const int written = stbi_zlib_decode_noheader_buffer( out.data( ), static_cast< int >( size ), data,
		                                                      static_cast< int >( length ) );

		return written == static_cast< int >( size );
	}

	bool safe_path( std::string path, std::string& out ) {
		// one kind of separator, and no ./ in front.
		std::replace( path.begin( ), path.end( ), '\\', '/' );

		while( path.compare( 0, 2, "./" ) == 0 )
			path.erase( 0, 2 );

		// nothing absolute, and no drive letter or stream.
		if( path.empty( ) || path[ 0 ] == '/' || path.find( ':' ) != std::string::npos )
			return false;

		// no part may lead elsewhere; only the last one may be empty (a folder's '/').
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

	namespace {
		// the archive's records: how each starts, and how long it is without its names and comments.
		constexpr std::uint32_t end_signature{ 0x06054b50 };
		constexpr std::uint32_t entry_signature{ 0x02014b50 };
		constexpr std::uint32_t local_signature{ 0x04034b50 };
		constexpr std::size_t   end_size{ 22 };
		constexpr std::size_t   entry_size{ 46 };
		constexpr std::size_t   local_size{ 30 };

		// how an entry's data is packed.
		constexpr std::uint32_t method_stored{ 0 };
		constexpr std::uint32_t method_deflated{ 8 };

		constexpr const char* no_zip{ "it isn't a zip" };
		constexpr const char* broken_directory{ "the zip's directory is broken" };
		constexpr const char* broken_entries{ "the zip's entries are broken" };

		// one entry of the central directory.
		struct directory_entry_t {
			std::uint32_t m_flags;
			std::uint32_t m_method;
			std::uint32_t m_crc;
			std::uint32_t m_packed_size;
			std::uint32_t m_size;
			std::size_t   m_local;  // where its local header is
			std::string   m_path;   // as the archive has it
		};

		bool fail( std::string& problem, const std::string& reason ) {
			problem = reason;
			return false;
		}

		// do this many bytes from this place on end before the end? the places come from the file: adding them up first
		// could pass the largest number and look small again.
		bool fits( std::size_t at, std::size_t count, std::size_t end ) noexcept {
			return at <= end && count <= end - at;
		}

		// finds the end of central directory record, which only a comment of at most 64 KB can follow.
		bool find_end( const std::string& archive, std::size_t& end ) noexcept {
			if( archive.size( ) < end_size )
				return false;

			end = archive.size( ) - end_size;

			while( u32_at( archive, end ) != end_signature ) {
				if( end == 0 || archive.size( ) - end > end_size + 0xFFFF )
					return false;

				--end;
			}

			return true;
		}

		// the entry at a place in the central directory, which stops before end; at moves on to the next one.
		bool read_entry( const std::string& archive, std::size_t end, std::size_t& at, directory_entry_t& out ) {
			if( !fits( at, entry_size, end ) || u32_at( archive, at ) != entry_signature )
				return false;

			// the fields the client needs, at the places the format gives them.
			out.m_flags       = u16_at( archive, at + 8 );
			out.m_method      = u16_at( archive, at + 10 );
			out.m_crc         = u32_at( archive, at + 16 );
			out.m_packed_size = u32_at( archive, at + 20 );
			out.m_size        = u32_at( archive, at + 24 );
			out.m_local       = u32_at( archive, at + 42 );

			// the path comes after it, then an extra field and a comment.
			const std::size_t path_size    = u16_at( archive, at + 28 );
			const std::size_t extra_size   = u16_at( archive, at + 30 );
			const std::size_t comment_size = u16_at( archive, at + 32 );
			const std::size_t path         = at + entry_size;
			if( path_size == 0 || !fits( path, path_size, end ) )
				return false;

			out.m_path = archive.substr( path, path_size );
			at         = path + path_size + extra_size + comment_size;

			return at <= end;
		}

		// where the entry's data starts: after its local header, whose extra field can differ from the directory's.
		bool find_data( const std::string& archive, const directory_entry_t& entry, std::size_t& data ) noexcept {
			const std::size_t local = entry.m_local;
			if( !fits( local, local_size, archive.size( ) ) || u32_at( archive, local ) != local_signature )
				return false;

			data = local + local_size + u16_at( archive, local + 26 ) + u16_at( archive, local + 28 );
			if( !fits( data, entry.m_packed_size, archive.size( ) ) )
				return false;

			return entry.m_method != method_stored || entry.m_packed_size == entry.m_size;
		}

		// the entry's bytes, checked against its CRC-32.
		bool unpack( const std::string& archive, const directory_entry_t& entry, std::size_t data, std::string& out ) {
			if( entry.m_method == method_stored )
				out.assign( archive, data, entry.m_size );
			else if( !inflate_raw( archive.data( ) + data, entry.m_packed_size, out, entry.m_size ) )
				return false;

			return crc32( out.data( ), out.size( ) ) == entry.m_crc;
		}
	}

	bool read( const std::string& archive, entry_fn_t visit, void* context, std::string& problem,
	           std::uint32_t max_entry, want_fn_t want ) {
		// the record at the end says where the central directory is.
		std::size_t end{ };
		if( !find_end( archive, end ) )
			return fail( problem, no_zip );

		const std::uint32_t count         = u16_at( archive, end + 10 );
		std::size_t         at            = u32_at( archive, end + 16 );
		const std::size_t   directory_end = at + u32_at( archive, end + 12 );
		if( directory_end > end )
			return fail( problem, broken_directory );

		entry_t file;

		for( std::uint32_t index = 0; index < count; ++index ) {
			directory_entry_t entry{ };
			if( !read_entry( archive, directory_end, at, entry ) )
				return fail( problem, broken_directory );

			// a folder's own entry: its files make it.
			if( entry.m_path.back( ) == '/' || entry.m_path.back( ) == '\\' )
				continue;

			if( !safe_path( entry.m_path, file.m_path ) )
				return fail( problem, "the zip holds a path outside its folder: " + entry.m_path );

			// does the caller want this one?
			if( want && !want( context, file.m_path ) )
				continue;

			// stored or deflated, not encrypted, and not too large.
			const bool encrypted    = ( entry.m_flags & 1 ) != 0;
			const bool known_method = entry.m_method == method_stored || entry.m_method == method_deflated;
			if( encrypted || !known_method || entry.m_size > max_entry )
				return fail( problem, "the zip holds " + file.m_path + " in a form the client can't read" );

			std::size_t data{ };
			if( !find_data( archive, entry, data ) )
				return fail( problem, broken_entries );

			if( !unpack( archive, entry, data, file.m_data ) )
				return fail( problem, "the zip's " + file.m_path + " is damaged" );

			if( !visit( context, file ) )
				return fail( problem, "the zip's " + file.m_path + " couldn't be unpacked" );
		}

		return true;
	}
}
