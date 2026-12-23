#include "boot_update.h"
#include "demos/demo_signature.h"
#include "events.h"
#include "files.h"
#include "leaderboard.h"
#include "settings/about_page.h"
#include "settings/settings_screen.h"
#include "store.h"
#include "sha256.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ui.h"
#include "update_check/update_check.h"

#include <chrono>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// the update check and automatic updates against a fake releases API and asset host: versions, the once-a-day rule,
// the cached answer offline, the client's side on the leaderboard's worker, and download, checks, staging and swap.
namespace p2sr::tests {
	namespace {
		using update_check::asset_allowed;
		using update_check::assets_prefix;
		using update_check::check;
		using update_check::check_options_t;
		using update_check::check_result_t;
		using update_check::compare_versions;
		using update_check::dev_build;
		using update_check::dev_install_t;
		using update_check::find_sum;
		using update_check::linux_package;
		using update_check::offer;
		using update_check::offers_t;
		using update_check::package_file_t;
		using update_check::package_for;
		using update_check::package_name;
		using update_check::parse_offers;
		using update_check::parse_releases;
		using update_check::parse_version;
		using update_check::read_offers;
		using update_check::read_tar_gz;
		using update_check::read_zip;
		using update_check::release_t;
		using update_check::releases_url;
		using update_check::signature_prefix;
		using update_check::stage_release;
		using update_check::sums_signed;
		using update_check::test_origin;
		using update_check::update_state_t;
		using update_check::UpdateCheck;
		using update_check::version_t;
		using update_check::windows_package;

		// a releases endpoint: answers with body, or with code when it is set.
		// m_files are the asset host's: a URL listed there gets its body, any
		// other download a 404.
		struct fake_releases_t {
			std::string                                          m_body;
			std::vector< std::pair< std::string, std::string > > m_files;
			std::int32_t                                         m_code{ };  // non-zero: an HTTP error
			bool                                                 m_offline{ };
			std::size_t                                          m_requests{ };
			std::vector< std::string >                           m_urls;
			std::vector< std::string >                           m_agents;
			std::string                                          m_etag;             // the list's ETag; empty for none
			std::size_t                                          m_not_modified{ };  // "not modified" answers given
		};

		// one release of GitHub's list, without assets.
		std::string release_entry( const char* tag, bool prerelease = false, bool draft = false ) {
			return std::string{ R"({ "tag_name": ")" } + tag + R"(", "draft": )" + ( draft ? "true" : "false" ) +
			       R"(, "prerelease": )" + ( prerelease ? "true" : "false" ) +
			       R"(, "html_url": "https://github.com/aIIison/client/releases/tag/)" + tag + R"(", "assets": [ ] })";
		}

		// GitHub's list with one release.
		std::string release_body( const char* tag ) {
			return "[ " + release_entry( tag ) + " ]";
		}

		os::http_response_t fake_fetch( void* context, const os::http_request_t& request ) {
			auto& releases = *static_cast< fake_releases_t* >( context );
			++releases.m_requests;
			releases.m_urls.emplace_back( request.m_url ? request.m_url : "" );
			releases.m_agents.emplace_back( request.m_user_agent ? request.m_user_agent : "" );

			os::http_response_t response;

			if( releases.m_offline ) {
				response.m_status = os::http_status_t::network_error;
				return response;
			}

			if( releases.m_code ) {
				response.m_status = os::http_status_t::http_error;
				response.m_code   = releases.m_code;

				return response;
			}

			const std::string* body = &releases.m_body;

			for( const auto& file : releases.m_files ) {
				if( file.first == request.m_url )
					body = &file.second;
			}

			// the list, asked with its current ETag: not modified, no body.
			if( body == &releases.m_body && !releases.m_etag.empty( ) && request.m_if_none_match &&
			    releases.m_etag == request.m_if_none_match ) {
				++releases.m_not_modified;
				response.m_status = os::http_status_t::not_modified;
				response.m_code   = 304;
				response.m_etag   = releases.m_etag;

				return response;
			}

			if( body == &releases.m_body && std::strstr( request.m_url, "/download/" ) ) {
				response.m_status = os::http_status_t::http_error;
				response.m_code   = 404;

				return response;
			}

			if( !request.m_sink( request.m_sink_context, body->data( ), body->size( ) ) ) {
				response.m_status = os::http_status_t::cancelled;
				return response;
			}

			response.m_status = os::http_status_t::ok;
			response.m_code   = 200;

			if( body == &releases.m_body )
				response.m_etag = releases.m_etag;

			return response;
		}

		check_options_t options( fake_releases_t& releases, const char* current, std::int64_t now ) {
			check_options_t options;
			options.m_url           = releases_url;
			options.m_user_agent    = "P2SR-Client/test";
			options.m_current       = current;
			options.m_now           = now;
			options.m_fetch         = &fake_fetch;
			options.m_fetch_context = &releases;
			options.m_prereleases   = true;

			return options;
		}

		int order( const char* a, const char* b ) {
			version_t first, second;

			if( !parse_version( a, first ) || !parse_version( b, second ) )
				return 99;

			return compare_versions( first, second );
		}

		bool test_versions( ) {
			// what parses as a version and what doesn't.
			version_t  parsed;
			const bool parsing = parse_version( "v0.2.0-rc.1", parsed ) && parsed.m_major == 0 && parsed.m_minor == 2 &&
			                     parsed.m_patch == 0 && parsed.m_pre == "rc.1" &&
			                     parse_version( "1.2.3+build.5", parsed ) && parsed.m_patch == 3 &&
			                     parsed.m_pre.empty( ) && !parse_version( "1.2", parsed ) &&
			                     !parse_version( "1.2.3.4", parsed ) && !parse_version( "01.2.3", parsed ) &&
			                     !parse_version( "1.2.3-", parsed ) && !parse_version( "1.2.3-rc..1", parsed ) &&
			                     !parse_version( "", parsed ) && !parse_version( nullptr, parsed ) &&
			                     !parse_version( "latest", parsed );

			// semver's own precedence example, oldest first.
			const char* ladder[]{ "1.0.0-alpha",  "1.0.0-alpha.1", "1.0.0-alpha.beta", "1.0.0-beta",
			                      "1.0.0-beta.2", "1.0.0-beta.11", "1.0.0-rc.1",       "1.0.0" };
			bool        ordered = true;

			for( std::size_t index = 0; index + 1 < sizeof( ladder ) / sizeof( ladder[ 0 ] ); ++index )
				ordered = ordered && order( ladder[ index ], ladder[ index + 1 ] ) < 0 &&
				          order( ladder[ index + 1 ], ladder[ index ] ) > 0;

			// parts compare as numbers, and a pre-release comes before its release.
			const bool numbers = order( "0.10.0", "0.9.9" ) > 0 && order( "1.0.0", "0.99.99" ) > 0 &&
			                     order( "0.2.0", "v0.2.0" ) == 0 && order( "0.2.0-rc.1", "0.1.9" ) > 0 &&
			                     order( "0.2.0-rc.1", "0.2.0" ) < 0 && order( "0.2.0-rc.2", "0.2.0-rc.10" ) < 0;
			const bool dev = dev_build( "0.0.0-dev" ) && dev_build( "0.0.0" ) && dev_build( "" ) &&
			                 dev_build( nullptr ) && !dev_build( "0.1.0" ) && !dev_build( "0.2.0-rc.1" );

			// a build's own version: commits and hash, maybe dirty. it
			// reads, stays a dev build, comes before the first release, and a
			// later commit is newer.
			const bool commit_builds = parse_version( "0.0.0-dev.912+1a2b3c4d.dirty", parsed ) &&
			                           parsed.m_pre == "dev.912" && dev_build( "0.0.0-dev.912+1a2b3c4d" ) &&
			                           dev_build( "0.0.0-dev.912+1a2b3c4d.dirty" ) &&
			                           order( "0.0.0-dev.912+1a2b3c4d", "0.0.1" ) < 0 &&
			                           order( "0.0.0-dev.913+ffff0000", "0.0.0-dev.912+1a2b3c4d" ) > 0 &&
			                           order( "0.0.0-dev.912+1a2b3c4d", "0.0.0-dev" ) > 0;

			// every group above.
			return parsing && ordered && numbers && dev && commit_builds;
		}

		// this OS's package, the checksums and their signature are found among the assets.
		bool parses_assets( release_t& release ) {
			bool ok = true;

			const std::string base = "https://github.com/aIIison/client/releases/download/v0.2.0/";
			const std::string assets =
			    R"([ { "tag_name": "v0.2.0", "html_url": "https://github.com/aIIison/client/releases/tag/v0.2.0", "assets": [ { "name": "p2sr-client-0.2.0-linux-x86.tar.gz", "browser_download_url": ")" +
			    base +
			    R"(p2sr-client-0.2.0-linux-x86.tar.gz" }, { "name": "p2sr-client-0.2.0-win32.zip", "browser_download_url": ")" +
			    base + R"(p2sr-client-0.2.0-win32.zip" }, { "name": "SHA256SUMS.txt", "browser_download_url": ")" +
			    base + R"(SHA256SUMS.txt" }, { "name": "SHA256SUMS.txt.sig", "browser_download_url": ")" + base +
			    R"(SHA256SUMS.txt.sig" } ] } ])";
			ok = ok && parse_releases( assets, true, &windows_package, release ) &&
			     release.m_package_url == base + "p2sr-client-0.2.0-win32.zip" &&
			     release.m_sums_url == base + "SHA256SUMS.txt" &&
			     release.m_signature_url == base + "SHA256SUMS.txt.sig";
			ok = ok && parse_releases( assets, true, &linux_package, release ) &&
			     release.m_package_url == base + "p2sr-client-0.2.0-linux-x86.tar.gz";
			ok = ok && &package_for( "C:/x/p2sr_core.dll" ) == &windows_package &&
			     &package_for( "/x/p2sr_core.so" ) == &linux_package &&
			     package_name( windows_package, "0.2.0" ) == "p2sr-client-0.2.0-win32.zip";

			return ok;
		}

		// the newest by semver among the releases that aren't drafts,
		// pre-releases only when they count; the assets an update needs.
		bool test_parse_releases( ) {
			// a list with a draft, pre-releases and a tag that is no version.
			const std::string list = "[ " + release_entry( "v0.2.0-rc.1", true ) + ", " +
			                         release_entry( "v0.3.0", false, true ) + ", " + release_entry( "v0.1.0" ) + ", " +
			                         release_entry( "v0.1.0-beta.1", true ) + ", " + release_entry( "nightly" ) + " ]";
			release_t release;
			bool      ok = parse_releases( list, true, nullptr, release ) && release.m_version == "0.2.0-rc.1" &&
			          release.m_prerelease &&
			          release.m_page == "https://github.com/aIIison/client/releases/tag/v0.2.0-rc.1";
			ok = ok && parse_releases( list, false, nullptr, release ) && release.m_version == "0.1.0" &&
			     !release.m_prerelease;

			// only pre-releases, with pre-releases off: none.
			ok = ok &&
			     !parse_releases( "[ " + release_entry( "v0.1.0-beta.1", true ) + " ]", false, nullptr, release ) &&
			     parse_releases( "[ " + release_entry( "v0.1.0-beta.1", true ) + " ]", true, nullptr, release ) &&
			     release.m_version == "0.1.0-beta.1";

			// a page that isn't https is no button; an object, not a list, or no versions is no release.
			ok = ok &&
			     parse_releases( R"([ { "tag_name": "0.3.1", "html_url": "http://example.com/x" } ])", true, nullptr,
			                     release ) &&
			     release.m_version == "0.3.1" && release.m_page.empty( ) &&
			     !parse_releases( release_entry( "v0.3.1" ), true, nullptr, release ) &&
			     !parse_releases( R"({ "message": "Not Found" })", true, nullptr, release ) &&
			     !parse_releases( "not json", true, nullptr, release ) &&
			     !parse_releases( "[ ]", true, nullptr, release );

			ok = ok && parses_assets( release );

			return ok;
		}

		// ---- packages ---------------------------------------------------------

		struct packed_t {
			std::string m_path;
			std::string m_data;
			bool        m_executable{ };
		};

		void put16( std::string& out, std::uint32_t value ) {
			out += static_cast< char >( value & 0xff );
			out += static_cast< char >( value >> 8 & 0xff );
		}

		void put32( std::string& out, std::uint32_t value ) {
			put16( out, value & 0xffff );
			put16( out, value >> 16 );
		}

		// raw deflate made of stored blocks: valid deflate any reader takes.
		std::string deflate_stored( const std::string& data ) {
			std::string out;
			std::size_t at = 0;

			do {
				const std::size_t length = data.size( ) - at < 65535 ? data.size( ) - at : 65535;
				out += static_cast< char >( at + length == data.size( ) ? 1 : 0 );
				put16( out, static_cast< std::uint32_t >( length ) );
				put16( out, static_cast< std::uint32_t >( ~length & 0xffff ) );
				out.append( data, at, length );
				at += length;
			} while( at < data.size( ) );

			return out;
		}

		// one zip header's fixed part: version, flags, method, time, CRC-32 and sizes.
		void zip_fields( std::string& out, bool deflate, std::uint32_t crc, std::size_t packed, std::size_t size ) {
			put16( out, 20 );
			put16( out, 0 );
			put16( out, deflate ? 8 : 0 );
			put32( out, 0 );
			put32( out, crc );
			put32( out, static_cast< std::uint32_t >( packed ) );
			put32( out, static_cast< std::uint32_t >( size ) );
		}

		// a zip with each file deflated (or stored), as Compress-Archive makes them.
		std::string make_zip( const std::vector< packed_t >& files, bool deflate = true ) {
			std::string out, directory;

			for( const packed_t& file : files ) {
				const std::string   body   = deflate ? deflate_stored( file.m_data ) : file.m_data;
				const std::uint32_t crc    = crc32( file.m_data.data( ), file.m_data.size( ) );
				const std::uint32_t offset = static_cast< std::uint32_t >( out.size( ) );
				put32( out, 0x04034b50 );
				zip_fields( out, deflate, crc, body.size( ), file.m_data.size( ) );
				put16( out, static_cast< std::uint32_t >( file.m_path.size( ) ) );
				put16( out, 0 );
				out += file.m_path + body;

				put32( directory, 0x02014b50 );
				put16( directory, 20 );
				zip_fields( directory, deflate, crc, body.size( ), file.m_data.size( ) );
				put16( directory, static_cast< std::uint32_t >( file.m_path.size( ) ) );

				for( int field = 0; field < 4; ++field )
					put16( directory, 0 );

				put32( directory, 0 );
				put32( directory, offset );
				directory += file.m_path;
			}

			const std::uint32_t start = static_cast< std::uint32_t >( out.size( ) );
			out += directory;
			put32( out, 0x06054b50 );
			put16( out, 0 );
			put16( out, 0 );
			put16( out, static_cast< std::uint32_t >( files.size( ) ) );
			put16( out, static_cast< std::uint32_t >( files.size( ) ) );
			put32( out, static_cast< std::uint32_t >( directory.size( ) ) );
			put32( out, start );
			put16( out, 0 );

			return out;
		}

		// a tar header's octal field, NUL-terminated.
		void octal_field( std::string& header, std::size_t at, std::size_t size, std::uint64_t value ) {
			for( std::size_t index = size - 1; index-- > 0; value >>= 3 )
				header[ at + index ] = static_cast< char >( '0' + ( value & 7 ) );
		}

		void add_tar_entry( std::string& tar, const std::string& name, const std::string& data, char type,
		                    std::uint32_t mode ) {
			std::string header( 512, '\0' );
			header.replace( 0, name.size( ) < 99 ? name.size( ) : 99, name, 0, 99 );
			octal_field( header, 100, 8, mode );
			octal_field( header, 124, 12, data.size( ) );
			header[ 156 ] = type;
			header.replace( 257, 6, "ustar", 6 );
			tar += header + data + std::string( ( 512 - data.size( ) % 512 ) % 512, '\0' );
		}

		// a .tar.gz as `tar -czf out -C stage .` makes it: ./ paths, a
		// folder entry, a GNU long name when a path doesn't fit.
		std::string make_tar_gz( const std::vector< packed_t >& files ) {
			std::string tar;
			add_tar_entry( tar, "./", { }, '5', 0755 );

			for( const packed_t& file : files ) {
				const std::string name = "./" + file.m_path;
				if( name.size( ) > 99 )
					add_tar_entry( tar, "././@LongLink", name + '\0', 'L', 0644 );

				add_tar_entry( tar, name, file.m_data, '0', file.m_executable ? 0755 : 0644 );
			}

			tar += std::string( 1024, '\0' );

			std::string out{ "\x1f\x8b\x08\x00\x00\x00\x00\x00\x00\x03", 10 };
			out += deflate_stored( tar );
			put32( out, crc32( tar.data( ), tar.size( ) ) );
			put32( out, static_cast< std::uint32_t >( tar.size( ) ) );

			return out;
		}

		bool collect( void* context, const package_file_t& file ) {
			static_cast< std::vector< package_file_t >* >( context )->push_back( file );
			return true;
		}

		// a flipped byte, a cut archive and junk are refused.
		bool refuses_damage( const std::vector< packed_t >& files, const std::vector< packed_t >& tar_files ) {
			std::vector< package_file_t > read;
			std::string                   problem;
			bool                          ok = true;

			std::string damaged = make_zip( files, false );
			damaged[ 40 ] ^= 1;
			ok = ok && !read_zip( damaged, &collect, &read, problem ) && problem.find( "damaged" ) != std::string::npos;

			// a file said to start near the largest number: the check of its place must not wrap around.
			damaged                 = make_zip( files, false );
			const std::size_t entry = damaged.find( "PK\x01\x02" );
			damaged.replace( entry + 42, 4, "\xF0\xFF\xFF\xFF" );
			ok = ok && !read_zip( damaged, &collect, &read, problem ) && problem == "the package's entries are broken";

			damaged = make_tar_gz( tar_files );
			damaged[ 600 ] ^= 1;
			ok = ok && !read_tar_gz( damaged, &collect, &read, problem ) &&
			     !read_tar_gz( "junk", &collect, &read, problem ) && !read_zip( "junk", &collect, &read, problem ) &&
			     !read_zip( make_zip( files ).substr( 0, 100 ), &collect, &read, problem );

			return ok;
		}

		// a path out of the package, absolute, or with a drive is refused.
		bool refuses_outside_paths( ) {
			std::vector< package_file_t > read;
			std::string                   problem;
			bool                          ok = true;

			for( const char* path : { "../evil.dll", "ui/../../evil.dll", "/etc/evil", "C:/evil.dll", "ui/./x" } ) {
				ok = ok && !read_zip( make_zip( { { path, "x", false } } ), &collect, &read, problem ) &&
				     problem.find( "outside" ) != std::string::npos;
				ok = ok && !read_tar_gz( make_tar_gz( { { path, "x", false } } ), &collect, &read, problem );
			}

			return ok;
		}

		// zip and tarball, both read back file by file; damage and paths
		// that leave the package are refused.
		bool test_packages( ) {
			// the files of a package, one path too long for a tar header.
			const std::string             long_name = "ui/" + std::string( 120, 'a' ) + ".rml";
			const std::vector< packed_t > files{
			    { "p2sr.exe", std::string( 70000, 'x' ) + "end", true },
			    { "ui/theme/theme.rcss", "body { }", false },
			    { "empty.txt", "", false },
			};

			std::vector< package_file_t > read;
			std::string                   problem;

			// a zip reads back, deflated and stored.
			bool ok = read_zip( make_zip( files ), &collect, &read, problem ) && read.size( ) == 3 &&
			          read[ 0 ].m_path == "p2sr.exe" && read[ 0 ].m_data == files[ 0 ].m_data &&
			          read[ 1 ].m_path == "ui/theme/theme.rcss" && read[ 1 ].m_data == "body { }" &&
			          read[ 2 ].m_data.empty( ) && !read[ 0 ].m_executable;
			read.clear( );
			ok = ok && read_zip( make_zip( files, false ), &collect, &read, problem ) && read.size( ) == 3 &&
			     read[ 0 ].m_data == files[ 0 ].m_data;

			// Windows PowerShell's backslashes read as folders.
			read.clear( );
			ok = ok && read_zip( make_zip( { { "ui\\menu.rml", "<rml/>", false } } ), &collect, &read, problem ) &&
			     read.size( ) == 1 && read[ 0 ].m_path == "ui/menu.rml";

			// a tarball reads back too, with a long name.
			std::vector< packed_t > tar_files = files;
			tar_files.push_back( { long_name, "long", false } );
			read.clear( );
			ok = ok && read_tar_gz( make_tar_gz( tar_files ), &collect, &read, problem ) && read.size( ) == 4 &&
			     read[ 0 ].m_path == "p2sr.exe" && read[ 0 ].m_executable && read[ 0 ].m_data == files[ 0 ].m_data &&
			     !read[ 1 ].m_executable && read[ 3 ].m_path == long_name && read[ 3 ].m_data == "long";

			// damaged and unsafe archives.
			ok = ok && refuses_damage( files, tar_files );

			ok = ok && refuses_outside_paths( );

			return ok;
		}

		// ---- signatures and the asset host --------------------------------

		demos::signature::seed_t test_seed( std::uint8_t first ) {
			demos::signature::seed_t seed{ };
			for( std::size_t index = 0; index < seed.size( ); ++index )
				seed[ index ] = static_cast< std::uint8_t >( first + index );

			return seed;
		}

		// SHA256SUMS.txt.sig as the release workflow writes it: 128 hex
		// digits over the prefix and the checksums' hash.
		std::string sign_sums( const std::string& sums, const demos::signature::seed_t& seed ) {
			const std::string message   = signature_prefix + sha256_hex( sums.data( ), sums.size( ) );
			const auto        signature = demos::signature::sign(
                seed, reinterpret_cast< const std::uint8_t* >( message.data( ) ), message.size( ) );

			return hex_text( signature.data( ), signature.size( ) ) + "\n";
		}

		// the release workflow's openssl signs the same bytes: its signature with the test seed 0x40..0x5f over these
		// checksums is ours (Ed25519 is deterministic).
		bool matches_openssl( const std::string& sums ) {
			bool ok = true;

			const auto openssl_seed = test_seed( 0x40 );
			ok                      = ok &&
			     sign_sums( sums, openssl_seed ) ==
			         "aab281826227088461788cde46b5969ae45ed8249fecc17a4431b733d58c030f03f22b00d977b66dd3b04287b5d7c0b42"
			         "0377486423a65dfac322e9ade24480e\n" &&
			     sums_signed( sums,
			                  "aab281826227088461788cde46b5969ae45ed8249fecc17a4431b733d58c030f03f22b00d977b66dd3b04287"
			                  "b5d7c0b420377486423a65dfac322e9ade24480e\n",
			                  demos::signature::public_key( openssl_seed ).data( ) );

			return ok;
		}

		// assets come from the repo's release downloads, or a test's 127.0.0.1 origin.
		bool asset_hosts_checked( ) {
			bool ok = true;

			ok = ok && asset_allowed( "https://github.com/aIIison/client/releases/download/v0.2.0/x.zip", nullptr ) &&
			     !asset_allowed( "https://github.com/someone/client/releases/download/v0.2.0/x.zip", nullptr ) &&
			     !asset_allowed( "https://example.com/aIIison/client/releases/download/x.zip", nullptr ) &&
			     !asset_allowed( "http://github.com/aIIison/client/releases/download/v0.2.0/x.zip", nullptr ) &&
			     !asset_allowed( "http://127.0.0.1:8080/x.zip", nullptr ) &&
			     asset_allowed( "http://127.0.0.1:8080/x.zip", "http://127.0.0.1:8080/" ) &&
			     !asset_allowed( "http://127.0.0.1:8081/x.zip", "http://127.0.0.1:8080/" );
			ok = ok && test_origin( "http://127.0.0.1:8080/releases" ) == "http://127.0.0.1:8080/" &&
			     test_origin( "http://localhost:8080/releases" ).empty( ) &&
			     test_origin( "https://api.github.com/repos/aIIison/client/releases" ).empty( ) &&
			     test_origin( "http://127.0.0.1:80a/" ).empty( );

			return ok;
		}

		bool test_signatures( ) {
			// checksums signed with a test key.
			const auto        seed = test_seed( 7 );
			const auto        key  = demos::signature::public_key( seed );
			const std::string sums =
			    "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef  p2sr-client-0.2.0-win32.zip\n";
			const std::string good = sign_sums( sums, seed );

			bool ok = sums_signed( sums, good, key.data( ) );

			// without the test key only the release key counts; the
			// development key's seed is public, so its signature never does.
			const std::string development = sign_sums( sums, demos::signature::development_seed( ) );
			ok = ok && !sums_signed( sums, good, nullptr ) && !sums_signed( sums, development, nullptr ) &&
			     !sums_signed( sums, development, key.data( ) );

			// other checksums, a flipped bit, a missing or short signature.
			std::string flipped = good;
			flipped[ 0 ]        = flipped[ 0 ] == '0' ? '1' : '0';
			ok = ok && !sums_signed( sums + " ", good, key.data( ) ) && !sums_signed( sums, flipped, key.data( ) ) &&
			     !sums_signed( sums, "", key.data( ) ) && !sums_signed( sums, good.substr( 0, 64 ), key.data( ) );

			// a signature over the same hash without the prefix (a demo's
			// kind of message) isn't an update's.
			const std::string bare = sha256_hex( sums.data( ), sums.size( ) );
			const auto demo = demos::signature::sign( seed, reinterpret_cast< const std::uint8_t* >( bare.data( ) ),
			                                          bare.size( ) );
			ok              = ok && !sums_signed( sums, hex_text( demo.data( ), demo.size( ) ), key.data( ) );

			ok = ok && matches_openssl( sums );

			// checksums in sha256sum's text and binary forms.
			std::string hex;
			ok = ok && find_sum( sums, "p2sr-client-0.2.0-win32.zip", hex ) &&
			     hex == "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef" &&
			     find_sum( "ABCDEF0123456789abcdef0123456789abcdef0123456789abcdef0123456789 *b.zip\r\n", "b.zip",
			               hex ) &&
			     hex == "abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789" &&
			     !find_sum( sums, "p2sr-client-0.2.0-win32.zip.sig", hex ) && !find_sum( sums, "other.zip", hex );

			ok = ok && asset_hosts_checked( );

			return ok;
		}

		// a signed release of version on the fake asset host, with the
		// client's files in its package.
		struct fake_release_t {
			std::string m_list;
			std::string m_package;
			std::string m_sums;
			std::string m_signature;
		};

		std::string asset_base( const char* version ) {
			return std::string{ assets_prefix } + "v" + version + "/";
		}

		fake_release_t fake_release( const char* version, const std::vector< packed_t >& files,
		                             const demos::signature::seed_t& seed ) {
			const std::string base = asset_base( version );
			const std::string name = package_name( windows_package, version );
			fake_release_t    release;
			release.m_package = make_zip( files );
			release.m_sums = sha256_hex( release.m_package.data( ), release.m_package.size( ) ) + "  " + name + "\n" +
			                 "0000000000000000000000000000000000000000000000000000000000000000  p2sr-sdk-" + version +
			                 ".zip\n";
			release.m_signature = sign_sums( release.m_sums, seed );
			release.m_list =
			    std::string{ R"([ { "tag_name": "v)" } + version +
			    R"(", "draft": false, "prerelease": false, "html_url": "https://github.com/aIIison/client/releases/tag/v)" +
			    version + R"(", "assets": [ { "name": ")" + name + R"(", "browser_download_url": ")" + base + name +
			    R"(" }, { "name": "SHA256SUMS.txt", "browser_download_url": ")" + base +
			    R"(SHA256SUMS.txt" }, { "name": "SHA256SUMS.txt.sig", "browser_download_url": ")" + base +
			    R"(SHA256SUMS.txt.sig" } ] } ])";

			return release;
		}

		void serve( fake_releases_t& host, const fake_release_t& release, const char* version ) {
			const std::string base = asset_base( version );
			host.m_body            = release.m_list;
			host.m_files           = { { base + package_name( windows_package, version ), release.m_package },
			                           { base + "SHA256SUMS.txt", release.m_sums },
			                           { base + "SHA256SUMS.txt.sig", release.m_signature } };
		}

		std::vector< packed_t > client_files( const char* version ) {
			return { { "p2sr.exe", std::string{ "boot " } + version, false },
			         { "p2sr_core.dll", std::string{ "core " } + version, false },
			         { "version.txt", std::string{ version } + "\n", false },
			         { "ui/menu.rml", std::string{ "menu " } + version, false },
			         { "mods/livesplit/mod.json", std::string{ "livesplit " } + version, false },
			         { "Install.cmd", "@echo off", false } };
		}

		std::string text_of( const std::string& path ) {
			std::string text;
			read_file( path, text );

			return text;
		}

		void put_file( const std::string& path, const std::string& text ) {
			std::error_code error;
			std::filesystem::create_directories( std::filesystem::u8path( path ).parent_path( ), error );
			write_file( path, text );
		}

		bool exists( const std::string& path ) {
			std::error_code error;
			return std::filesystem::exists( std::filesystem::u8path( path ), error );
		}

		// what a staging test needs at each start.
		struct staging_t {
			fake_releases_t& m_host;
			check_options_t  m_options;
			std::string      m_data;
			std::string      m_client;
			std::int64_t     m_now{ 100000 };
		};

		// checking this release stages nothing, and the problem names expect.
		bool refused( staging_t& staging, const fake_release_t& release, const char* expect ) {
			serve( staging.m_host, release, "0.2.0" );
			check_options_t day = staging.m_options;
			day.m_now           = staging.m_now;
			staging.m_now += 60;
			check_result_t result;
			std::string    version;

			return check( staging.m_data.c_str( ), day, result ) && result.m_state == update_state_t::newer &&
			       !result.m_staged_now && result.m_install_problem.find( expect ) != std::string::npos &&
			       !boot::staged_version( staging.m_client, version ) &&
			       !exists( boot::staging_folder( staging.m_client ) );
		}

		// each way a release is refused, at a new start each time.
		bool refuses_bad_releases( staging_t& staging, const fake_release_t& good,
		                           const demos::signature::seed_t& seed ) {
			fake_release_t bad_sum = good;
			bad_sum.m_package[ 50 ] ^= 1;
			fake_release_t bad_signature    = good;
			bad_signature.m_signature       = sign_sums( good.m_sums, test_seed( 12 ) );
			fake_release_t unsigned_release = good;
			unsigned_release.m_list.replace( unsigned_release.m_list.find( R"(, { "name": "SHA256SUMS.txt.sig")" ),
			                                 std::string::npos, " ] } ]" );
			fake_release_t    elsewhere = good;
			const std::string package   = asset_base( "0.2.0" ) + package_name( windows_package, "0.2.0" );
			elsewhere.m_list.replace( elsewhere.m_list.find( package ), package.size( ),
			                          "https://example.com/" + package_name( windows_package, "0.2.0" ) );
			const fake_release_t wrong_version = fake_release( "0.2.0", client_files( "0.1.9" ), seed );

			return refused( staging, bad_sum, "checksum" ) && refused( staging, bad_signature, "signature" ) &&
			       refused( staging, unsigned_release, "isn't signed" ) &&
			       refused( staging, elsewhere, "release page" ) &&
			       refused( staging, wrong_version, "isn't version 0.2.0" );
		}

		// a fetch that sets the cancel flag when the package is asked for.
		struct cancelling_t {
			fake_releases_t*  m_host;
			std::atomic_bool* m_cancel;
		};

		os::http_response_t cancel_on_package( void* context, const os::http_request_t& request ) {
			auto& self = *static_cast< cancelling_t* >( context );

			if( !std::strstr( request.m_url, ".zip" ) )
				return fake_fetch( self.m_host, request );

			self.m_cancel->store( true );
			os::http_response_t response;
			response.m_status = os::http_status_t::cancelled;

			return response;
		}

		// the cancel flag mid-download: nothing staged, and the next start asks again.
		bool cancel_stages_nothing( staging_t& staging ) {
			TempFolder       cancel_data{ "update_stage_cancel" };
			std::atomic_bool cancel{ };
			cancelling_t     cancelling{ &staging.m_host, &cancel };
			check_options_t  stopped = staging.m_options;
			stopped.m_fetch          = &cancel_on_package;
			stopped.m_fetch_context  = &cancelling;
			stopped.m_cancel         = &cancel;
			check_result_t result;
			std::string    version;

			bool ok = check( cancel_data.path( ), stopped, result ) && result.m_state == update_state_t::newer &&
			          !boot::staged_version( staging.m_client, version );
			cancel.store( false );
			stopped.m_fetch         = &fake_fetch;
			stopped.m_fetch_context = &staging.m_host;

			return ok && check( cancel_data.path( ), stopped, result ) && result.m_checked &&
			       result.m_state == update_state_t::staged;
		}

		// the good one stages: the next start asks for the list again but finds it staged, without downloading it
		// again.
		bool good_release_stages_once( staging_t& staging, const fake_release_t& good ) {
			fake_releases_t&  host   = staging.m_host;
			const std::string folder = staging.m_client;
			serve( host, good, "0.2.0" );
			check_options_t day = staging.m_options;
			day.m_now           = staging.m_now;
			check_result_t result;
			std::string    version;

			bool ok = check( staging.m_data.c_str( ), day, result ) && result.m_state == update_state_t::staged &&
			          result.m_staged_now && result.m_install_problem.empty( ) &&
			          boot::staged_version( folder, version ) && version == "0.2.0" &&
			          text_of( boot::staged_folder( folder ) + "/p2sr_core.dll" ) == "core 0.2.0" &&
			          text_of( boot::staged_folder( folder ) + "/mods/livesplit/mod.json" ) == "livesplit 0.2.0";
			const std::size_t asked = host.m_requests;
			ok = ok && check( staging.m_data.c_str( ), day, result ) && result.m_state == update_state_t::staged &&
			     !result.m_staged_now && !result.m_notify && host.m_requests == asked + 1 &&
			     UpdateCheck::about_line( result, true ) ==
			         "Version 0.2.0 is downloaded: it installs the next time you start.";

			return ok;
		}

		// download, checks and staging against the fake host: a good
		// release stages; a bad checksum, a missing or bad signature or an
		// asset from another host is refused and nothing is staged.
		bool test_staging( ) {
			// a 0.1.0 client that installs updates, with its asset host.
			TempFolder        data{ "update_stage_data" }, client{ "update_stage_client" };
			const auto        seed = test_seed( 11 );
			const auto        key  = demos::signature::public_key( seed );
			const std::string folder{ client.path( ) };
			fake_releases_t   host;

			check_options_t staged_options = options( host, "0.1.0", 100000 );
			staged_options.m_install       = true;
			staged_options.m_client_folder = client.path( );
			staged_options.m_package       = &windows_package;
			staged_options.m_test_key      = key.data( );

			staging_t            staging{ host, staged_options, data.path( ), folder };
			const fake_release_t good = fake_release( "0.2.0", client_files( "0.2.0" ), seed );
			bool                 ok   = refuses_bad_releases( staging, good, seed );
			std::string          version;

			ok = ok && good_release_stages_once( staging, good );

			check_result_t result;

			// with installing off it is only announced.
			TempFolder      off_data{ "update_stage_off" };
			check_options_t off = staged_options;
			off.m_install       = false;
			ok = ok && check( off_data.path( ), off, result ) && result.m_state == update_state_t::newer &&
			     result.m_notify && result.m_install_problem.empty( );

			// a staged update no newer than the client is dropped.
			TempFolder      newer_data{ "update_stage_newer" };
			check_options_t updated = staged_options;
			updated.m_current       = "0.2.0";
			ok = ok && check( newer_data.path( ), updated, result ) && result.m_state == update_state_t::current &&
			     !boot::staged_version( folder, version );

			return ok && cancel_stages_nothing( staging );
		}

		// an installed 0.1.0 with a player's own mod, and 0.2.0 staged.
		void install_old( const std::string& folder, const std::vector< packed_t >& staged ) {
			put_file( folder + "/p2sr.exe", "boot 0.1.0" );
			put_file( folder + "/p2sr_core.dll", "core 0.1.0" );
			put_file( folder + "/version.txt", "0.1.0\n" );
			put_file( folder + "/ui/menu.rml", "menu 0.1.0" );
			put_file( folder + "/ui/old.rml", "gone in 0.2.0" );
			put_file( folder + "/mods/livesplit/mod.json", "livesplit 0.1.0" );
			put_file( folder + "/mods/mine/mod.json", "a player's mod" );
			put_file( folder + "/Uninstall.cmd", "uninstall" );

			for( const packed_t& file : staged )
				put_file( boot::staged_folder( folder ) + "/" + file.m_path, file.m_data );
		}

		// the core's side: the boot's outcome reaches the About line and the toast.
		bool core_reports_update( const std::string& folder ) {
			bool ok = true;

			TempFolder      data{ "update_apply_data" };
			fake_releases_t host;
			host.m_body                = release_body( "v0.2.0" );
			check_options_t installing = options( host, "0.2.0", 100000 );
			installing.m_install       = true;
			installing.m_client_folder = folder.c_str( );
			installing.m_package       = &windows_package;
			write_file( boot::update_folder( folder ) + "/result.txt", "0.2.0\napplied\n\n" );
			check_result_t result;
			ok = ok && check( data.path( ), installing, result ) && result.m_updated &&
			     result.m_state == update_state_t::current &&
			     UpdateCheck::about_line( result, true ) == "Updated to this version. It is the latest.";

			return ok;
		}

		// the boot's swap: the new files in, the player's own files in mods/
		// kept, the old ones gone with the backup, the outcome for the core.
		bool test_apply( ) {
			// an old client with 0.2.0 beside it.
			TempFolder        client{ "update_apply" };
			const std::string folder{ client.path( ) };
			install_old( folder, client_files( "0.2.0" ) );

			std::string version, problem;

			// nothing marked staged yet; a development build never installs.
			bool ok = boot::apply_update( folder, "0.1.0", "p2sr.exe", "p2sr_core.dll", version, problem ) ==
			              boot::apply_t::nothing &&
			          boot::mark_staged( folder, "0.2.0" ) &&
			          boot::apply_update( folder, "0.0.0-dev.5+abc", "p2sr.exe", "p2sr_core.dll", version, problem ) ==
			              boot::apply_t::nothing &&
			          boot::staged_version( folder, version );

			ok = ok &&
			     boot::apply_update( folder, "0.1.0", "p2sr.exe", "p2sr_core.dll", version, problem ) ==
			         boot::apply_t::applied &&
			     version == "0.2.0" && text_of( folder + "/p2sr.exe" ) == "boot 0.2.0" &&
			     text_of( folder + "/p2sr_core.dll" ) == "core 0.2.0" &&
			     text_of( folder + "/ui/menu.rml" ) == "menu 0.2.0" && !exists( folder + "/ui/old.rml" ) &&
			     text_of( folder + "/mods/livesplit/mod.json" ) == "livesplit 0.2.0" &&
			     text_of( folder + "/mods/mine/mod.json" ) == "a player's mod" &&
			     text_of( folder + "/Uninstall.cmd" ) == "uninstall" && !exists( folder + "/Install.cmd" ) &&
			     !boot::staged_version( folder, version ) && !exists( boot::update_folder( folder ) + "/backup" ) &&
			     !exists( boot::update_folder( folder ) + "/applying.txt" );

			boot::update_result_t last;
			ok = ok && boot::take_update_result( folder, last ) && last.m_version == "0.2.0" && last.m_applied &&
			     !boot::take_update_result( folder, last );

			// staged again, but not newer than the client that now runs: dropped.
			for( const packed_t& file : client_files( "0.2.0" ) )
				put_file( boot::staged_folder( folder ) + "/" + file.m_path, file.m_data );

			ok = ok && boot::mark_staged( folder, "0.2.0" ) &&
			     boot::apply_update( folder, "0.2.0", "p2sr.exe", "p2sr_core.dll", version, problem ) ==
			         boot::apply_t::nothing &&
			     !boot::staged_version( folder, version );

			ok = ok && core_reports_update( folder );

			return ok;
		}

		// moves ui to the backup and the staged ui in, as a swap does.
		void swap_ui_in( const std::string& folder, std::error_code& error ) {
			std::filesystem::create_directories( std::filesystem::u8path( boot::update_folder( folder ) + "/backup" ),
			                                     error );
			std::filesystem::rename( std::filesystem::u8path( folder + "/ui" ),
			                         std::filesystem::u8path( boot::update_folder( folder ) + "/backup/ui" ), error );
			std::filesystem::rename( std::filesystem::u8path( boot::staged_folder( folder ) + "/ui" ),
			                         std::filesystem::u8path( folder + "/ui" ), error );
		}

		// a swap cut off after ui went in: the next start puts the old ui back first. this client is 0.2.0 by then, so
		// the staged update is dropped after and only the rollback shows.
		bool next_start_rolls_back( const std::string& folder ) {
			std::string     version, problem;
			std::error_code error;
			bool            ok = true;

			std::filesystem::remove( std::filesystem::u8path( folder + "/triggers" ), error );
			put_file( boot::update_folder( folder ) + "/applying.txt", "1 ui\n0 triggers/base\n" );
			swap_ui_in( folder, error );
			ok = ok && !error && text_of( folder + "/ui/menu.rml" ) == "menu 0.2.0" &&
			     boot::apply_update( folder, "0.2.0", "p2sr.exe", "p2sr_core.dll", version, problem ) ==
			         boot::apply_t::nothing &&
			     text_of( folder + "/ui/menu.rml" ) == "menu 0.1.0" &&
			     !exists( boot::update_folder( folder ) + "/applying.txt" ) &&
			     !exists( boot::update_folder( folder ) + "/backup" );

			return ok;
		}

		// the same cut-off swap at a start that does install: ui back, then the whole update in.
		bool rolls_back_then_applies( const std::string& folder, const std::vector< packed_t >& staged ) {
			std::string     version, problem;
			std::error_code error;
			bool            ok = true;

			for( const packed_t& file : staged )
				put_file( boot::staged_folder( folder ) + "/" + file.m_path, file.m_data );

			ok = ok && boot::mark_staged( folder, "0.2.0" );
			put_file( boot::update_folder( folder ) + "/applying.txt", "1 ui\n" );
			swap_ui_in( folder, error );
			ok = ok && !error &&
			     boot::apply_update( folder, "0.1.0", "p2sr.exe", "p2sr_core.dll", version, problem ) ==
			         boot::apply_t::applied &&
			     text_of( folder + "/ui/menu.rml" ) == "menu 0.2.0" &&
			     text_of( folder + "/p2sr.exe" ) == "boot 0.2.0" &&
			     text_of( folder + "/triggers/base/sp.json" ) == "triggers 0.2.0" &&
			     !exists( boot::update_folder( folder ) + "/applying.txt" );

			return ok;
		}

		// a swap that fails halfway puts every old file back and keeps the
		// update staged for the next start; so does a start after a swap
		// that never finished.
		bool test_rollback( ) {
			// an old client and a staged update.
			TempFolder        client{ "update_rollback" };
			const std::string folder{ client.path( ) };

			// the swap goes in name order: mods/livesplit, p2sr.exe,
			// p2sr_core.dll, then triggers/base, which can't go in where a
			// file named triggers stands.
			std::vector< packed_t > staged = client_files( "0.2.0" );
			staged.push_back( { "triggers/base/sp.json", "triggers 0.2.0", false } );
			install_old( folder, staged );
			put_file( folder + "/triggers", "not a folder" );

			std::string version, problem;
			bool        ok = boot::mark_staged( folder, "0.2.0" ) &&
			          boot::apply_update( folder, "0.1.0", "p2sr.exe", "p2sr_core.dll", version, problem ) ==
			              boot::apply_t::failed &&
			          !problem.empty( );
			ok = ok && text_of( folder + "/p2sr.exe" ) == "boot 0.1.0" &&
			     text_of( folder + "/p2sr_core.dll" ) == "core 0.1.0" &&
			     text_of( folder + "/mods/livesplit/mod.json" ) == "livesplit 0.1.0" &&
			     text_of( folder + "/ui/menu.rml" ) == "menu 0.1.0" &&
			     text_of( folder + "/triggers" ) == "not a folder" && boot::staged_version( folder, version ) &&
			     version == "0.2.0" && text_of( boot::staged_folder( folder ) + "/p2sr.exe" ) == "boot 0.2.0" &&
			     text_of( boot::staged_folder( folder ) + "/mods/livesplit/mod.json" ) == "livesplit 0.2.0" &&
			     !exists( boot::update_folder( folder ) + "/applying.txt" );
			boot::update_result_t last;
			ok = ok && boot::take_update_result( folder, last ) && last.m_version == "0.2.0" && !last.m_applied &&
			     !last.m_problem.empty( );

			ok = ok && next_start_rolls_back( folder );

			ok = ok && rolls_back_then_applies( folder, staged );

			return ok;
		}

		// the files the user data folder's root held move to cache/ once, the
		// toast's version with them; a stale copy left there later goes.
		bool test_old_place( ) {
			// the old files in the folder's root.
			TempFolder      folder{ "update_check_old_place" };
			fake_releases_t releases;
			releases.m_body = release_body( "v0.2.0" );
			check_result_t result;

			// the first start moves them.
			bool ok =
			    write_file( folder.file( "update_check.json" ),
			                R"({ "checked_at": 10, "reached": true, "latest": "0.2.0", "notified": "0.2.0" })" ) &&
			    write_file( folder.file( "update_releases.json" ), "[]" );
			ok = ok && check( folder.path( ), options( releases, "0.1.0", 1000 ), result ) &&
			     result.m_state == update_state_t::newer && !result.m_notify &&
			     !exists( folder.file( "update_check.json" ) ) && !exists( folder.file( "update_releases.json" ) ) &&
			     exists( folder.file( "cache/update_check.json" ) ) &&
			     exists( folder.file( "cache/update_releases.json" ) );

			// the next start finds nothing to move.
			ok = ok && check( folder.path( ), options( releases, "0.1.0", 1001 ), result ) && !result.m_notify &&
			     !exists( folder.file( "update_check.json" ) );

			// a copy an older client wrote beside the cache is dropped, the cache kept.
			ok = ok && write_file( folder.file( "update_check.json" ), R"({ "notified": "" })" ) &&
			     check( folder.path( ), options( releases, "0.1.0", 1002 ), result ) && !result.m_notify &&
			     !exists( folder.file( "update_check.json" ) );

			return ok;
		}

		// every start asks, whatever the clock says; the toast's version is
		// remembered so it shows once.
		bool test_every_start( ) {
			// a releases endpoint with one newer release.
			TempFolder      folder{ "update_check_daily" };
			fake_releases_t releases;
			releases.m_body = release_body( "v0.2.0" );
			check_result_t result;

			bool ok = check( folder.path( ), options( releases, "0.1.0", 100000 ), result ) && result.m_checked &&
			          result.m_state == update_state_t::newer && result.m_notify && result.m_latest == "0.2.0" &&
			          result.m_page == "https://github.com/aIIison/client/releases/tag/v0.2.0" &&
			          releases.m_requests == 1 && releases.m_urls[ 0 ] == releases_url &&
			          releases.m_agents[ 0 ] == "P2SR-Client/test";

			// the next start, a second later: asks again, the same answer, and no second toast.
			ok = ok && check( folder.path( ), options( releases, "0.1.0", 100001 ), result ) && result.m_checked &&
			     result.m_state == update_state_t::newer && !result.m_notify && result.m_latest == "0.2.0" &&
			     releases.m_requests == 2;

			// a still newer release toasts again.
			releases.m_body = release_body( "v0.3.0-rc.1" );
			ok = ok && check( folder.path( ), options( releases, "0.1.0", 100002 ), result ) && result.m_checked &&
			     result.m_notify && result.m_latest == "0.3.0-rc.1" && releases.m_requests == 3;

			// a clock set back asks too.
			ok = ok && check( folder.path( ), options( releases, "0.1.0", 50 ), result ) && result.m_checked &&
			     !result.m_notify && releases.m_requests == 4;

			// the client updated: the same release is now current.
			ok = ok && check( folder.path( ), options( releases, "0.3.0-rc.1", 51 ), result ) &&
			     result.m_state == update_state_t::current && !result.m_notify && releases.m_requests == 5;

			return ok;
		}

		// every start asks with the last answer's ETag: "not modified" (free of GitHub's request limit) keeps the old
		// answer, a changed list replaces it, and the request limit says so in the player's words.
		bool test_etag( ) {
			// a list with an ETag.
			TempFolder      folder{ "update_check_etag" };
			fake_releases_t releases;
			releases.m_body = release_body( "v0.2.0" );
			releases.m_etag = "\"one\"";
			check_result_t result;

			bool ok = check( folder.path( ), options( releases, "0.1.0", 1000 ), result ) &&
			          result.m_state == update_state_t::newer && result.m_latest == "0.2.0" &&
			          releases.m_not_modified == 0;
			ok = ok && check( folder.path( ), options( releases, "0.1.0", 1001 ), result ) && result.m_checked &&
			     result.m_state == update_state_t::newer && result.m_latest == "0.2.0" && !result.m_notify &&
			     releases.m_not_modified == 1 && releases.m_requests == 2;

			// a new release: a new ETag and the new answer.
			releases.m_body = release_body( "v0.3.0" );
			releases.m_etag = "\"two\"";
			ok              = ok && check( folder.path( ), options( releases, "0.1.0", 1002 ), result ) &&
			     result.m_latest == "0.3.0" && result.m_notify && releases.m_not_modified == 1;

			// the kept answer gone: asked without the ETag.
			std::filesystem::remove( std::filesystem::u8path( folder.file( "cache/update_releases.json" ) ) );
			ok = ok && check( folder.path( ), options( releases, "0.1.0", 1003 ), result ) &&
			     result.m_latest == "0.3.0" && releases.m_not_modified == 1 && releases.m_requests == 4;

			// GitHub's request limit: the last answer stays, the reason says why.
			releases.m_code = 403;
			ok              = ok && check( folder.path( ), options( releases, "0.1.0", 1004 ), result ) &&
			     result.m_state == update_state_t::newer && result.m_latest == "0.3.0" &&
			     result.m_problem.find( "request limit" ) != std::string::npos;

			return ok;
		}

		// offline, and the private repo's 404: quiet, and the last known
		// release still shows.
		bool test_offline_cache( ) {
			// a releases endpoint and an empty data folder.
			TempFolder      folder{ "update_check_offline" };
			fake_releases_t releases;
			check_result_t  result;

			// never reached: unreachable, with the reason for p2sr_status only.
			releases.m_code = 404;
			bool ok         = check( folder.path( ), options( releases, "0.1.0", 1000 ), result ) && result.m_checked &&
			          result.m_state == update_state_t::unreachable && !result.m_notify && result.m_latest.empty( ) &&
			          result.m_problem == "http error 404" && releases.m_requests == 1;
			ok = ok && check( folder.path( ), options( releases, "0.1.0", 2000 ), result ) && result.m_checked &&
			     result.m_state == update_state_t::unreachable && result.m_problem == "http error 404" &&
			     releases.m_requests == 2;

			// reached once, then offline: the cached newer release stays, its toast doesn't repeat.
			releases.m_code = 0;
			releases.m_body = release_body( "v0.2.0" );
			ok              = ok && check( folder.path( ), options( releases, "0.1.0", 3000 ), result ) &&
			     result.m_state == update_state_t::newer && result.m_notify;
			releases.m_offline = true;
			ok = ok && check( folder.path( ), options( releases, "0.1.0", 4000 ), result ) && result.m_checked &&
			     result.m_state == update_state_t::newer && !result.m_notify && result.m_latest == "0.2.0" &&
			     !result.m_page.empty( ) && result.m_problem == "network error";

			// a development build never asks, whatever the cache says.
			const std::size_t asked = releases.m_requests;
			ok                      = ok && check( folder.path( ), options( releases, "0.0.0-dev", 5000 ), result ) &&
			     result.m_state == update_state_t::dev && !result.m_checked && releases.m_requests == asked;

			// a damaged cache is a first check.
			write_file( folder.file( "cache/update_check.json" ), "{ broken" );
			releases.m_offline = false;
			ok = ok && check( folder.path( ), options( releases, "0.1.0", 6000 ), result ) && result.m_checked &&
			     result.m_notify;

			return ok;
		}

		// runs frames until done, for at most five seconds.
		void frames_until_done( Events& events, const UpdateCheck& check ) {
			for( int frame = 0; frame < 500 && !check.done( ); ++frame ) {
				events.dispatch( frame_event_t{ } );
				std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
			}
		}

		// where keep_line puts the log: the client's log takes no context of ours.
		std::vector< std::string >* g_log_lines{ };

		void keep_line( void*, const char* line ) {
			g_log_lines->emplace_back( line );
		}

		// with the setting off and in a development build nothing is requested and nothing listens.
		bool off_and_dev_never_ask( UpdateCheck::sources_t sources, const fake_releases_t& releases, Events& events,
		                            Config& config, const settings::AboutPage& about ) {
			// the setting off: no request, the About line says so.
			config.set_toggle( config.find( UpdateCheck::setting_name ), false );
			const std::size_t asked = releases.m_requests;
			UpdateCheck       off;
			bool              ok = off.install( sources ) && off.done( ) && !off.enabled( ) &&
			          std::strcmp( about.update( ), "Update check is off." ) == 0 && about.release_page( )[ 0 ] == '\0';
			off.remove( );

			// a development build: no request, no listener.
			config.set_toggle( config.find( UpdateCheck::setting_name ), true );
			sources.m_version = "0.0.0-dev";
			UpdateCheck dev;
			ok = ok && dev.install( sources ) && dev.done( ) && events.listener_count( event_t::frame ) == 0 &&
			     std::strcmp( about.update( ), "A development build doesn't check for updates." ) == 0;
			std::this_thread::sleep_for( std::chrono::milliseconds{ 50 } );
			ok = ok && releases.m_requests == asked && asked == 1;

			dev.remove( );
			return ok;
		}

		bool test_address_replaces_releases( UpdateCheck::sources_t sources, const fake_releases_t& releases,
		                                     Events& events, Config& config ) {
			// in test mode a game test's stub address replaces the releases;
			// outside it, the address was the constant (above).
			TempFolder stub_data{ "update_check_stub" };
			sources.m_version   = "0.1.0";
			sources.m_test_mode = true;
			sources.m_user_data = stub_data.path( );

			// config.ini's value, as a game test writes it.
			setting_info_t test_url{ };
			test_url.m_name        = UpdateCheck::test_url_setting;
			test_url.m_owner       = "client";
			test_url.m_section     = "Updates";
			test_url.m_label       = "Releases address";
			test_url.m_description = "A test's stub.";
			test_url.m_type        = setting_type_t::text;
			UpdateCheck stubbed;
			bool        ok = releases.m_urls[ 0 ] == releases_url &&
			          config.set_text( config.add( test_url ), "http://127.0.0.1:1/releases" ) &&
			          stubbed.install( sources );
			if( ok )
				frames_until_done( events, stubbed );

			ok = ok && stubbed.done( ) && releases.m_urls.back( ) == "http://127.0.0.1:1/releases";

			stubbed.remove( );
			return ok;
		}

		// the client's side: queued on the leaderboard's worker, taken on a
		// frame, the About line filled, the frame listener gone afterwards;
		// the setting off and a development build never ask.
		bool test_client_side( ) {
			// the client's parts the check is installed with.
			TempFolder               folder{ "update_check_client" };
			Store                    store;
			Config                   config;
			Events                   events;
			Ui                       ui;
			settings::SettingsScreen screen( config, ui );
			settings::AboutPage      about;
			Leaderboard              board;
			fake_releases_t          releases;
			releases.m_body = release_body( "v9.0.0" );
			std::vector< std::string > lines;

			if( !screen.install( ) || !about.install( ui, screen, "0.1.0", "" ) ||
			    !board.install( config, store, folder.path( ) ) )
				return false;

			UpdateCheck::sources_t sources{ };
			sources.m_leaderboard   = &board;
			sources.m_events        = &events;
			sources.m_config        = &config;
			sources.m_about         = &about;
			sources.m_user_data     = folder.path( );
			sources.m_version       = "0.1.0";
			sources.m_fetch         = &fake_fetch;
			sources.m_fetch_context = &releases;
			sources.m_now           = 100000;
			g_log_lines             = &lines;
			sources.m_log           = &keep_line;

			// on: a check is queued, and frames pick its answer up.
			UpdateCheck check;

			bool ok = check.install( sources ) && check.enabled( ) &&
			          std::strcmp( about.update( ), "Checking for updates." ) == 0 &&
			          events.listener_count( event_t::frame ) == 1;
			if( ok )
				frames_until_done( events, check );

			ok = ok && check.done( ) && check.result( ).m_state == update_state_t::newer &&
			     std::strcmp( about.update( ), "Version 9.0.0 is out." ) == 0 &&
			     std::strcmp( about.release_page( ), "https://github.com/aIIison/client/releases/tag/v9.0.0" ) == 0 &&
			     events.listener_count( event_t::frame ) == 0 && lines.size( ) == 2 &&
			     lines[ 1 ] == "[p2sr] update check: toast: Version 9.0.0 is out. Settings > About links to it.";
			check.remove( );

			ok = ok && off_and_dev_never_ask( sources, releases, events, config, about );
			ok = ok && test_address_replaces_releases( sources, releases, events, config );
			board.remove( );
			about.remove( );

			return ok;
		}

		std::string version_of( const release_t* release ) {
			return release ? release->m_version : std::string{ "none" };
		}

		// a development build's offers: the newest release, and with
		// pre-releases on the newest of all; drafts never.
		bool test_dev_offers( ) {
			// a pre-release newer than the release.
			offers_t offers;

			bool ok = parse_offers( "[ " + release_entry( "v0.5.0-beta.2", true ) + ", " +
			                            release_entry( "v0.6.0", false, true ) + ", " + release_entry( "v0.4.0" ) +
			                            ", " + release_entry( "v0.4.0-beta.1", true ) + " ]",
			                        &windows_package, offers ) &&
			          version_of( offer( offers, false ) ) == "0.4.0" &&
			          version_of( offer( offers, true ) ) == "0.5.0-beta.2" && offer( offers, true )->m_prerelease;

			// a release newer than every pre-release is the offer either way.
			ok = ok &&
			     parse_offers( "[ " + release_entry( "v0.5.0" ) + ", " + release_entry( "v0.5.0-rc.1", true ) + " ]",
			                   &windows_package, offers ) &&
			     version_of( offer( offers, false ) ) == "0.5.0" && version_of( offer( offers, true ) ) == "0.5.0";

			// only pre-releases: nothing without them; nothing readable at all.
			ok = ok && parse_offers( "[ " + release_entry( "v0.1.0-beta.1", true ) + " ]", &windows_package, offers ) &&
			     !offer( offers, false ) && version_of( offer( offers, true ) ) == "0.1.0-beta.1" &&
			     !parse_offers( "[ ]", &windows_package, offers ) && !offer( offers, true );

			// the button's steps, and the About line's.
			ok = ok && UpdateCheck::install_label( dev_install_t::idle, "0.4.0" ) == "Install 0.4.0" &&
			     UpdateCheck::install_label( dev_install_t::confirming, "0.4.0" ) == "Confirm install 0.4.0" &&
			     UpdateCheck::install_label( dev_install_t::installing, "0.4.0" ) == "Downloading 0.4.0" &&
			     UpdateCheck::install_label( dev_install_t::idle, "" ).empty( );
			ok = ok && UpdateCheck::dev_line( "", "", "" ) == "A development build doesn't check for updates." &&
			     UpdateCheck::dev_line( "0.4.0", "", "" ) ==
			         "Version 0.4.0 is downloaded: it replaces this development build the next time you start." &&
			     UpdateCheck::dev_line( "0.4.0", "", "p2sr.exe couldn't be moved" ) ==
			         "Version 0.4.0 couldn't be installed: p2sr.exe couldn't be moved. It tries again the next time "
			         "you start.";

			return ok;
		}

		// serves the release and stages it as the player's choice.
		bool staged_with( fake_releases_t& host, const check_options_t& chosen, const fake_release_t& served,
		                  std::string& why ) {
			serve( host, served, "0.2.0" );
			offers_t    offers;
			std::string reason;
			bool        cancelled = false;

			return read_offers( chosen, offers, reason ) && offer( offers, false ) &&
			       stage_release( chosen, *offer( offers, false ), why, cancelled );
		}

		// staged the player's way: checked like an update and marked chosen, or refused saying why.
		bool stages_chosen_release( ) {
			std::string version, problem;
			bool        ok = true;

			TempFolder      dev_client{ "update_dev_stage" };
			const auto      seed = test_seed( 21 );
			const auto      key  = demos::signature::public_key( seed );
			fake_releases_t host;
			check_options_t chosen       = options( host, "0.0.0-dev", 100000 );
			chosen.m_client_folder       = dev_client.path( );
			chosen.m_package             = &windows_package;
			chosen.m_test_key            = key.data( );
			chosen.m_chosen              = true;
			const fake_release_t good    = fake_release( "0.2.0", client_files( "0.2.0" ), seed );
			fake_release_t       bad_sum = good;
			bad_sum.m_package[ 50 ] ^= 1;
			fake_release_t bad_signature = good;
			bad_signature.m_signature    = sign_sums( good.m_sums, test_seed( 22 ) );

			const std::string dev_folder{ dev_client.path( ) };
			ok = ok && !staged_with( host, chosen, bad_sum, problem ) &&
			     problem.find( "checksum" ) != std::string::npos && !boot::staged_version( dev_folder, version ) &&
			     !staged_with( host, chosen, bad_signature, problem ) &&
			     problem.find( "signature" ) != std::string::npos && !boot::staged_version( dev_folder, version );
			ok = ok && staged_with( host, chosen, good, problem ) && boot::staged_version( dev_folder, version ) &&
			     version == "0.2.0" && boot::staged_chosen( dev_folder );

			return ok;
		}

		// the boot's exception: a development build installs the
		// release the player chose, never one it wasn't asked for; a release
		// build ignores the mark and still drops what isn't newer.
		bool test_dev_apply( ) {
			// a chosen update beside an old client.
			TempFolder        client{ "update_dev_apply" };
			const std::string folder{ client.path( ) };
			install_old( folder, client_files( "0.2.0" ) );

			std::string version, problem;
			bool        ok = boot::mark_staged( folder, "0.2.0" ) && !boot::staged_chosen( folder ) &&
			          boot::apply_update( folder, "0.0.0-dev.7+abc", "p2sr.exe", "p2sr_core.dll", version, problem ) ==
			              boot::apply_t::nothing &&
			          boot::staged_version( folder, version ) && text_of( folder + "/p2sr_core.dll" ) == "core 0.1.0";
			ok = ok && boot::mark_staged( folder, "0.2.0", true ) && boot::staged_chosen( folder ) &&
			     boot::staged_version( folder, version ) && version == "0.2.0" &&
			     boot::apply_update( folder, "0.0.0-dev.7+abc", "p2sr.exe", "p2sr_core.dll", version, problem ) ==
			         boot::apply_t::applied &&
			     version == "0.2.0" && text_of( folder + "/p2sr_core.dll" ) == "core 0.2.0" &&
			     text_of( folder + "/mods/mine/mod.json" ) == "a player's mod" &&
			     !boot::staged_version( folder, version );

			// a chosen mark on a release build: not newer, so dropped.
			for( const packed_t& file : client_files( "0.1.0" ) )
				put_file( boot::staged_folder( folder ) + "/" + file.m_path, file.m_data );

			ok = ok && boot::mark_staged( folder, "0.1.0", true ) &&
			     boot::apply_update( folder, "0.2.0", "p2sr.exe", "p2sr_core.dll", version, problem ) ==
			         boot::apply_t::nothing &&
			     !boot::staged_version( folder, version ) && text_of( folder + "/p2sr_core.dll" ) == "core 0.2.0";

			ok = ok && stages_chosen_release( );

			return ok;
		}

		// runs frames until the check listens no more; true when it has offers.
		bool offers_arrive( Events& events, UpdateCheck& check ) {
			for( int frame = 0; frame < 500 && events.listener_count( event_t::frame ) != 0; ++frame ) {
				events.dispatch( frame_event_t{ } );
				std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
			}

			return check.offers( ) != nullptr;
		}

		// pre-releases on (the default), then off: the offer follows, and a pending confirm doesn't carry over.
		bool offer_follows_setting( UpdateCheck& check, Config& config ) {
			bool ok = offer( *check.offers( ), true )->m_version == "0.3.0-beta.1" && check.press_install( ) &&
			          check.install_step( ) == dev_install_t::confirming;
			ok = ok && config.set_toggle( config.find( UpdateCheck::prereleases_setting ), false ) &&
			     check.install_step( ) == dev_install_t::idle;

			return ok;
		}

		// two presses: asked, then downloaded, checked and staged as chosen.
		bool two_presses_install( UpdateCheck& check, Events& events, const char* client ) {
			std::string version;
			bool        ok = check.press_install( ) && check.install_step( ) == dev_install_t::confirming &&
			          !boot::staged_version( client, version ) && check.press_install( ) &&
			          check.install_step( ) == dev_install_t::installing;
			offers_arrive( events, check );
			ok = ok && check.install_step( ) == dev_install_t::idle && check.staged( ) == "0.2.0" &&
			     boot::staged_version( client, version ) && version == "0.2.0" && boot::staged_chosen( client ) &&
			     !check.press_install( );

			return ok;
		}

		// the client's side on a development build: the offers read once on
		// the worker, the heading's button asks, then stages the choice.
		bool test_dev_client_side( ) {
			// the client's parts, and a signed release on the host.
			TempFolder               folder{ "update_dev_client" }, client{ "update_dev_client_folder" };
			Store                    store;
			Config                   config;
			Events                   events;
			Ui                       ui;
			settings::SettingsScreen screen( config, ui );
			Leaderboard              board;
			const auto               seed = test_seed( 31 );
			const auto               key  = demos::signature::public_key( seed );
			fake_releases_t          releases;
			const fake_release_t     good = fake_release( "0.2.0", client_files( "0.2.0" ), seed );
			serve( releases, good, "0.2.0" );

			// a pre-release newer than the release, for the other setting.
			releases.m_body.insert( 2, release_entry( "v0.3.0-beta.1", true ) + ", " );

			if( !screen.install( ) || !board.install( config, store, folder.path( ) ) )
				return false;

			// the test's release key, as a game test writes it.
			setting_info_t test_key{ };
			test_key.m_name        = UpdateCheck::test_key_setting;
			test_key.m_owner       = "client";
			test_key.m_section     = "Updates";
			test_key.m_label       = "Release key";
			test_key.m_description = "A test's key.";
			test_key.m_type        = setting_type_t::text;

			if( !config.set_text( config.add( test_key ), hex_text( key.data( ), key.size( ) ).c_str( ) ) )
				return false;

			// a development build, in test mode.
			UpdateCheck::sources_t sources{ };
			sources.m_leaderboard   = &board;
			sources.m_events        = &events;
			sources.m_config        = &config;
			sources.m_settings      = &screen;
			sources.m_user_data     = folder.path( );
			sources.m_version       = "0.0.0-dev";
			sources.m_client_folder = client.path( );
			sources.m_package       = &windows_package;
			sources.m_test_mode     = true;
			sources.m_fetch         = &fake_fetch;
			sources.m_fetch_context = &releases;
			sources.m_now           = 100000;

			// the offers are read once; nothing is checked.
			UpdateCheck check;
			bool        ok = check.install( sources ) && check.done( ) && offers_arrive( events, check ) &&
			          releases.m_requests == 1 && !exists( folder.path( ) + std::string{ "/update_check.json" } );

			ok = ok && offer_follows_setting( check, config ) && two_presses_install( check, events, client.path( ) );
			board.remove( );
			check.remove( );

			return ok;
		}

		constexpr test_t tests[]{
		    { "update check versions", &test_versions },
		    { "update check releases answer", &test_parse_releases },
		    { "update check every start", &test_every_start },
		    { "update check etag", &test_etag },
		    { "update check offline cache", &test_offline_cache },
		    { "update check old place", &test_old_place },
		    { "update check client side", &test_client_side },
		    { "update packages", &test_packages },
		    { "update signatures and hosts", &test_signatures },
		    { "update staging", &test_staging },
		    { "update apply", &test_apply },
		    { "update rollback", &test_rollback },
		    { "update dev offers", &test_dev_offers },
		    { "update dev apply", &test_dev_apply },
		    { "update dev client side", &test_dev_client_side },
		};
	}

	test_table_t update_check_tests( ) noexcept {
		return make_table( tests );
	}
}
