#include "boot_update.h"
#include "files.h"
#include "http_body.h"
#include "json.h"
#include "sha256.h"
#include "shell.h"
#include "text.h"
#include "update_check.h"

#include <cstring>
#include <filesystem>

// the worker's half of the update check: GitHub's releases, the cached
// result in user data, and downloading and staging an update.
namespace p2sr::update_check {
	namespace {
		namespace fs = std::filesystem;

		// connecting, and the longest stall of the transfer.
		constexpr std::uint32_t request_timeout_ms{ 15000 };

		// a list of releases is a few hundred KB, more with long notes.
		constexpr std::size_t max_body{ 4 * 1024 * 1024 };

		struct cache_t {
			std::int64_t m_checked_at{ };
			bool         m_reached{ };
			std::string  m_latest;
			std::string  m_page;
			std::string  m_problem;
			std::string  m_notified;  // the version the toast was shown for
			std::string  m_etag;      // the releases answer's ETag, kept in releases_name
		};

		constexpr const char* cache_name{ "update_check.json" };

		// the last releases answer, asked for again with its ETag: GitHub's
		// "not modified" doesn't count against its 60 requests an hour.
		constexpr const char* releases_name{ "update_releases.json" };

		// <user data>/cache/<name>; the folder is made on the way.
		std::string cache_file( const char* user_data, const char* name ) {
			const fs::path  folder = fs::u8path( user_data ? user_data : "" ) / "cache";
			std::error_code error;
			fs::create_directories( folder, error );

			return ( folder / name ).u8string( );
		}

		// once: the files the folder's root held before cache/ move there; a
		// copy left beside a newer one in cache/ goes.
		void move_old_files( const char* user_data ) {
			for( const char* name : { cache_name, releases_name } ) {
				const fs::path  old_file = fs::u8path( user_data ? user_data : "" ) / name;
				const fs::path  new_file = fs::u8path( cache_file( user_data, name ) );
				std::error_code error;

				if( !fs::exists( old_file, error ) )
					continue;

				if( fs::exists( new_file, error ) )
					fs::remove( old_file, error );
				else
					fs::rename( old_file, new_file, error );
			}
		}

		void read_cache( const std::string& path, cache_t& cache ) {
			std::string   text;
			json::value_t root;

			if( !read_file( path, text ) || !json::parse( text.data( ), text.size( ), root ) )
				return;

			cache.m_checked_at = json::integer( root, "checked_at" );
			cache.m_reached    = json::boolean( root, "reached" );
			cache.m_latest     = json::text( root, "latest" );
			cache.m_page       = json::text( root, "page" );
			cache.m_problem    = json::text( root, "problem" );
			cache.m_notified   = json::text( root, "notified" );
			cache.m_etag       = json::text( root, "etag" );
		}

		bool write_cache( const std::string& path, const cache_t& cache ) {
			json::writer_t out;
			out.begin_object( );
			out.member( "checked_at", cache.m_checked_at );
			out.member( "reached", cache.m_reached );
			out.member( "latest", cache.m_latest );
			out.member( "page", cache.m_page );
			out.member( "problem", cache.m_problem );
			out.member( "notified", cache.m_notified );
			out.member( "etag", cache.m_etag );
			out.end_object( );

			return write_file( path, out.str( ) + "\n" );
		}

		// what a conditional GET sends and gets back.
		struct conditional_t {
			const char* m_if_none_match{ };
			bool        m_not_modified{ };
			std::string m_etag;
		};

		// one GET into out, at most limit bytes; false with the reason. with
		// a conditional, a "not modified" is true with out empty.
		bool download( const check_options_t& options, const std::string& url, std::size_t limit, std::string& out,
		               std::string& problem, conditional_t* conditional = nullptr ) {
			http_body_t        received{ limit };
			os::http_request_t request{ };
			request.m_url           = url.c_str( );
			request.m_if_none_match = conditional ? conditional->m_if_none_match : nullptr;
			request.m_user_agent    = options.m_user_agent ? options.m_user_agent : "";
			request.m_timeout_ms    = request_timeout_ms;
			request.m_sink          = http_body_sink;
			request.m_sink_context  = &received;
			request.m_cancel        = options.m_cancel;

			const os::http_response_t response = options.m_fetch ? options.m_fetch( options.m_fetch_context, request )
			                                                     : os::http_get( request );
			out                                = std::move( received.m_text );

			if( received.m_too_big ) {
				problem = "the answer is too large";
				return false;
			}

			if( conditional ) {
				conditional->m_not_modified = response.m_status == os::http_status_t::not_modified;
				conditional->m_etag         = response.m_etag;

				if( conditional->m_not_modified )
					return true;
			}

			if( response.m_status != os::http_status_t::ok ) {
				// GitHub answers 403 or 429 once a network used its 60 requests an hour.
				if( response.m_code == 403 || response.m_code == 429 )
					problem = "GitHub's request limit for this network is used up (http error " +
					          std::to_string( response.m_code ) + "); it asks again at the next start";
				else
					problem = std::string{ os::http_status_name( response.m_status ) } +
					          ( response.m_code ? " " + std::to_string( response.m_code ) : std::string{ } );

				return false;
			}

			return true;
		}

		// the releases into the cache; false with the reason when they
		// didn't give one with a version.
		bool fetch_releases( const std::string& saved, const check_options_t& options, cache_t& cache,
		                     release_t& release ) {
			// asked with the last answer's ETag while that answer is still kept.
			std::string   body;
			std::string   kept;
			conditional_t conditional;

			if( !cache.m_etag.empty( ) && read_file( saved, kept ) && !kept.empty( ) )
				conditional.m_if_none_match = cache.m_etag.c_str( );

			if( !download( options, options.m_url ? options.m_url : releases_url, max_body, body, cache.m_problem,
			               &conditional ) ) {
				if( cache.m_problem == "the answer is too large" )
					cache.m_problem = "the releases answer is too large";

				return false;
			}

			if( conditional.m_not_modified ) {
				body = std::move( kept );
			}
			else {
				cache.m_etag = write_file( saved, body ) ? conditional.m_etag : std::string{ };
			}

			if( !parse_releases( body, options.m_prereleases, options.m_package, release ) ) {
				cache.m_problem = "the releases answer has no version";
				return false;
			}

			cache.m_latest  = release.m_version;
			cache.m_page    = release.m_page;
			cache.m_problem = { };

			return true;
		}

		// what stage_release's unpacking writes into.
		struct unpack_t {
			std::filesystem::path m_root;
		};

		bool write_package_file( void* context, const package_file_t& file ) {
			const auto&     unpack = *static_cast< unpack_t* >( context );
			const fs::path  target = unpack.m_root / fs::u8path( file.m_path );
			std::error_code error;
			fs::create_directories( target.parent_path( ), error );

			if( !write_file( target.u8string( ), file.m_data ) )
				return false;

			// the boot binary and install.sh stay executable on Linux.
			if( file.m_executable )
				fs::permissions( target, fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec,
				                 fs::perm_options::add, error );

			return !error;
		}
	}

	bool parse_releases( const std::string& body, bool prereleases, const package_kind_t* package, release_t& out ) {
		out = { };
		json::value_t root;

		if( !json::parse( body.data( ), body.size( ), root ) || root.m_type != json::type_t::array )
			return false;

		version_t newest;
		bool      found = false;

		for( const json::value_t& entry : root.m_items ) {
			const bool prerelease = json::boolean( entry, "prerelease" );
			if( json::boolean( entry, "draft" ) || ( prerelease && !prereleases ) )
				continue;

			const std::string tag = json::text( entry, "tag_name" );
			version_t         parsed;

			if( !parse_version( tag.c_str( ), parsed ) || ( found && compare_versions( parsed, newest ) <= 0 ) )
				continue;

			found            = true;
			newest           = parsed;
			out              = { };
			out.m_version    = tag[ 0 ] == 'v' || tag[ 0 ] == 'V' ? tag.substr( 1 ) : tag;
			out.m_prerelease = prerelease;

			const std::string link = json::text( entry, "html_url" );
			if( std::strncmp( link.c_str( ), "https://", 8 ) == 0 && os::web_url( link.c_str( ) ) )
				out.m_page = link;

			const json::value_t* assets = json::member( entry, "assets" );
			const std::string    wanted = package ? package_name( *package, out.m_version ) : std::string{ };

			for( std::size_t index = 0;
			     assets && assets->m_type == json::type_t::array && index < assets->m_items.size( ); ++index ) {
				const json::value_t& asset = assets->m_items[ index ];
				const std::string    name  = json::text( asset, "name" );
				const std::string    url   = json::text( asset, "browser_download_url" );

				if( !wanted.empty( ) && name == wanted )
					out.m_package_url = url;
				else if( name == sums_name )
					out.m_sums_url = url;
				else if( name == signature_name )
					out.m_signature_url = url;
			}
		}

		return found;
	}

	bool stage_release( const check_options_t& options, const release_t& release, std::string& problem,
	                    bool& cancelled ) {
		problem.clear( );
		cancelled = false;

		if( !options.m_client_folder || !options.m_package ) {
			problem = "the client's folder isn't known";
			return false;
		}

		// the oldest releases have no signature: announced, never installed.
		if( release.m_signature_url.empty( ) ) {
			problem = "it isn't signed";
			return false;
		}

		if( release.m_package_url.empty( ) || release.m_sums_url.empty( ) ) {
			problem = "it has no package for this system";
			return false;
		}

		for( const std::string* url : { &release.m_package_url, &release.m_sums_url, &release.m_signature_url } ) {
			if( !asset_allowed( *url, options.m_test_origin ) ) {
				problem = "its files aren't on its release page";
				return false;
			}
		}

		// the checksums and their signature first: a package is only
		// downloaded once the release key vouches for its checksum.
		std::string signature, sums, package, reason;
		const auto  stopped = [ &options ] {
            return options.m_cancel && options.m_cancel->load( std::memory_order_relaxed );
		};

		if( !download( options, release.m_signature_url, 4096, signature, reason ) ||
		    !download( options, release.m_sums_url, 64 * 1024, sums, reason ) ) {
			cancelled = stopped( );
			problem   = "its checksums couldn't be downloaded (" + reason + ")";

			return false;
		}

		if( !sums_signed( sums, signature, options.m_test_key ) ) {
			problem = "its signature doesn't match";
			return false;
		}

		const std::string name = package_name( *options.m_package, release.m_version );
		std::string       expected;

		if( !find_sum( sums, name, expected ) ) {
			problem = "its checksums don't list " + name;
			return false;
		}

		if( !download( options, release.m_package_url, max_package, package, reason ) ) {
			cancelled = stopped( );
			problem   = "the download failed (" + reason + ")";

			return false;
		}

		if( sha256_hex( package.data( ), package.size( ) ) != expected ) {
			problem = "the download doesn't match its checksum";
			return false;
		}

		// unpacked into staging/, then renamed to staged/ and marked: the
		// boot only ever sees a whole package.
		const std::string folder = options.m_client_folder;
		boot::discard_staged( folder );
		unpack_t        unpack{ fs::u8path( boot::staging_folder( folder ) ) };
		std::error_code error;

		if( !fs::create_directories( unpack.m_root, error ) ) {
			problem = "the client's folder can't be written";
			return false;
		}

		const bool zip = std::strcmp( options.m_package->m_extension, ".zip" ) == 0;
		if( !( zip ? read_zip( package, &write_package_file, &unpack, problem )
		           : read_tar_gz( package, &write_package_file, &unpack, problem ) ) ) {
			boot::discard_staged( folder );
			return false;
		}

		package = { };

		std::string version;
		read_file( ( unpack.m_root / "version.txt" ).u8string( ), version, 256 );

		if( trim( version ) != release.m_version ||
		    !fs::is_regular_file( unpack.m_root / options.m_package->m_boot, error ) ||
		    !fs::is_regular_file( unpack.m_root / options.m_package->m_core, error ) ) {
			problem = "the package isn't version " + release.m_version + " of the client";
			boot::discard_staged( folder );

			return false;
		}

		fs::rename( unpack.m_root, fs::u8path( boot::staged_folder( folder ) ), error );

		if( error || !boot::mark_staged( folder, release.m_version, options.m_chosen ) ) {
			problem = "the client's folder can't be written";
			boot::discard_staged( folder );

			return false;
		}

		return true;
	}

	bool parse_offers( const std::string& body, const package_kind_t* package, offers_t& out ) {
		out                  = { };
		out.m_has_release    = parse_releases( body, false, package, out.m_release );
		out.m_has_prerelease = parse_releases( body, true, package, out.m_prerelease );

		return out.m_has_prerelease;
	}

	const release_t* offer( const offers_t& offers, bool prereleases ) noexcept {
		if( prereleases )
			return offers.m_has_prerelease ? &offers.m_prerelease : nullptr;

		return offers.m_has_release ? &offers.m_release : nullptr;
	}

	bool read_offers( const check_options_t& options, offers_t& out, std::string& problem ) {
		out = { };
		problem.clear( );
		std::string body;

		if( !download( options, options.m_url ? options.m_url : releases_url, max_body, body, problem ) )
			return false;

		if( !parse_offers( body, options.m_package, out ) ) {
			problem = "the releases answer has no version";
			return false;
		}

		return true;
	}

	bool check( const char* user_data, const check_options_t& options, check_result_t& result ) {
		result = { };
		version_t current;

		if( is_dev_build( options.m_current ) || !parse_version( options.m_current, current ) )
			return true;

		move_old_files( user_data );
		const std::string path = cache_file( user_data, cache_name );
		cache_t           cache;
		read_cache( path, cache );

		// every start asks (the maintainer's call); a failed request keeps the
		// last answer known.
		const std::int64_t checked_at = cache.m_checked_at;
		release_t          release;
		bool               fetched = false;

		if( !( options.m_cancel && options.m_cancel->load( std::memory_order_relaxed ) ) ) {
			fetched            = fetch_releases( cache_file( user_data, releases_name ), options, cache, release );
			cache.m_reached    = fetched;
			cache.m_checked_at = options.m_now;
			result.m_checked   = true;
		}

		version_t  latest;
		const bool newer = parse_version( cache.m_latest.c_str( ), latest ) && compare_versions( latest, current ) > 0;
		result.m_state   = newer             ? update_state_t::newer
		                   : cache.m_reached ? update_state_t::current
		                                     : update_state_t::unreachable;
		result.m_latest  = cache.m_latest;
		result.m_page    = cache.m_page;
		result.m_problem = cache.m_reached ? std::string{ } : cache.m_problem;

		// the boot's word on the update it installed at this start, or
		// couldn't, and what is staged for the next.
		const std::string folder = options.m_client_folder ? options.m_client_folder : "";
		std::string       staged;

		if( !folder.empty( ) ) {
			boot::update_result_t last;

			if( boot::take_update_result( folder, last ) ) {
				result.m_updated = last.m_applied && last.m_version == options.m_current;

				if( !last.m_applied && last.m_version == cache.m_latest )
					result.m_apply_problem = last.m_problem.empty( ) ? std::string{ "the files couldn't be swapped" }
					                                                 : last.m_problem;
			}

			if( boot::staged_version( folder, staged ) && !newer_version( staged.c_str( ), options.m_current ) ) {
				boot::discard_staged( folder );
				staged.clear( );
			}
		}

		if( newer && options.m_install && !folder.empty( ) && options.m_package ) {
			bool cancelled = false;

			if( staged == cache.m_latest ) {
				result.m_state = update_state_t::staged;
			}
			else if( fetched && stage_release( options, release, result.m_install_problem, cancelled ) ) {
				result.m_state      = update_state_t::staged;
				result.m_staged_now = true;
			}
			else if( cancelled ) {
				// the game closed mid-download: the next start tries again.
				cache.m_checked_at = checked_at;
				result.m_install_problem.clear( );
			}
		}

		result.m_checked_at = cache.m_checked_at;
		result.m_notify     = newer && cache.m_notified != cache.m_latest && result.m_state != update_state_t::staged;
		if( result.m_notify || result.m_staged_now )
			cache.m_notified = cache.m_latest;

		if( !result.m_checked && !result.m_notify && !result.m_staged_now )
			return true;

		return write_cache( path, cache );
	}
}
