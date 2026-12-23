#include "update_check.h"

#include "demos/demo_signature.h"
#include "files.h"
#include "sha256.h"
#include "shell.h"
#include "text.h"
#include "zip.h"

#include <cstring>

// the package side of an update: which addresses a package may come from, its checksums and their signature, and
// reading a .zip or .tar.gz one file at a time.
namespace p2sr::update_check {
	namespace {
		// no file in a package comes near this; a bigger one is a broken archive.
		constexpr std::uint32_t max_entry{ 256 * 1024 * 1024 };

		// an octal field of a tar header: digits, ended by a space or NUL.
		std::uint64_t octal( const char* field, std::size_t size ) noexcept {
			std::uint64_t value = 0;

			for( std::size_t index = 0; index < size && field[ index ] >= '0' && field[ index ] <= '7'; ++index )
				value = value * 8 + static_cast< std::uint64_t >( field[ index ] - '0' );

			return value;
		}

		std::string field_text( const char* field, std::size_t size ) {
			std::size_t length = 0;
			while( length < size && field[ length ] )
				++length;

			return { field, length };
		}

		// a pax extended header's path= record ("<length> path=<path>\n", the length counting all of it), else empty.
		std::string pax_path( const std::string& records ) {
			std::size_t start = 0;

			while( start < records.size( ) ) {
				// how long the record is.
				const std::size_t space = records.find( ' ', start );
				if( space == std::string::npos )
					break;

				std::size_t length = 0;

				for( std::size_t index = start; index < space; ++index )
					length = length * 10 + static_cast< std::size_t >( records[ index ] - '0' );

				if( length == 0 || start + length > records.size( ) )
					break;

				// what it says, without the line's end.
				const std::string record = records.substr( space + 1, start + length - space - 2 );
				if( starts_with( record, "path=" ) )
					return record.substr( std::strlen( "path=" ) );

				start += length;
			}

			return { };
		}

		// -- reading a .zip --

		// where the entries of a .zip go.
		struct zip_visitor_t {
			package_file_fn_t m_visit;
			void*             m_context;
			package_file_t    m_file;
		};

		bool visit_zip_entry( void* context, const zip::entry_t& entry ) {
			auto& visitor         = *static_cast< zip_visitor_t* >( context );
			visitor.m_file.m_path = entry.m_path;
			visitor.m_file.m_data = entry.m_data;

			return visitor.m_visit( visitor.m_context, visitor.m_file );
		}

		// -- reading a .tar.gz --

		// a gzip header (RFC 1952): its fixed part, and the flags for the optional parts after it.
		constexpr std::size_t   gzip_header{ 10 };
		constexpr std::size_t   gzip_trailer{ 8 };
		constexpr unsigned char header_crc_flag{ 2 };
		constexpr unsigned char extra_flag{ 4 };
		constexpr unsigned char name_flag{ 8 };
		constexpr unsigned char comment_flag{ 16 };

		bool gzip_file( const std::string& archive ) {
			// its magic, and deflate, the only method there is.
			return archive.size( ) >= gzip_header + gzip_trailer && archive.compare( 0, 3, "\x1f\x8b\x08" ) == 0;
		}

		// where the deflate data of a gzip file starts, after the optional parts of its header.
		std::size_t gzip_data( const std::string& archive ) {
			const auto  flags = static_cast< unsigned char >( archive[ 3 ] );
			std::size_t at    = gzip_header;

			// the extra field, behind its length.
			if( flags & extra_flag )
				at += 2 + zip::u16_at( archive, at );

			// the file's name and a comment, each ended by a NUL.
			for( const unsigned char text_flag : { name_flag, comment_flag } ) {
				if( !( flags & text_flag ) )
					continue;

				while( at < archive.size( ) && archive[ at ] )
					++at;

				++at;
			}

			if( flags & header_crc_flag )
				at += 2;

			return at;
		}

		// the raw deflate data of a gzip file; the CRC-32 and the size of what it holds end the file.
		bool unzip_gzip( const std::string& archive, std::string& out ) {
			const std::size_t   start   = gzip_data( archive );
			const std::size_t   trailer = archive.size( ) - gzip_trailer;
			const std::uint32_t size    = zip::u32_at( archive, trailer + 4 );
			if( start > trailer || size > max_entry * 2u )
				return false;

			if( !zip::inflate_raw( archive.data( ) + start, trailer - start, out, size ) )
				return false;

			return crc32( out.data( ), out.size( ) ) == zip::u32_at( archive, trailer );
		}

		// POSIX tar: 512-byte headers, each file's data padded to 512, two empty blocks at the end.
		constexpr std::size_t tar_block{ 512 };

		struct tar_entry_t {
			const char* m_header;
			char        m_type;
			std::string m_path;
			const char* m_data;
			std::size_t m_size;
		};

		// the path a tar header holds: its name, behind POSIX tar's prefix.
		std::string header_path( const char* header ) {
			std::string path = field_text( header, 100 );
			if( std::memcmp( header + 257, "ustar", 5 ) != 0 )
				return path;

			const std::string prefix = field_text( header + 345, 155 );

			return prefix.empty( ) ? path : prefix + "/" + path;
		}

		bool visit_tar_entry( const tar_entry_t& entry, package_file_fn_t visit, void* context, std::string& problem ) {
			// folders come from their files; global pax headers carry nothing the client uses.
			const bool folder = entry.m_type == '5' || entry.m_path == "." || entry.m_path == "./";
			if( folder || entry.m_type == 'g' )
				return true;

			if( entry.m_type != '0' && entry.m_type != '\0' ) {
				problem = "the package holds a link or device: " + entry.m_path;
				return false;
			}

			// a plain file.
			package_file_t file;
			if( !zip::safe_path( entry.m_path, file.m_path ) ) {
				problem = "the package holds a path outside its folder: " + entry.m_path;
				return false;
			}

			file.m_data.assign( entry.m_data, entry.m_size );
			file.m_executable = ( octal( entry.m_header + 100, 8 ) & 0100 ) != 0;

			// hand it over.
			if( !visit( context, file ) ) {
				problem = "the package's " + file.m_path + " couldn't be unpacked";
				return false;
			}

			return true;
		}
	}

	const package_kind_t& package_for( const std::string& core_path ) noexcept {
		return ends_with( core_path, ".dll" ) ? windows_package : linux_package;
	}

	std::string package_name( const package_kind_t& package, const std::string& version ) {
		return std::string{ "p2sr-client-" } + version + "-" + package.m_platform + package.m_extension;
	}

	std::string test_origin( const std::string& url ) {
		constexpr const char* loopback{ "http://127.0.0.1:" };
		if( !starts_with( url, loopback ) )
			return { };

		// the port, up to the path.
		const std::size_t start = std::strlen( loopback );
		const std::string port  = url.substr( start, url.find( '/', start ) - start );
		if( port.empty( ) || port.size( ) > 5 || port.find_first_not_of( "0123456789" ) != std::string::npos )
			return { };

		return std::string{ loopback } + port + "/";
	}

	bool asset_allowed( const std::string& url, const char* test_origin ) {
		if( !os::web_url( url.c_str( ) ) )
			return false;

		if( starts_with( url, assets_prefix ) )
			return true;

		return test_origin && test_origin[ 0 ] && starts_with( url, test_origin );
	}

	bool find_sum( const std::string& sums, const std::string& name, std::string& hex ) {
		hex.clear( );

		// "<64 hex digits><space><space or *><name>" on each line.
		constexpr std::size_t digits{ 64 };
		constexpr std::size_t name_at{ digits + 2 };
		std::size_t           start = 0;

		while( start < sums.size( ) ) {
			std::size_t end = sums.find( '\n', start );
			if( end == std::string::npos )
				end = sums.size( );

			const std::string line = trim( sums.substr( start, end - start ) );
			start                  = end + 1;

			// is this the line for the file?
			if( line.size( ) <= name_at || line.compare( name_at, std::string::npos, name ) != 0 )
				continue;

			const bool separated = line[ digits ] == ' ' && ( line[ digits + 1 ] == ' ' || line[ digits + 1 ] == '*' );
			if( !separated )
				continue;

			// its checksum, in lower case.
			sha256_digest_t digest{ };
			if( !parse_hex( line.data( ), digits, digest.data( ), digest.size( ) ) )
				return false;

			hex = sha256_hex( digest );

			return true;
		}

		return false;
	}

	bool sums_signed( const std::string& sums, const std::string& signature, const std::uint8_t* test_key ) {
		const std::string             text = trim( signature );
		demos::signature::signature_t parsed{ };
		if( !parse_hex( text.data( ), text.size( ), parsed.data( ), parsed.size( ) ) )
			return false;

		// the release key, or the test's; the development key's seed is public, so a signature it made counts for
		// nothing here.
		demos::signature::trusted_keys_t keys = demos::signature::trusted_keys( );

		if( test_key ) {
			std::memcpy( keys.m_release.data( ), test_key, keys.m_release.size( ) );
			keys.m_has_release = true;
		}

		// what was signed: the prefix and the hash of the checksums.
		const std::string            message = signature_prefix + sha256_hex( sums.data( ), sums.size( ) );
		const auto*                  bytes   = reinterpret_cast< const std::uint8_t* >( message.data( ) );
		demos::signature::key_kind_t kind{ };

		return demos::signature::check( parsed, keys, bytes, message.size( ), kind ) &&
		       kind == demos::signature::key_kind_t::release;
	}

	bool read_zip( const std::string& archive, package_file_fn_t visit, void* context, std::string& problem ) {
		// its entries reach visit as package files.
		zip_visitor_t visitor{ };
		visitor.m_visit   = visit;
		visitor.m_context = context;

		if( zip::read( archive, &visit_zip_entry, &visitor, problem, max_entry ) )
			return true;

		// the player reads these as the package's problems.
		constexpr const char* subject{ "the zip" };
		if( problem == "it isn't a zip" )
			problem = "the package isn't a zip";
		else if( starts_with( problem, subject ) )
			problem.replace( 0, std::strlen( subject ), "the package" );

		return false;
	}

	bool read_tar_gz( const std::string& archive, package_file_fn_t visit, void* context, std::string& problem ) {
		if( !gzip_file( archive ) ) {
			problem = "the package isn't a .tar.gz";
			return false;
		}

		constexpr const char* damaged{ "the package's .tar.gz is damaged" };
		std::string           tar;
		if( !unzip_gzip( archive, tar ) ) {
			problem = damaged;
			return false;
		}

		// one entry after another, up to an empty block.
		std::string long_name;
		std::size_t block = 0;

		while( block + tar_block <= tar.size( ) && tar[ block ] ) {
			const char*         header = tar.data( ) + block;
			const std::uint64_t length = octal( header + 124, 12 );
			const std::size_t   data   = block + tar_block;
			if( length > tar.size( ) - data ) {
				problem = damaged;
				return false;
			}

			// its data follows the header.
			tar_entry_t entry{ };
			entry.m_header = header;
			entry.m_type   = header[ 156 ];
			entry.m_data   = tar.data( ) + data;
			entry.m_size   = static_cast< std::size_t >( length );

			// the next header, after the padding.
			block = data + static_cast< std::size_t >( ( length + tar_block - 1 ) / tar_block * tar_block );

			// GNU tar's long names ('L') and pax headers ('x') name the entry after them.
			if( entry.m_type == 'L' ) {
				long_name = field_text( entry.m_data, entry.m_size );
				continue;
			}

			if( entry.m_type == 'x' ) {
				long_name = pax_path( std::string{ entry.m_data, entry.m_size } );
				continue;
			}

			// a long name counts for one entry.
			entry.m_path = long_name.empty( ) ? header_path( header ) : long_name;
			long_name.clear( );

			if( !visit_tar_entry( entry, visit, context, problem ) )
				return false;
		}

		return true;
	}
}
