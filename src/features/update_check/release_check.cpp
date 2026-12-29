#include "boot_update.h"
#include "config_file.h"
#include "files.h"
#include "http_body.h"
#include "json.h"
#include "sha256.h"
#include "shell.h"
#include "text.h"
#include "update_check.h"

#include <cstring>
#include <filesystem>

// the worker's half of the update check: GitHub's releases, the cached result in user data, and downloading and
// staging an update.
namespace p2sr::update_check {
	namespace {
		namespace fs = std::filesystem;

		// a list of releases is a few hundred KB, more with long notes.
		constexpr std::size_t max_releases{ 4 * 1024 * 1024 };
		constexpr std::size_t max_signature{ 4096 };
		constexpr std::size_t max_sums{ 64 * 1024 };

		constexpr const char* too_large{ "the answer is too large" };
		constexpr const char* no_version{ "the releases answer has no version" };
		constexpr const char* unwritable{ "the client's folder can't be written" };

		// -- the cache --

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
			std::error_code error;
			const fs::path  folder = fs::u8path( user_data ? user_data : "" ) / "cache";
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

				// moved already.
				if( !fs::exists( old_file, error ) )
					continue;

				// the copy in cache/ is the newer one.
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

			// when it asked, and whether it got an answer.
			cache.m_checked_at = json::integer( root, "checked_at" );
			cache.m_reached    = json::boolean( root, "reached" );

			// what it knows.
			cache.m_latest   = json::text( root, "latest" );
			cache.m_page     = json::text( root, "page" );
			cache.m_problem  = json::text( root, "problem" );
			cache.m_notified = json::text( root, "notified" );
			cache.m_etag     = json::text( root, "etag" );
		}

		bool write_cache( const std::string& path, const cache_t& cache ) {
			json::Writer out;

			// the members read_cache reads.
			out.begin_object( );
			out.member( "checked_at", cache.m_checked_at );
			out.member( "reached", cache.m_reached );
			out.member( "latest", cache.m_latest );
			out.member( "page", cache.m_page );
			out.member( "problem", cache.m_problem );
			out.member( "notified", cache.m_notified );
			out.member( "etag", cache.m_etag );
			out.end_object( );

			// a line's end, for whoever opens it.
			return write_file( path, out.str( ) + "\n" );
		}

		// -- downloading --

		// did the client ask the worker to stop?
		bool stop_asked( const check_options_t& options ) {
			return options.m_cancel && options.m_cancel->load( std::memory_order_relaxed );
		}

		// what a conditional GET sends and gets back.
		struct conditional_t {
			const char* m_if_none_match{ };
			bool        m_not_modified{ };
			std::string m_etag;
		};

		// why a request failed.
		std::string failure( const os::http_response_t& response ) {
			// GitHub answers 403 or 429 once a network used its 60 requests an hour.
			const std::string code = std::to_string( response.m_code );
			if( response.m_code == 403 || response.m_code == 429 )
				return "GitHub's request limit for this network is used up (http error " + code +
				       "); it asks again at the next start";

			const std::string name = os::http_status_name( response.m_status );

			return response.m_code ? name + " " + code : name;
		}

		// one GET into out, at most limit bytes; false with the reason. with a conditional, a "not modified" is
		// true with out empty.
		bool download( const check_options_t& options, const std::string& url, std::size_t limit, std::string& out,
		               std::string& problem, conditional_t* conditional = nullptr ) {
			http_body_t        received{ limit };
			os::http_request_t request{ };
			request.m_url           = url.c_str( );
			request.m_if_none_match = conditional ? conditional->m_if_none_match : nullptr;
			request.m_user_agent    = options.m_user_agent ? options.m_user_agent : "";
			request.m_timeout_ms    = http_timeout_ms;
			request.m_sink          = http_body_sink;
			request.m_sink_context  = &received;
			request.m_cancel        = options.m_cancel;

			// ask, or let a test answer.
			const os::http_response_t response = options.m_fetch ? options.m_fetch( options.m_fetch_context, request )
			                                                     : os::http_get( request );
			out                                = std::move( received.m_text );

			if( received.m_too_big ) {
				problem = too_large;
				return false;
			}

			// not modified: the caller still has the answer.
			if( conditional ) {
				conditional->m_not_modified = response.m_status == os::http_status_t::not_modified;
				conditional->m_etag         = response.m_etag;

				if( conditional->m_not_modified )
					return true;
			}

			if( response.m_status != os::http_status_t::ok ) {
				problem = failure( response );
				return false;
			}

			return true;
		}

		std::string releases_address( const check_options_t& options ) {
			return options.m_url ? options.m_url : releases_url;
		}

		// the releases into the cache; false with the reason when they didn't give one with a version.
		bool fetch_releases( const std::string& saved, const check_options_t& options, cache_t& cache,
		                     release_t& release ) {
			// asked with the last answer's ETag while that answer is still kept.
			std::string   body;
			std::string   kept;
			conditional_t conditional;

			if( !cache.m_etag.empty( ) && read_file( saved, kept ) && !kept.empty( ) )
				conditional.m_if_none_match = cache.m_etag.c_str( );

			const std::string url = releases_address( options );
			if( !download( options, url, max_releases, body, cache.m_problem, &conditional ) ) {
				if( cache.m_problem == too_large )
					cache.m_problem = "the releases answer is too large";

				return false;
			}

			// a new answer is kept for the next time; its ETag only counts with it.
			if( conditional.m_not_modified )
				body = std::move( kept );
			else
				cache.m_etag = write_file( saved, body ) ? conditional.m_etag : std::string{ };

			if( !parse_releases( body, options.m_prereleases, options.m_package, release ) ) {
				cache.m_problem = no_version;
				return false;
			}

			// what is known from now on.
			cache.m_latest  = release.m_version;
			cache.m_page    = release.m_page;
			cache.m_problem = { };

			return true;
		}

		// -- reading a release --

		// the addresses of the files an update needs. package may be null.
		void read_assets( const json::value_t& entry, const package_kind_t* package, release_t& release ) {
			const json::value_t* assets = json::member( entry, "assets" );
			if( !assets || assets->m_type != json::type_t::array )
				return;

			// this system's package, by its name.
			const std::string wanted = package ? package_name( *package, release.m_version ) : std::string{ };

			for( const json::value_t& asset : assets->m_items ) {
				const std::string name = json::text( asset, "name" );
				const std::string url  = json::text( asset, "browser_download_url" );

				// only the three files an update needs.
				if( !wanted.empty( ) && name == wanted )
					release.m_package_url = url;
				else if( name == sums_name )
					release.m_sums_url = url;
				else if( name == signature_name )
					release.m_signature_url = url;
			}
		}

		// one release from GitHub's list, whose tag is a version.
		release_t read_release( const json::value_t& entry, const std::string& tag, const package_kind_t* package ) {
			const bool prefixed = tag[ 0 ] == 'v' || tag[ 0 ] == 'V';

			release_t release;
			release.m_version    = prefixed ? tag.substr( 1 ) : tag;
			release.m_prerelease = json::boolean( entry, "prerelease" );

			// only a page the browser may open.
			const std::string link = json::text( entry, "html_url" );
			if( starts_with( link, "https://" ) && os::web_url( link.c_str( ) ) )
				release.m_page = link;

			read_assets( entry, package, release );

			return release;
		}

		// -- staging an update --

		// why a release can't install itself; empty when it can.
		std::string install_obstacle( const check_options_t& options, const release_t& release ) {
			if( !options.m_client_folder || !options.m_package )
				return "the client's folder isn't known";

			// the oldest releases have no signature: announced, never installed.
			if( release.m_signature_url.empty( ) )
				return "it isn't signed";

			if( release.m_package_url.empty( ) || release.m_sums_url.empty( ) )
				return "it has no package for this system";

			// all three come from the release itself.
			for( const std::string* url : { &release.m_package_url, &release.m_sums_url, &release.m_signature_url } ) {
				if( !asset_allowed( *url, options.m_test_origin ) )
					return "its files aren't on its release page";
			}

			return { };
		}

		// the release's package, once its signature and checksum hold; false with the reason.
		bool fetch_package( const check_options_t& options, const release_t& release, std::string& package,
		                    std::string& problem, bool& cancelled ) {
			// the checksums and their signature first: a package is only downloaded once the release key vouches
			// for its checksum.
			std::string signature;
			std::string sums;
			std::string reason;

			if( !download( options, release.m_signature_url, max_signature, signature, reason ) ||
			    !download( options, release.m_sums_url, max_sums, sums, reason ) ) {
				cancelled = stop_asked( options );
				problem   = "its checksums couldn't be downloaded (" + reason + ")";

				return false;
			}

			if( !sums_signed( sums, signature, options.m_test_key ) ) {
				problem = "its signature doesn't match";
				return false;
			}

			// the checksum the package must have.
			const std::string name = package_name( *options.m_package, release.m_version );
			std::string       expected;

			if( !find_sum( sums, name, expected ) ) {
				problem = "its checksums don't list " + name;
				return false;
			}

			// the package itself.
			if( !download( options, release.m_package_url, max_package, package, reason ) ) {
				cancelled = stop_asked( options );
				problem   = "the download failed (" + reason + ")";

				return false;
			}

			if( sha256_hex( package.data( ), package.size( ) ) != expected ) {
				problem = "the download doesn't match its checksum";
				return false;
			}

			return true;
		}

		// one file of the package into the folder it is unpacked in, the context.
		bool write_package_file( void* context, const package_file_t& file ) {
			const auto&    root   = *static_cast< const fs::path* >( context );
			const fs::path target = root / fs::u8path( file.m_path );

			// its folder first.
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

		// whether the folder holds this version of the client, with its boot binary and its core.
		bool whole_client( const fs::path& root, const package_kind_t& package, const std::string& expected ) {
			std::string version;
			read_file( ( root / "version.txt" ).u8string( ), version, 256 );

			std::error_code error;

			return trim( version ) == expected && fs::is_regular_file( root / package.m_boot, error ) &&
			       fs::is_regular_file( root / package.m_core, error );
		}

		// unpacks the package into staged/ and marks it last: the boot takes nothing without the mark, so it only ever
		// sees a whole package. false with the reason, and whatever it wrote still there.
		bool unpack_package( const check_options_t& options, const std::string& version, std::string package,
		                     std::string& problem ) {
			const std::string folder = options.m_client_folder;
			fs::path          root   = fs::u8path( boot::staged_folder( folder ) );
			std::error_code   error;

			// a folder of its own, without an earlier update's mark, which couldn't be deleted then.
			std::string marked;
			if( !fs::create_directories( root, error ) || boot::staged_version( folder, marked ) ) {
				problem = unwritable;
				return false;
			}

			// the package's files.
			const bool zip    = std::strcmp( options.m_package->m_extension, ".zip" ) == 0;
			const auto unpack = zip ? &read_zip : &read_tar_gz;
			if( !unpack( package, &write_package_file, &root, problem ) )
				return false;

			// the memory isn't needed any more.
			package = { };

			// is it what the release said?
			if( !whole_client( root, *options.m_package, version ) ) {
				problem = "the package isn't version " + version + " of the client";
				return false;
			}

			// hand it to the boot.
			if( !boot::mark_staged( folder, version, options.m_chosen ) ) {
				problem = unwritable;
				return false;
			}

			return true;
		}

		// -- the check's answer --

		// the boot's word on the update it installed at this start, or couldn't.
		void read_boot_result( const std::string& folder, const char* current, check_result_t& result ) {
			boot::update_result_t last;
			if( !boot::take_update_result( folder, last ) )
				return;

			result.m_updated = last.m_applied && last.m_version == current;

			if( !last.m_applied && last.m_version == result.m_latest )
				result.m_apply_problem = boot_problem( last );
		}

		// the version that installs at the next start; empty for none. one that isn't newer than this client goes.
		std::string waiting_version( const std::string& folder, const char* current ) {
			std::string staged;
			if( !boot::staged_version( folder, staged ) )
				return staged;

			if( newer_version( staged.c_str( ), current ) )
				return staged;

			boot::discard_staged( folder );

			return { };
		}
	}

	std::string boot_problem( const boot::update_result_t& last ) {
		return last.m_problem.empty( ) ? "the files couldn't be swapped" : last.m_problem;
	}

	bool parse_releases( const std::string& body, bool prereleases, const package_kind_t* package, release_t& out ) {
		out = { };

		json::value_t root;
		if( !json::parse( body.data( ), body.size( ), root ) || root.m_type != json::type_t::array )
			return false;

		// the newest of those that count.
		version_t newest;
		bool      found = false;

		for( const json::value_t& entry : root.m_items ) {
			const bool unwanted = json::boolean( entry, "prerelease" ) && !prereleases;

			// drafts never count.
			if( json::boolean( entry, "draft" ) || unwanted )
				continue;

			// tags that aren't versions don't count either.
			const std::string tag = json::text( entry, "tag_name" );
			version_t         parsed;
			if( !parse_version( tag.c_str( ), parsed ) )
				continue;

			// only a newer one takes its place.
			if( found && compare_versions( parsed, newest ) <= 0 )
				continue;

			found  = true;
			newest = parsed;
			out    = read_release( entry, tag, package );
		}

		return found;
	}

	choices_t read_choices( const std::string& settings ) {
		choices_t      choices;
		ini_document_t document{ };
		if( parse_ini( settings, settings_file_version, false, document ) == ini_parse_t::unusable )
			return choices;

		for( const ini_line_t& line : document.m_lines ) {
			double     value{ };
			const bool toggle = parse_config_number( setting_type_t::toggle, line.m_value, value );
			const bool on     = value != 0.0;

			// the rows, and then the test's.
			if( toggle && line.m_name == UpdateCheck::setting_name )
				choices.m_check = on;
			else if( toggle && line.m_name == UpdateCheck::prereleases_setting )
				choices.m_prereleases = on;
			else if( toggle && line.m_name == UpdateCheck::install_setting )
				choices.m_install = on;
			else if( line.m_name == UpdateCheck::test_url_setting )
				choices.m_test_url = line.m_value;
			else if( line.m_name == UpdateCheck::test_key_setting )
				choices.m_test_key = line.m_value;
		}

		return choices;
	}

	bool newest_release( const char* user_data, const check_options_t& options, release_t& release,
	                     std::string& problem ) {
		const std::string path = cache_file( user_data, cache_name );
		cache_t           cache;
		read_cache( path, cache );

		if( !fetch_releases( cache_file( user_data, releases_name ), options, cache, release ) ) {
			problem = cache.m_problem;
			return false;
		}

		// one that can't be written is the check's to report.
		write_cache( path, cache );
		return true;
	}

	bool stage_release( const check_options_t& options, const release_t& release, std::string& problem,
	                    bool& cancelled ) {
		cancelled = false;
		problem   = install_obstacle( options, release );
		if( !problem.empty( ) )
			return false;

		// the package, checked.
		std::string package;
		if( !fetch_package( options, release, package, problem, cancelled ) )
			return false;

		// what an earlier update left goes first.
		const std::string folder = options.m_client_folder;
		boot::discard_staged( folder );

		if( !unpack_package( options, release.m_version, std::move( package ), problem ) ) {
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

		// ask for the releases.
		std::string body;
		if( !download( options, releases_address( options ), max_releases, body, problem ) )
			return false;

		// and pick the two.
		if( !parse_offers( body, options.m_package, out ) ) {
			problem = no_version;
			return false;
		}

		return true;
	}

	// -- a start's check --

	namespace {
		// what the last answer says of the version that runs.
		void show_answer( const cache_t& cache, bool newer, check_result_t& result ) {
			if( newer )
				result.m_state = update_state_t::newer;
			else
				result.m_state = cache.m_reached ? update_state_t::current : update_state_t::unreachable;

			result.m_latest  = cache.m_latest;
			result.m_page    = cache.m_page;
			result.m_problem = cache.m_reached ? std::string{ } : cache.m_problem;
		}

		// a newer version installs itself: it is staged already, or it is downloaded now (release, null when this start
		// has no answer). false when the game closed mid-download.
		bool install_newer( const check_options_t& options, const release_t* release, bool staged,
		                    check_result_t& result ) {
			if( staged ) {
				result.m_state = update_state_t::staged;
				return true;
			}

			bool cancelled = false;
			if( release && stage_release( options, *release, result.m_install_problem, cancelled ) ) {
				result.m_state      = update_state_t::staged;
				result.m_staged_now = true;
				return true;
			}

			if( cancelled )
				result.m_install_problem.clear( );

			return !cancelled;
		}
	}

	bool check( const char* user_data, const check_options_t& options, check_result_t& result ) {
		result = { };

		if( dev_build( options.m_current ) )
			return true;

		// what the last check knew.
		move_old_files( user_data );

		const std::string path = cache_file( user_data, cache_name );
		cache_t           cache;
		read_cache( path, cache );

		// every start asks (the maintainer's call); a failed request keeps the last answer known.
		const std::int64_t checked_at = cache.m_checked_at;
		release_t          release;
		bool               fetched = false;

		if( !stop_asked( options ) ) {
			fetched = fetch_releases( cache_file( user_data, releases_name ), options, cache, release );

			// the game closed while it asked: that is no failure to remember, the next start asks again.
			if( !fetched && stop_asked( options ) )
				return true;

			cache.m_reached    = fetched;
			cache.m_checked_at = options.m_now;
			result.m_checked   = true;
		}

		const bool newer = newer_version( cache.m_latest.c_str( ), options.m_current );
		show_answer( cache, newer, result );

		// what the boot did at this start, and what is staged for the next.
		const std::string folder = options.m_client_folder ? options.m_client_folder : "";
		std::string       staged;

		if( !folder.empty( ) ) {
			read_boot_result( folder, options.m_current, result );
			staged = waiting_version( folder, options.m_current );
		}

		// a newer one installs itself, when it may. the game closed mid-download: the next start tries again.
		const bool may_install = options.m_install && !folder.empty( ) && options.m_package;
		if( newer && may_install ) {
			const bool waits = staged == cache.m_latest;

			if( !install_newer( options, fetched ? &release : nullptr, waits, result ) )
				cache.m_checked_at = checked_at;
		}

		result.m_checked_at = cache.m_checked_at;

		// one toast for each version.
		const bool announced = cache.m_notified == cache.m_latest;
		result.m_notify      = newer && !announced && result.m_state != update_state_t::staged;

		if( result.m_notify || result.m_staged_now )
			cache.m_notified = cache.m_latest;

		// nothing new to remember.
		if( !result.m_checked && !result.m_notify && !result.m_staged_now )
			return true;

		return write_cache( path, cache );
	}
}
