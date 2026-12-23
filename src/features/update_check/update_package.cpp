#include "update_check.h"

#include "demos/demo_signature.h"
#include "files.h"
#include "sha256.h"
#include "shell.h"
#include "text.h"
#include "zip.h"

#include <cstring>

// the package side of an update: which addresses a package may come
// from, its checksums and their signature, and reading a .zip or .tar.gz
// one file at a time.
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

		// a pax extended header's path= record, else empty.
		std::string pax_path( const std::string& records ) {
			std::size_t start = 0;
			while( start < records.size( ) ) {
				const std::size_t space = records.find( ' ', start );
				if( space == std::string::npos )
					break;

				std::size_t length = 0;

				for( std::size_t index = start; index < space; ++index )
					length = length * 10 + static_cast< std::size_t >( records[ index ] - '0' );

				if( length == 0 || start + length > records.size( ) )
					break;

				const std::string record = records.substr( space + 1, start + length - space - 2 );
				if( record.compare( 0, 5, "path=" ) == 0 )
					return record.substr( 5 );

				start += length;
			}

			return { };
		}
	}

	const package_kind_t& package_for( const std::string& core_path ) noexcept {
		return ends_with( core_path, ".dll" ) ? windows_package : linux_package;
	}

	std::string package_name( const package_kind_t& package, const std::string& version ) {
		return std::string{ "p2sr-client-" } + version + "-" + package.m_platform + package.m_extension;
	}

	std::string test_origin( const std::string& url ) {
		constexpr const char loopback[]{ "http://127.0.0.1:" };
		if( url.compare( 0, sizeof( loopback ) - 1, loopback ) != 0 )
			return { };

		const std::size_t slash = url.find( '/', sizeof( loopback ) - 1 );

		const std::string port = url.substr( sizeof( loopback ) - 1, slash == std::string::npos
		                                                                 ? std::string::npos
		                                                                 : slash - ( sizeof( loopback ) - 1 ) );
		if( port.empty( ) || port.size( ) > 5 || port.find_first_not_of( "0123456789" ) != std::string::npos )
			return { };

		return std::string{ loopback } + port + "/";
	}

	bool asset_allowed( const std::string& url, const char* test_origin ) {
		if( !os::web_url( url.c_str( ) ) )
			return false;

		if( url.compare( 0, std::strlen( assets_prefix ), assets_prefix ) == 0 )
			return true;

		return test_origin && test_origin[ 0 ] && url.compare( 0, std::strlen( test_origin ), test_origin ) == 0;
	}

	bool find_sum( const std::string& sums, const std::string& name, std::string& hex ) {
		hex.clear( );
		std::size_t start = 0;
		while( start < sums.size( ) ) {
			std::size_t end = sums.find( '\n', start );
			if( end == std::string::npos )
				end = sums.size( );

			const std::string line = trim( sums.substr( start, end - start ) );
			start                  = end + 1;

			// "<64 hex digits><space><space or *><name>".
			if( line.size( ) < 67 || line[ 64 ] != ' ' || ( line[ 65 ] != ' ' && line[ 65 ] != '*' ) ||
			    line.compare( 66, std::string::npos, name ) != 0 )
				continue;

			sha256_digest_t digest{ };
			if( !parse_hex( line.data( ), 64, digest.data( ), digest.size( ) ) )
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

		// the release key, or the test's; the development key's seed is
		// public, so a signature it made counts for nothing here.
		demos::signature::trusted_keys_t keys = demos::signature::trusted_keys( );

		if( test_key ) {
			std::memcpy( keys.m_release.data( ), test_key, keys.m_release.size( ) );
			keys.m_has_release = true;
		}

		const std::string            message = signature_prefix + sha256_hex( sums.data( ), sums.size( ) );
		demos::signature::key_kind_t kind{ };

		return demos::signature::check( parsed, keys, reinterpret_cast< const std::uint8_t* >( message.data( ) ),
		                                message.size( ), kind ) &&
		       kind == demos::signature::key_kind_t::release;
	}

	bool read_zip( const std::string& archive, package_file_fn_t visit, void* context, std::string& problem ) {
		struct adapter_t {
			package_file_fn_t m_visit;
			void*             m_context;
			package_file_t    m_file;
		} adapter{ visit, context, {} };
		const auto each = []( void* state, const zip::entry_t& entry ) {
			auto& self               = *static_cast< adapter_t* >( state );
			self.m_file.m_path       = entry.m_path;
			self.m_file.m_data       = entry.m_data;
			self.m_file.m_executable = false;

			return self.m_visit( self.m_context, self.m_file );
		};

		if( zip::read( archive, each, &adapter, problem, max_entry ) )
			return true;

		// the player reads these as the package's problems.
		if( problem == "it isn't a zip" )
			problem = "the package isn't a zip";
		else if( problem.compare( 0, 7, "the zip" ) == 0 )
			problem.replace( 0, 7, "the package" );

		return false;
	}

	bool read_tar_gz( const std::string& archive, package_file_fn_t visit, void* context, std::string& problem ) {
		// gzip (RFC 1952): its header, raw deflate data, then the CRC-32 and
		// size of what it holds.
		constexpr unsigned char extra_flag{ 4 }, name_flag{ 8 }, comment_flag{ 16 }, header_crc_flag{ 2 };
		const auto*             bytes = reinterpret_cast< const unsigned char* >( archive.data( ) );
		if( archive.size( ) < 18 || bytes[ 0 ] != 0x1f || bytes[ 1 ] != 0x8b || bytes[ 2 ] != 8 ) {
			problem = "the package isn't a .tar.gz";
			return false;
		}

		const unsigned char flags = bytes[ 3 ];
		std::size_t         at    = 10;

		if( flags & extra_flag )
			at += 2 + zip::u16_at( archive, at );

		for( const unsigned char text_flag : { name_flag, comment_flag } ) {
			if( !( flags & text_flag ) )
				continue;
			while( at < archive.size( ) && archive[ at ] )
				++at;

			++at;
		}

		if( flags & header_crc_flag )
			at += 2;

		const std::size_t   trailer = archive.size( ) - 8;
		const std::uint32_t size    = zip::u32_at( archive, trailer + 4 );
		std::string         tar;

		if( at > trailer || size > max_entry * 2u ||
		    !zip::inflate_raw( archive.data( ) + at, trailer - at, tar, size ) ||
		    crc32( tar.data( ), tar.size( ) ) != zip::u32_at( archive, trailer ) ) {
			problem = "the package's .tar.gz is damaged";
			return false;
		}

		// POSIX tar: 512-byte headers, each file's data padded to 512, two
		// empty blocks at the end. GNU tar's long names ('L') and pax
		// headers ('x') name the entry after them.
		package_file_t file;
		std::string    long_name;

		for( std::size_t block = 0; block + 512 <= tar.size( ); ) {
			const char* header = tar.data( ) + block;
			if( !header[ 0 ] )
				break;

			const std::uint64_t length = octal( header + 124, 12 );
			const char          type   = header[ 156 ];

			const std::size_t data = block + 512;
			if( length > tar.size( ) - data ) {
				problem = "the package's .tar.gz is damaged";
				return false;
			}

			block = data + static_cast< std::size_t >( ( length + 511 ) / 512 * 512 );

			if( type == 'L' || type == 'x' ) {
				const std::string records = tar.substr( data, static_cast< std::size_t >( length ) );
				long_name = type == 'L' ? field_text( records.data( ), records.size( ) ) : pax_path( records );
				continue;
			}

			std::string path = long_name;
			long_name.clear( );

			if( path.empty( ) ) {
				path = field_text( header, 100 );

				const std::string first = std::memcmp( header + 257, "ustar", 5 ) == 0 ? field_text( header + 345, 155 )
				                                                                       : std::string{ };
				if( !first.empty( ) )
					path = first + "/" + path;
			}

			// folders come from their files; global pax headers carry nothing
			// the client uses.
			if( type == '5' || type == 'g' || path == "." || path == "./" )
				continue;

			if( type != '0' && type != '\0' ) {
				problem = "the package holds a link or device: " + path;
				return false;
			}

			if( !zip::safe_path( path, file.m_path ) ) {
				problem = "the package holds a path outside its folder: " + path;
				return false;
			}

			file.m_data.assign( tar, data, static_cast< std::size_t >( length ) );
			file.m_executable = ( octal( header + 100, 8 ) & 0100 ) != 0;

			if( !visit( context, file ) ) {
				problem = "the package's " + file.m_path + " couldn't be unpacked";
				return false;
			}
		}

		return true;
	}
}
