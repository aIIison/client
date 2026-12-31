// a release's package: checks, staging, the swap at the next start and going back.

#include "boot_update.h"
#include "demos/demo_signature.h"
#include "files.h"
#include "linux_build.h"
#include "sha256.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "update_check/update_check.h"
#include "update_test_support.h"

#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		using update_check::asset_allowed;
		using update_check::check;
		using update_check::check_result_t;
		using update_check::find_sum;
		using update_check::package_file_t;
		using update_check::read_tar_gz;
		using update_check::read_zip;
		using update_check::sums_signed;
		using update_check::test_origin;
		using update_check::update_state_t;
		using update_check::UpdateCheck;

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

			std::string damaged = make_zip( files, false );
			damaged[ 40 ] ^= 1;
			if( !( !read_zip( damaged, &collect, &read, problem ) && problem.find( "damaged" ) != std::string::npos ) )
				return false;

			// a file said to start near the largest number: the check of its place must not wrap around.
			damaged                 = make_zip( files, false );
			const std::size_t entry = damaged.find( "PK\x01\x02" );
			damaged.replace( entry + 42, 4, "\xF0\xFF\xFF\xFF" );
			if( !( !read_zip( damaged, &collect, &read, problem ) && problem == "the package's entries are broken" ) )
				return false;

			damaged = make_tar_gz( tar_files );
			damaged[ 600 ] ^= 1;
			if( !( !read_tar_gz( damaged, &collect, &read, problem ) &&
			       !read_tar_gz( "junk", &collect, &read, problem ) && !read_zip( "junk", &collect, &read, problem ) &&
			       !read_zip( make_zip( files ).substr( 0, 100 ), &collect, &read, problem ) ) )
				return false;

			return true;
		}

		// a path out of the package, absolute, or with a drive is refused.
		bool refuses_outside_paths( ) {
			std::vector< package_file_t > read;
			std::string                   problem;

			for( const char* path : { "../evil.dll", "ui/../../evil.dll", "/etc/evil", "C:/evil.dll", "ui/./x" } ) {
				if( !( !read_zip( make_zip( { { path, "x", false } } ), &collect, &read, problem ) &&
				       problem.find( "outside" ) != std::string::npos ) )
					return false;

				if( read_tar_gz( make_tar_gz( { { path, "x", false } } ), &collect, &read, problem ) )
					return false;
			}

			return true;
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
			if( !( read_zip( make_zip( files ), &collect, &read, problem ) && read.size( ) == 3 &&
			       read[ 0 ].m_path == "p2sr.exe" && read[ 0 ].m_data == files[ 0 ].m_data &&
			       read[ 1 ].m_path == "ui/theme/theme.rcss" && read[ 1 ].m_data == "body { }" &&
			       read[ 2 ].m_data.empty( ) && !read[ 0 ].m_executable ) )
				return false;

			read.clear( );
			if( !( read_zip( make_zip( files, false ), &collect, &read, problem ) && read.size( ) == 3 &&
			       read[ 0 ].m_data == files[ 0 ].m_data ) )
				return false;

			// Windows PowerShell's backslashes read as folders.
			read.clear( );
			if( !( read_zip( make_zip( { { "ui\\menu.rml", "<rml/>", false } } ), &collect, &read, problem ) &&
			       read.size( ) == 1 && read[ 0 ].m_path == "ui/menu.rml" ) )
				return false;

			// a tarball reads back too, with a long name.
			std::vector< packed_t > tar_files = files;
			tar_files.push_back( { long_name, "long", false } );
			read.clear( );
			if( !( read_tar_gz( make_tar_gz( tar_files ), &collect, &read, problem ) && read.size( ) == 4 &&
			       read[ 0 ].m_path == "p2sr.exe" && read[ 0 ].m_executable && read[ 0 ].m_data == files[ 0 ].m_data &&
			       !read[ 1 ].m_executable && read[ 3 ].m_path == long_name && read[ 3 ].m_data == "long" ) )
				return false;

			// damaged and unsafe archives.
			if( !refuses_damage( files, tar_files ) )
				return false;

			if( !refuses_outside_paths( ) )
				return false;

			return true;
		}

		// the release workflow's openssl signs the same bytes: its signature with the test seed 0x40..0x5f over these
		// checksums is ours (Ed25519 is deterministic).
		bool matches_openssl( const std::string& sums ) {
			const auto openssl_seed = test_seed( 0x40 );
			if( !( sign_sums( sums, openssl_seed ) ==
			           "aab281826227088461788cde46b5969ae45ed8249fecc17a4431b733d58c030f03f22b00d977b66dd3b04287b5d7c0b42"
			           "0377486423a65dfac322e9ade24480e\n" &&
			       sums_signed( sums,
			                    "aab281826227088461788cde46b5969ae45ed8249fecc17a4431b733d58c030f03f22b00d977b66dd3b04287"
			                    "b5d7c0b420377486423a65dfac322e9ade24480e\n",
			                    demos::signature::public_key( openssl_seed ).data( ) ) ) )
				return false;

			return true;
		}

		// assets come from the repo's release downloads, before and after its move, or a test's 127.0.0.1 origin.
		bool asset_hosts_checked( ) {
			if( !( asset_allowed( "https://github.com/aIIison/client/releases/download/v0.2.0/x.zip", nullptr ) &&
			       asset_allowed( "https://github.com/p2sr/client/releases/download/v0.2.0/x.zip", nullptr ) &&
			       !asset_allowed( "https://github.com/someone/client/releases/download/v0.2.0/x.zip", nullptr ) &&
			       !asset_allowed( "https://example.com/aIIison/client/releases/download/x.zip", nullptr ) &&
			       !asset_allowed( "http://github.com/aIIison/client/releases/download/v0.2.0/x.zip", nullptr ) &&
			       !asset_allowed( "http://127.0.0.1:8080/x.zip", nullptr ) &&
			       asset_allowed( "http://127.0.0.1:8080/x.zip", "http://127.0.0.1:8080/" ) &&
			       !asset_allowed( "http://127.0.0.1:8081/x.zip", "http://127.0.0.1:8080/" ) ) )
				return false;

			if( !( test_origin( "http://127.0.0.1:8080/releases" ) == "http://127.0.0.1:8080/" &&
			       test_origin( "http://localhost:8080/releases" ).empty( ) &&
			       test_origin( "https://api.github.com/repos/aIIison/client/releases" ).empty( ) &&
			       test_origin( "http://127.0.0.1:80a/" ).empty( ) ) )
				return false;

			return true;
		}

		bool test_signatures( ) {
			// checksums signed with a test key.
			const auto        seed = test_seed( 7 );
			const auto        key  = demos::signature::public_key( seed );
			const std::string sums =
			    "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef  p2sr-client-0.2.0-win32.zip\n";
			const std::string good = sign_sums( sums, seed );

			if( !sums_signed( sums, good, key.data( ) ) )
				return false;

			// without the test key only the release key counts; the
			// development key's seed is public, so its signature never does.
			const std::string development = sign_sums( sums, demos::signature::development_seed( ) );

			if( !( !sums_signed( sums, good, nullptr ) && !sums_signed( sums, development, nullptr ) &&
			       !sums_signed( sums, development, key.data( ) ) ) )
				return false;

			// other checksums, a flipped bit, a missing or short signature.
			std::string flipped = good;
			flipped[ 0 ]        = flipped[ 0 ] == '0' ? '1' : '0';

			if( !( !sums_signed( sums + " ", good, key.data( ) ) && !sums_signed( sums, flipped, key.data( ) ) &&
			       !sums_signed( sums, "", key.data( ) ) && !sums_signed( sums, good.substr( 0, 64 ), key.data( ) ) ) )
				return false;

			// a signature over the same hash without the prefix (a demo's
			// kind of message) isn't an update's.
			const std::string bare = sha256_hex( sums.data( ), sums.size( ) );
			const auto        demo = demos::signature::sign( seed, reinterpret_cast< const std::uint8_t* >( bare.data( ) ),
			                                                 bare.size( ) );
			if( sums_signed( sums, hex_text( demo.data( ), demo.size( ) ), key.data( ) ) )
				return false;

			if( !matches_openssl( sums ) )
				return false;

			// checksums in sha256sum's text and binary forms.
			std::string hex;
			if( !( find_sum( sums, "p2sr-client-0.2.0-win32.zip", hex ) &&
			       hex == "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef" &&
			       find_sum( "ABCDEF0123456789abcdef0123456789abcdef0123456789abcdef0123456789 *b.zip\r\n", "b.zip",
			                 hex ) &&
			       hex == "abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789" &&
			       !find_sum( sums, "p2sr-client-0.2.0-win32.zip.sig", hex ) && !find_sum( sums, "other.zip", hex ) ) )
				return false;

			if( !asset_hosts_checked( ) )
				return false;

			return true;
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
			       !exists( boot::staged_folder( staging.m_client ) );
		}

		// an earlier update's mark that can't be deleted: nothing is unpacked beside it, as the boot would take half a
		// package for a whole one. only Windows keeps a file because it is open.
		bool unpacks_nothing_marked( staging_t& staging, const fake_release_t& wrong_version ) {
			boot::mark_staged( staging.m_client, "0.1.5" );
			const std::ifstream open{ std::filesystem::u8path( boot::update_folder( staging.m_client ) ) / "staged.txt" };

			return open && refused( staging, wrong_version, os::linux_build ? "isn't version" : "can't be written" );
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
			       refused( staging, wrong_version, "isn't version 0.2.0" ) &&
			       unpacks_nothing_marked( staging, wrong_version );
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

			if( !( check( cancel_data.path( ), stopped, result ) && result.m_state == update_state_t::newer &&
			       !boot::staged_version( staging.m_client, version ) ) )
				return false;

			cancel.store( false );
			stopped.m_fetch         = &fake_fetch;
			stopped.m_fetch_context = &staging.m_host;

			return check( cancel_data.path( ), stopped, result ) && result.m_checked &&
			       result.m_state == update_state_t::staged;
		}

		os::http_response_t cancel_at_once( void* context, const os::http_request_t& ) {
			static_cast< std::atomic_bool* >( context )->store( true );
			os::http_response_t response;
			response.m_status = os::http_status_t::cancelled;

			return response;
		}

		// the game closes while the check asks: the last answer stays, not a failure.
		bool cancelled_check_is_forgotten( staging_t& staging ) {
			TempFolder       data{ "update_check_cancel" };
			std::atomic_bool cancel{ };
			check_options_t  options = staging.m_options;
			options.m_install        = false;
			options.m_cancel         = &cancel;
			check_result_t result;

			// a good answer, then one cut short.
			if( !( check( data.path( ), options, result ) && result.m_problem.empty( ) ) )
				return false;

			options.m_fetch         = &cancel_at_once;
			options.m_fetch_context = &cancel;
			if( !check( data.path( ), options, result ) )
				return false;

			// the flag is still set, so this only reads what was kept.
			return check( data.path( ), options, result ) && !result.m_checked && result.m_problem.empty( ) &&
			       result.m_state == update_state_t::newer;
		}

		// the good one stages: the next start asks for the list again but finds it staged, without downloading it
		// again.
		bool good_release_stages_once( staging_t& staging, const fake_release_t& good ) {
			fake_releases_t&  host   = staging.m_host;
			const std::string folder = staging.m_client;
			serve( host, good, "0.2.0" );

			// what a client left that was closed while it unpacked.
			std::error_code error;
			std::filesystem::create_directories( std::filesystem::u8path( boot::staged_folder( folder ) ), error );
			const std::string half = boot::staged_folder( folder ) + "/half.txt";
			write_file( half, "x" );

			check_options_t day = staging.m_options;
			day.m_now           = staging.m_now;
			check_result_t result;
			std::string    version;

			if( !( check( staging.m_data.c_str( ), day, result ) && result.m_state == update_state_t::staged &&
			       result.m_staged_now && result.m_install_problem.empty( ) &&
			       boot::staged_version( folder, version ) && version == "0.2.0" &&
			       !exists( half ) && read_text( boot::staged_folder( folder ) + "/p2sr_core.dll" ) == "core 0.2.0" &&
			       read_text( boot::staged_folder( folder ) + "/mods/livesplit/mod.json" ) == "livesplit 0.2.0" ) )
				return false;

			const std::size_t asked = host.m_requests;

			if( !( check( staging.m_data.c_str( ), day, result ) && result.m_state == update_state_t::staged &&
			       !result.m_staged_now && !result.m_notify && host.m_requests == asked + 1 &&
			       UpdateCheck::about_line( result, true ) ==
			           "Version 0.2.0 is downloaded: it installs the next time you start." ) )
				return false;

			return true;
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
			if( !refuses_bad_releases( staging, good, seed ) )
				return false;

			std::string version;

			if( !good_release_stages_once( staging, good ) )
				return false;

			check_result_t result;

			// with installing off it is only announced.
			TempFolder      off_data{ "update_stage_off" };
			check_options_t off = staged_options;
			off.m_install       = false;

			if( !( check( off_data.path( ), off, result ) && result.m_state == update_state_t::newer &&
			       result.m_notify && result.m_install_problem.empty( ) ) )
				return false;

			// a staged update no newer than the client is dropped.
			TempFolder      newer_data{ "update_stage_newer" };
			check_options_t updated = staged_options;
			updated.m_current       = "0.2.0";

			if( !( check( newer_data.path( ), updated, result ) && result.m_state == update_state_t::current &&
			       !boot::staged_version( folder, version ) ) )
				return false;

			return cancel_stages_nothing( staging ) && cancelled_check_is_forgotten( staging );
		}

		// the core's side: the boot's outcome reaches the About line and the toast.
		bool core_reports_update( const std::string& folder ) {
			TempFolder      data{ "update_apply_data" };
			fake_releases_t host;
			host.m_body                = release_body( "v0.2.0" );
			check_options_t installing = options( host, "0.2.0", 100000 );
			installing.m_install       = true;
			installing.m_client_folder = folder.c_str( );
			installing.m_package       = &windows_package;
			write_file( boot::update_folder( folder ) + "/result.txt", "0.2.0\napplied\n\n" );
			check_result_t result;
			if( !( check( data.path( ), installing, result ) && result.m_updated &&
			       result.m_state == update_state_t::current &&
			       UpdateCheck::about_line( result, true ) == "Updated to this version. It is the latest." ) )
				return false;

			return true;
		}

		// the boot's swap: the new files in, the player's own files in mods/ and viewsnaps/ kept, the old ones gone
		// with the backup, the outcome for the core.
		bool test_apply( ) {
			// an old client with 0.2.0 beside it, and routes of the player's own.
			TempFolder              client{ "update_apply" };
			const std::string       folder{ client.path( ) };
			std::vector< packed_t > staged = client_files( "0.2.0" );
			staged.push_back( { "viewsnaps/base/sp.json", "routes 0.2.0", false } );
			install_old( folder, staged );
			put_file( folder + "/viewsnaps/base/sp.json", "routes 0.1.0" );
			put_file( folder + "/viewsnaps/base/old.json", "gone in 0.2.0" );
			put_file( folder + "/viewsnaps/user/sp.json", "a player's routes" );

			std::string version, problem;

			// nothing marked staged yet; a development build never installs.
			if( !( boot::apply_update( folder, "0.1.0", "p2sr.exe", "p2sr_core.dll", version, problem ) ==
			           boot::apply_t::nothing &&
			       boot::mark_staged( folder, "0.2.0" ) &&
			       boot::apply_update( folder, "0.0.0-dev.5+abc", "p2sr.exe", "p2sr_core.dll", version, problem ) ==
			           boot::apply_t::nothing &&
			       boot::staged_version( folder, version ) ) )
				return false;

			if( !( boot::apply_update( folder, "0.1.0", "p2sr.exe", "p2sr_core.dll", version, problem ) ==
			           boot::apply_t::applied &&
			       version == "0.2.0" && read_text( folder + "/p2sr.exe" ) == "boot 0.2.0" &&
			       read_text( folder + "/p2sr_core.dll" ) == "core 0.2.0" &&
			       read_text( folder + "/ui/menu.rml" ) == "menu 0.2.0" && !exists( folder + "/ui/old.rml" ) &&
			       read_text( folder + "/mods/livesplit/mod.json" ) == "livesplit 0.2.0" &&
			       read_text( folder + "/mods/mine/mod.json" ) == "a player's mod" &&
			       read_text( folder + "/viewsnaps/base/sp.json" ) == "routes 0.2.0" &&
			       !exists( folder + "/viewsnaps/base/old.json" ) &&
			       read_text( folder + "/viewsnaps/user/sp.json" ) == "a player's routes" &&
			       read_text( folder + "/Uninstall.cmd" ) == "uninstall" && !exists( folder + "/Install.cmd" ) &&
			       !boot::staged_version( folder, version ) && !exists( boot::update_folder( folder ) + "/backup" ) &&
			       !exists( boot::update_folder( folder ) + "/applying.txt" ) ) )
				return false;

			boot::update_result_t last;
			if( !( boot::take_update_result( folder, last ) && last.m_version == "0.2.0" && last.m_applied &&
			       !boot::take_update_result( folder, last ) ) )
				return false;

			// staged again, but not newer than the client that now runs: dropped.
			for( const packed_t& file : client_files( "0.2.0" ) )
				put_file( boot::staged_folder( folder ) + "/" + file.m_path, file.m_data );

			if( !( boot::mark_staged( folder, "0.2.0" ) &&
			       boot::apply_update( folder, "0.2.0", "p2sr.exe", "p2sr_core.dll", version, problem ) ==
			           boot::apply_t::nothing &&
			       !boot::staged_version( folder, version ) ) )
				return false;

			if( !core_reports_update( folder ) )
				return false;

			return true;
		}

		// an update under a film that plays: the same film stays where it is, though its files are open, and another one
		// takes its place once they aren't.
		bool test_apply_film( ) {
			TempFolder              client{ "update_apply_film" };
			const std::string       folder{ client.path( ) };
			const std::string       film   = folder + "/splash/film.mp4";
			std::vector< packed_t > staged = client_files( "0.2.0" );
			staged.push_back( { "splash/film.mp4", "the film", false } );
			install_old( folder, staged );
			put_file( film, "the film" );

			std::string version, problem;
			{
				const std::ifstream playing{ std::filesystem::u8path( film ), std::ios::binary };
				if( !( playing && boot::keeps_film( folder ) && boot::mark_staged( folder, "0.2.0" ) &&
				       boot::apply_update( folder, "0.1.0", "p2sr.exe", "p2sr_core.dll", version, problem ) ==
				           boot::apply_t::applied &&
				       read_text( folder + "/p2sr.exe" ) == "boot 0.2.0" && read_text( film ) == "the film" ) )
					return false;
			}

			// the next version has another one.
			staged.back( ).m_data = "a new film";
			for( const packed_t& file : staged )
				put_file( boot::staged_folder( folder ) + "/" + file.m_path, file.m_data );

			return !boot::keeps_film( folder ) && boot::mark_staged( folder, "0.3.0" ) &&
			       boot::apply_update( folder, "0.2.0", "p2sr.exe", "p2sr_core.dll", version, problem ) ==
			           boot::apply_t::applied &&
			       read_text( film ) == "a new film";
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

			std::filesystem::remove( std::filesystem::u8path( folder + "/triggers" ), error );
			put_file( boot::update_folder( folder ) + "/applying.txt", "1 ui\n0 triggers/base\n" );
			swap_ui_in( folder, error );
			if( !( !error && read_text( folder + "/ui/menu.rml" ) == "menu 0.2.0" &&
			       boot::apply_update( folder, "0.2.0", "p2sr.exe", "p2sr_core.dll", version, problem ) ==
			           boot::apply_t::nothing &&
			       read_text( folder + "/ui/menu.rml" ) == "menu 0.1.0" &&
			       !exists( boot::update_folder( folder ) + "/applying.txt" ) &&
			       !exists( boot::update_folder( folder ) + "/backup" ) ) )
				return false;

			return true;
		}

		// the same cut-off swap at a start that does install: ui back, then the whole update in.
		bool rolls_back_then_applies( const std::string& folder, const std::vector< packed_t >& staged ) {
			std::string     version, problem;
			std::error_code error;

			for( const packed_t& file : staged )
				put_file( boot::staged_folder( folder ) + "/" + file.m_path, file.m_data );

			if( !boot::mark_staged( folder, "0.2.0" ) )
				return false;

			put_file( boot::update_folder( folder ) + "/applying.txt", "1 ui\n" );
			swap_ui_in( folder, error );
			if( !( !error &&
			       boot::apply_update( folder, "0.1.0", "p2sr.exe", "p2sr_core.dll", version, problem ) ==
			           boot::apply_t::applied &&
			       read_text( folder + "/ui/menu.rml" ) == "menu 0.2.0" &&
			       read_text( folder + "/p2sr.exe" ) == "boot 0.2.0" &&
			       read_text( folder + "/triggers/base/sp.json" ) == "triggers 0.2.0" &&
			       !exists( boot::update_folder( folder ) + "/applying.txt" ) ) )
				return false;

			return true;
		}

		// what an older client left in staging/ goes when an update is dropped, as before each download, and at a start
		// that installs one.
		bool test_old_staging( ) {
			TempFolder        client{ "update_old_staging" };
			const std::string folder{ client.path( ) };
			const std::string staging = boot::update_folder( folder ) + "/staging";
			put_file( staging + "/ui/menu.rml", "half of 0.1.5" );
			boot::discard_staged( folder );
			const bool dropped = !exists( staging );

			// and again, with a whole update beside it.
			install_old( folder, client_files( "0.2.0" ) );
			put_file( staging + "/ui/menu.rml", "half of 0.1.5" );

			std::string version, problem;
			const bool  installed = boot::mark_staged( folder, "0.2.0" ) &&
			                       boot::apply_update( folder, "0.1.0", "p2sr.exe", "p2sr_core.dll", version, problem ) ==
			                           boot::apply_t::applied;

			return dropped && installed && !exists( staging );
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
			if( !( boot::mark_staged( folder, "0.2.0" ) &&
			       boot::apply_update( folder, "0.1.0", "p2sr.exe", "p2sr_core.dll", version, problem ) ==
			           boot::apply_t::failed &&
			       !problem.empty( ) ) )
				return false;

			if( !( read_text( folder + "/p2sr.exe" ) == "boot 0.1.0" &&
			       read_text( folder + "/p2sr_core.dll" ) == "core 0.1.0" &&
			       read_text( folder + "/mods/livesplit/mod.json" ) == "livesplit 0.1.0" &&
			       read_text( folder + "/ui/menu.rml" ) == "menu 0.1.0" &&
			       read_text( folder + "/triggers" ) == "not a folder" && boot::staged_version( folder, version ) &&
			       version == "0.2.0" && read_text( boot::staged_folder( folder ) + "/p2sr.exe" ) == "boot 0.2.0" &&
			       read_text( boot::staged_folder( folder ) + "/mods/livesplit/mod.json" ) == "livesplit 0.2.0" &&
			       !exists( boot::update_folder( folder ) + "/applying.txt" ) ) )
				return false;

			boot::update_result_t last;
			if( !( boot::take_update_result( folder, last ) && last.m_version == "0.2.0" && !last.m_applied &&
			       !last.m_problem.empty( ) ) )
				return false;

			if( !next_start_rolls_back( folder ) )
				return false;

			if( !rolls_back_then_applies( folder, staged ) )
				return false;

			return true;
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
			if( !( write_file( folder.file( "update_check.json" ),
			                   R"({ "checked_at": 10, "reached": true, "latest": "0.2.0", "notified": "0.2.0" })" ) &&
			       write_file( folder.file( "update_releases.json" ), "[]" ) ) )
				return false;

			if( !( check( folder.path( ), options( releases, "0.1.0", 1000 ), result ) &&
			       result.m_state == update_state_t::newer && !result.m_notify &&
			       !exists( folder.file( "update_check.json" ) ) && !exists( folder.file( "update_releases.json" ) ) &&
			       exists( folder.file( "cache/update_check.json" ) ) &&
			       exists( folder.file( "cache/update_releases.json" ) ) ) )
				return false;

			// the next start finds nothing to move.
			if( !( check( folder.path( ), options( releases, "0.1.0", 1001 ), result ) && !result.m_notify &&
			       !exists( folder.file( "update_check.json" ) ) ) )
				return false;

			// a copy an older client wrote beside the cache is dropped, the cache kept.
			if( !( write_file( folder.file( "update_check.json" ), R"({ "notified": "" })" ) &&
			       check( folder.path( ), options( releases, "0.1.0", 1002 ), result ) && !result.m_notify &&
			       !exists( folder.file( "update_check.json" ) ) ) )
				return false;

			return true;
		}

		constexpr test_t tests[]{
		    { "update check old place", &test_old_place },
		    { "update packages", &test_packages },
		    { "update signatures and hosts", &test_signatures },
		    { "update staging", &test_staging },
		    { "update apply", &test_apply },
		    { "update apply under a film", &test_apply_film },
		    { "update old staging", &test_old_staging },
		    { "update rollback", &test_rollback },
		};
	}

	const add_tests_t add{ tests };
}
