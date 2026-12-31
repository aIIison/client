#include "boot_update.h"
#include "demos/demo_signature.h"
#include "events.h"
#include "files.h"
#include "leaderboard.h"
#include "settings/about_rows.h"
#include "settings/settings_screen.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ui.h"
#include "update_check/semver.h"
#include "update_check/update_check.h"
#include "update_test_support.h"

#include <chrono>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

// the update check and automatic updates against a fake releases API and asset host: versions, the once-a-day rule,
// the cached answer offline, the client's side on the leaderboard's worker, and download, checks, staging and swap.
namespace p2sr::tests {
	namespace {
		using update_check::check;
		using update_check::check_result_t;
		using update_check::check_setting;
		using update_check::choices_t;
		using update_check::compare_versions;
		using update_check::dev_build;
		using update_check::dev_install_t;
		using update_check::linux_package;
		using update_check::newest_release;
		using update_check::offer;
		using update_check::offers_t;
		using update_check::package_for;
		using update_check::parse_offers;
		using update_check::parse_releases;
		using update_check::parse_version;
		using update_check::prereleases_setting;
		using update_check::read_choices;
		using update_check::read_offers;
		using update_check::release_t;
		using update_check::stage_release;
		using update_check::test_key_setting;
		using update_check::test_url_setting;
		using update_check::update_state_t;
		using update_check::UpdateCheck;
		using update_check::version_t;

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
			const char* ladder[]{ "1.0.0-alpha", "1.0.0-alpha.1", "1.0.0-alpha.beta", "1.0.0-beta",
			                      "1.0.0-beta.2", "1.0.0-beta.11", "1.0.0-rc.1", "1.0.0" };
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
			const std::string base = "https://github.com/aIIison/client/releases/download/v0.2.0/";
			const std::string assets =
			    R"([ { "tag_name": "v0.2.0", "html_url": "https://github.com/aIIison/client/releases/tag/v0.2.0", "assets": [ { "name": "p2sr-client-0.2.0-linux-x86.tar.gz", "browser_download_url": ")" +
			    base +
			    R"(p2sr-client-0.2.0-linux-x86.tar.gz" }, { "name": "p2sr-client-0.2.0-win32.zip", "browser_download_url": ")" +
			    base + R"(p2sr-client-0.2.0-win32.zip" }, { "name": "SHA256SUMS.txt", "browser_download_url": ")" +
			    base + R"(SHA256SUMS.txt" }, { "name": "SHA256SUMS.txt.sig", "browser_download_url": ")" + base +
			    R"(SHA256SUMS.txt.sig" } ] } ])";
			if( !( parse_releases( assets, true, &windows_package, release ) &&
			       release.m_package_url == base + "p2sr-client-0.2.0-win32.zip" &&
			       release.m_sums_url == base + "SHA256SUMS.txt" &&
			       release.m_signature_url == base + "SHA256SUMS.txt.sig" ) )
				return false;

			if( !( parse_releases( assets, true, &linux_package, release ) &&
			       release.m_package_url == base + "p2sr-client-0.2.0-linux-x86.tar.gz" ) )
				return false;

			if( !( &package_for( "C:/x/p2sr_core.dll" ) == &windows_package &&
			       &package_for( "/x/p2sr_core.so" ) == &linux_package &&
			       package_name( windows_package, "0.2.0" ) == "p2sr-client-0.2.0-win32.zip" ) )
				return false;

			return true;
		}

		// the newest by semver among the releases that aren't drafts,
		// pre-releases only when they count; the assets an update needs.
		bool test_parse_releases( ) {
			// a list with a draft, pre-releases and a tag that is no version.
			const std::string list = "[ " + release_entry( "v0.2.0-rc.1", true ) + ", " +
			                         release_entry( "v0.3.0", false, true ) + ", " + release_entry( "v0.1.0" ) + ", " +
			                         release_entry( "v0.1.0-beta.1", true ) + ", " + release_entry( "nightly" ) + " ]";
			release_t release;
			if( !( parse_releases( list, true, nullptr, release ) && release.m_version == "0.2.0-rc.1" &&
			       release.m_prerelease &&
			       release.m_page == "https://github.com/aIIison/client/releases/tag/v0.2.0-rc.1" ) )
				return false;

			if( !( parse_releases( list, false, nullptr, release ) && release.m_version == "0.1.0" &&
			       !release.m_prerelease ) )
				return false;

			// only pre-releases, with pre-releases off: none.
			if( !( !parse_releases( "[ " + release_entry( "v0.1.0-beta.1", true ) + " ]", false, nullptr, release ) &&
			       parse_releases( "[ " + release_entry( "v0.1.0-beta.1", true ) + " ]", true, nullptr, release ) &&
			       release.m_version == "0.1.0-beta.1" ) )
				return false;

			// a page that isn't https is no button; an object, not a list, or no versions is no release.
			if( !( parse_releases( R"([ { "tag_name": "0.3.1", "html_url": "http://example.com/x" } ])", true, nullptr,
			                       release ) &&
			       release.m_version == "0.3.1" && release.m_page.empty( ) &&
			       !parse_releases( release_entry( "v0.3.1" ), true, nullptr, release ) &&
			       !parse_releases( R"({ "message": "Not Found" })", true, nullptr, release ) &&
			       !parse_releases( "not json", true, nullptr, release ) &&
			       !parse_releases( "[ ]", true, nullptr, release ) ) )
				return false;

			if( !parses_assets( release ) )
				return false;

			return true;
		}

		// every start asks, whatever the clock says; the toast's version is
		// remembered so it shows once.
		bool test_every_start( ) {
			// a releases endpoint with one newer release.
			TempFolder      folder{ "update_check_daily" };
			fake_releases_t releases;
			releases.m_body = release_body( "v0.2.0" );
			check_result_t result;

			if( !( check( folder.path( ), options( releases, "0.1.0", 100000 ), result ) && result.m_checked &&
			       result.m_state == update_state_t::newer && result.m_notify && result.m_latest == "0.2.0" &&
			       result.m_page == "https://github.com/aIIison/client/releases/tag/v0.2.0" &&
			       releases.m_requests == 1 && releases.m_urls[ 0 ] == releases_url &&
			       releases.m_agents[ 0 ] == "P2SR-Client/test" ) )
				return false;

			// the next start, a second later: asks again, the same answer, and no second toast.
			if( !( check( folder.path( ), options( releases, "0.1.0", 100001 ), result ) && result.m_checked &&
			       result.m_state == update_state_t::newer && !result.m_notify && result.m_latest == "0.2.0" &&
			       releases.m_requests == 2 ) )
				return false;

			// a still newer release toasts again.
			releases.m_body = release_body( "v0.3.0-rc.1" );

			if( !( check( folder.path( ), options( releases, "0.1.0", 100002 ), result ) && result.m_checked &&
			       result.m_notify && result.m_latest == "0.3.0-rc.1" && releases.m_requests == 3 ) )
				return false;

			// a clock set back asks too.
			if( !( check( folder.path( ), options( releases, "0.1.0", 50 ), result ) && result.m_checked &&
			       !result.m_notify && releases.m_requests == 4 ) )
				return false;

			// the client updated: the same release is now current.
			if( !( check( folder.path( ), options( releases, "0.3.0-rc.1", 51 ), result ) &&
			       result.m_state == update_state_t::current && !result.m_notify && releases.m_requests == 5 ) )
				return false;

			return true;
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

			if( !( check( folder.path( ), options( releases, "0.1.0", 1000 ), result ) &&
			       result.m_state == update_state_t::newer && result.m_latest == "0.2.0" &&
			       releases.m_not_modified == 0 ) )
				return false;

			if( !( check( folder.path( ), options( releases, "0.1.0", 1001 ), result ) && result.m_checked &&
			       result.m_state == update_state_t::newer && result.m_latest == "0.2.0" && !result.m_notify &&
			       releases.m_not_modified == 1 && releases.m_requests == 2 ) )
				return false;

			// a new release: a new ETag and the new answer.
			releases.m_body = release_body( "v0.3.0" );
			releases.m_etag = "\"two\"";
			if( !( check( folder.path( ), options( releases, "0.1.0", 1002 ), result ) &&
			       result.m_latest == "0.3.0" && result.m_notify && releases.m_not_modified == 1 ) )
				return false;

			// the kept answer gone: asked without the ETag.
			std::filesystem::remove( std::filesystem::u8path( folder.file( "cache/update_releases.json" ) ) );
			if( !( check( folder.path( ), options( releases, "0.1.0", 1003 ), result ) &&
			       result.m_latest == "0.3.0" && releases.m_not_modified == 1 && releases.m_requests == 4 ) )
				return false;

			// GitHub's request limit: the last answer stays, the reason says why.
			releases.m_code = 403;
			if( !( check( folder.path( ), options( releases, "0.1.0", 1004 ), result ) &&
			       result.m_state == update_state_t::newer && result.m_latest == "0.3.0" &&
			       result.m_problem.find( "request limit" ) != std::string::npos ) )
				return false;

			return true;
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
			if( !( check( folder.path( ), options( releases, "0.1.0", 1000 ), result ) && result.m_checked &&
			       result.m_state == update_state_t::unreachable && !result.m_notify && result.m_latest.empty( ) &&
			       result.m_problem == "http error 404" && releases.m_requests == 1 ) )
				return false;

			if( !( check( folder.path( ), options( releases, "0.1.0", 2000 ), result ) && result.m_checked &&
			       result.m_state == update_state_t::unreachable && result.m_problem == "http error 404" &&
			       releases.m_requests == 2 ) )
				return false;

			// reached once, then offline: the cached newer release stays, its toast doesn't repeat.
			releases.m_code = 0;
			releases.m_body = release_body( "v0.2.0" );
			if( !( check( folder.path( ), options( releases, "0.1.0", 3000 ), result ) &&
			       result.m_state == update_state_t::newer && result.m_notify ) )
				return false;

			releases.m_offline = true;

			if( !( check( folder.path( ), options( releases, "0.1.0", 4000 ), result ) && result.m_checked &&
			       result.m_state == update_state_t::newer && !result.m_notify && result.m_latest == "0.2.0" &&
			       !result.m_page.empty( ) && result.m_problem == "network error" ) )
				return false;

			// a development build never asks, whatever the cache says.
			const std::size_t asked = releases.m_requests;
			if( !( check( folder.path( ), options( releases, "0.0.0-dev", 5000 ), result ) &&
			       result.m_state == update_state_t::dev && !result.m_checked && releases.m_requests == asked ) )
				return false;

			// a damaged cache is a first check.
			write_file( folder.file( "cache/update_check.json" ), "{ broken" );
			releases.m_offline = false;

			if( !( check( folder.path( ), options( releases, "0.1.0", 6000 ), result ) && result.m_checked &&
			       result.m_notify ) )
				return false;

			return true;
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
		                            Config& config, const settings::AboutRows& about ) {
			// the setting off: no request, the About line says so.
			config.set_toggle( config.find( check_setting ), false );
			const std::size_t asked = releases.m_requests;
			UpdateCheck       off;
			bool              passed = off.install( sources ) && off.done( ) && !off.enabled( ) &&
			              std::strcmp( about.update( ), "Update check is off." ) == 0 && about.release_page( )[ 0 ] == '\0';
			off.remove( );

			// a development build: no request, no listener.
			config.set_toggle( config.find( check_setting ), true );
			sources.m_version = "0.0.0-dev";
			UpdateCheck dev;
			passed = passed && dev.install( sources ) && dev.done( ) && events.listener_count( event_t::frame ) == 0 &&
			         std::strcmp( about.update( ), "A development build doesn't check for updates." ) == 0;
			std::this_thread::sleep_for( std::chrono::milliseconds{ 50 } );
			passed = passed && releases.m_requests == asked && asked == 1;

			dev.remove( );
			return passed;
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
			test_url.m_name        = test_url_setting;
			test_url.m_owner       = "client";
			test_url.m_section     = "Updates";
			test_url.m_label       = "Releases address";
			test_url.m_description = "A test's stub.";
			test_url.m_type        = setting_type_t::text;
			UpdateCheck stubbed;
			bool        passed = releases.m_urls[ 0 ] == releases_url &&
			              config.set_text( config.add( test_url ), "http://127.0.0.1:1/releases" ) &&
			              stubbed.install( sources );
			if( passed )
				frames_until_done( events, stubbed );

			passed = passed && stubbed.done( ) && releases.m_urls.back( ) == "http://127.0.0.1:1/releases";

			stubbed.remove( );
			return passed;
		}

		// a client folder that can't be written: the update isn't installed, and the game that starts still tells the
		// player. the next start can write: it installs the update, and the old outcome is gone.
		bool failed_install_is_told( UpdateCheck::sources_t sources, fake_releases_t& releases, Events& events,
		                             const settings::AboutRows& about ) {
			// 0.2.0 waits beside an old client. folders stand where the boot writes its two files.
			TempFolder        client{ "update_unwritable" }, data{ "update_unwritable_data" };
			const std::string folder{ client.path( ) };
			const std::string journal = boot::update_folder( folder ) + "/applying.txt";
			const std::string outcome = boot::update_folder( folder ) + "/result.txt";
			install_old( folder, client_files( "0.2.0" ) );
			put_file( journal + "/taken", "" );
			put_file( outcome + "/taken", "" );

			std::string version, problem;
			bool        passed = boot::mark_staged( folder, "0.2.0" ) &&
			              boot::apply_update( folder, "0.1.0", "p2sr.exe", "p2sr_core.dll", version, problem ) ==
			                  boot::apply_t::failed &&
			              read_text( folder + "/p2sr.exe" ) == "boot 0.1.0";

			// the core: the About line has the reason, and a toast sends the player there.
			releases.m_body         = release_body( "v0.2.0" );
			sources.m_user_data     = data.path( );
			sources.m_client_folder = client.path( );
			sources.m_package       = &windows_package;
			UpdateCheck check;
			passed = passed && check.install( sources );

			if( passed )
				frames_until_done( events, check );

			passed = passed && check.done( ) &&
			         std::strcmp( about.update( ),
			                      "Version 0.2.0 couldn't be installed: the update folder can't be written. It tries again "
			                      "the next time you start." ) == 0 &&
			         g_log_lines->back( ) == "[p2sr] update check: toast: Update 0.2.0 couldn't be installed. Settings > "
			                                 "General says why.";
			check.remove( );

			// nothing is in the way any more.
			std::error_code error;
			std::filesystem::remove_all( std::filesystem::u8path( journal ), error );
			std::filesystem::remove_all( std::filesystem::u8path( outcome ), error );
			boot::update_result_t last;

			return passed &&
			       boot::apply_update( folder, "0.1.0", "p2sr.exe", "p2sr_core.dll", version, problem ) ==
			           boot::apply_t::applied &&
			       boot::take_update_result( folder, last ) && last.m_applied &&
			       !boot::take_update_result( folder, last );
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
			settings::AboutRows      about;
			Leaderboard              board;
			fake_releases_t          releases;
			releases.m_body = release_body( "v9.0.0" );
			std::vector< std::string > lines;

			if( !screen.install( ) || !about.install( config, screen, "0.1.0", "" ) ||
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

			bool passed = check.install( sources ) && check.enabled( ) &&
			              std::strcmp( about.update( ), "Checking for updates." ) == 0 &&
			              events.listener_count( event_t::frame ) == 1;
			if( passed )
				frames_until_done( events, check );

			passed = passed && check.done( ) && check.result( ).m_state == update_state_t::newer &&
			         std::strcmp( about.update( ), "Version 9.0.0 is out." ) == 0 &&
			         std::strcmp( about.release_page( ), "https://github.com/aIIison/client/releases/tag/v9.0.0" ) == 0 &&
			         events.listener_count( event_t::frame ) == 0 && lines.size( ) == 2 &&
			         lines[ 1 ] == "[p2sr] update check: toast: Version 9.0.0 is out. Settings > General links to it.";
			check.remove( );

			passed = passed && off_and_dev_never_ask( sources, releases, events, config, about );
			passed = passed && test_address_replaces_releases( sources, releases, events, config );
			passed = passed && failed_install_is_told( sources, releases, events, about );
			board.remove( );
			about.remove( );

			return passed;
		}

		std::string version_of( const release_t* release ) {
			return release ? release->m_version : std::string{ "none" };
		}

		// a development build's offers: the newest release, and with
		// pre-releases on the newest of all; drafts never.
		bool test_dev_offers( ) {
			// a pre-release newer than the release.
			offers_t offers;

			if( !( parse_offers( "[ " + release_entry( "v0.5.0-beta.2", true ) + ", " +
			                         release_entry( "v0.6.0", false, true ) + ", " + release_entry( "v0.4.0" ) +
			                         ", " + release_entry( "v0.4.0-beta.1", true ) + " ]",
			                     &windows_package, offers ) &&
			       version_of( offer( offers, false ) ) == "0.4.0" &&
			       version_of( offer( offers, true ) ) == "0.5.0-beta.2" && offer( offers, true )->m_prerelease ) )
				return false;

			// a release newer than every pre-release is the offer either way.
			if( !( parse_offers( "[ " + release_entry( "v0.5.0" ) + ", " + release_entry( "v0.5.0-rc.1", true ) + " ]",
			                     &windows_package, offers ) &&
			       version_of( offer( offers, false ) ) == "0.5.0" && version_of( offer( offers, true ) ) == "0.5.0" ) )
				return false;

			// only pre-releases: nothing without them; nothing readable at all.
			if( !( parse_offers( "[ " + release_entry( "v0.1.0-beta.1", true ) + " ]", &windows_package, offers ) &&
			       !offer( offers, false ) && version_of( offer( offers, true ) ) == "0.1.0-beta.1" &&
			       !parse_offers( "[ ]", &windows_package, offers ) && !offer( offers, true ) ) )
				return false;

			// the button's steps, and the About line's.
			if( !( UpdateCheck::install_label( dev_install_t::idle, "0.4.0" ) == "Install 0.4.0" &&
			       UpdateCheck::install_label( dev_install_t::confirming, "0.4.0" ) == "Confirm install 0.4.0" &&
			       UpdateCheck::install_label( dev_install_t::installing, "0.4.0" ) == "Downloading 0.4.0" &&
			       UpdateCheck::install_label( dev_install_t::idle, "" ).empty( ) ) )
				return false;

			if( !( UpdateCheck::dev_line( "", "", "" ) == "A development build doesn't check for updates." &&
			       UpdateCheck::dev_line( "0.4.0", "", "" ) ==
			           "Version 0.4.0 is downloaded: it replaces this development build the next time you start." &&
			       UpdateCheck::dev_line( "0.4.0", "", "p2sr.exe couldn't be moved" ) ==
			           "Version 0.4.0 couldn't be installed: p2sr.exe couldn't be moved. It tries again the next time "
			           "you start." ) )
				return false;

			return true;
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
			if( !( !staged_with( host, chosen, bad_sum, problem ) &&
			       problem.find( "checksum" ) != std::string::npos && !boot::staged_version( dev_folder, version ) &&
			       !staged_with( host, chosen, bad_signature, problem ) &&
			       problem.find( "signature" ) != std::string::npos && !boot::staged_version( dev_folder, version ) ) )
				return false;

			if( !( staged_with( host, chosen, good, problem ) && boot::staged_version( dev_folder, version ) &&
			       version == "0.2.0" && boot::staged_chosen( dev_folder ) ) )
				return false;

			return true;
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
			if( !( boot::mark_staged( folder, "0.2.0" ) && !boot::staged_chosen( folder ) &&
			       boot::apply_update( folder, "0.0.0-dev.7+abc", "p2sr.exe", "p2sr_core.dll", version, problem ) ==
			           boot::apply_t::nothing &&
			       boot::staged_version( folder, version ) && read_text( folder + "/p2sr_core.dll" ) == "core 0.1.0" ) )
				return false;

			if( !( boot::mark_staged( folder, "0.2.0", true ) && boot::staged_chosen( folder ) &&
			       boot::staged_version( folder, version ) && version == "0.2.0" &&
			       boot::apply_update( folder, "0.0.0-dev.7+abc", "p2sr.exe", "p2sr_core.dll", version, problem ) ==
			           boot::apply_t::applied &&
			       version == "0.2.0" && read_text( folder + "/p2sr_core.dll" ) == "core 0.2.0" &&
			       read_text( folder + "/mods/mine/mod.json" ) == "a player's mod" &&
			       !boot::staged_version( folder, version ) ) )
				return false;

			// a chosen mark on a release build: not newer, so dropped.
			for( const packed_t& file : client_files( "0.1.0" ) )
				put_file( boot::staged_folder( folder ) + "/" + file.m_path, file.m_data );

			if( !( boot::mark_staged( folder, "0.1.0", true ) &&
			       boot::apply_update( folder, "0.2.0", "p2sr.exe", "p2sr_core.dll", version, problem ) ==
			           boot::apply_t::nothing &&
			       !boot::staged_version( folder, version ) && read_text( folder + "/p2sr_core.dll" ) == "core 0.2.0" ) )
				return false;

			if( !stages_chosen_release( ) )
				return false;

			return true;
		}

		// runs frames until the check listens no more; true when it has offers.
		bool offers_arrive( Events& events, UpdateCheck& check ) {
			for( int frame = 0; frame < 500 && events.listener_count( event_t::frame ) != 0; ++frame ) {
				events.dispatch( frame_event_t{ } );
				std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
			}

			return check.offers( ) != nullptr;
		}

		// pre-releases off (the default, also for the boot step), on, and off again: the offer follows, and a pending
		// confirm doesn't carry over.
		bool offer_follows_setting( UpdateCheck& check, Config& config ) {
			const setting_id_t setting = config.find( prereleases_setting );
			if( config.toggle( setting ) || choices_t{ }.m_prereleases || !config.set_toggle( setting, true ) )
				return false;

			if( !( offer( *check.offers( ), true )->m_version == "0.3.0-beta.1" && check.press_install( ) &&
			       check.install_step( ) == dev_install_t::confirming ) )
				return false;

			return config.set_toggle( setting, false ) && check.install_step( ) == dev_install_t::idle;
		}

		// two presses: asked, then downloaded, checked and staged as chosen.
		bool two_presses_install( UpdateCheck& check, Events& events, const char* client ) {
			std::string version;
			if( !( check.press_install( ) && check.install_step( ) == dev_install_t::confirming &&
			       !boot::staged_version( client, version ) && check.press_install( ) &&
			       check.install_step( ) == dev_install_t::installing ) )
				return false;

			offers_arrive( events, check );
			if( !( check.install_step( ) == dev_install_t::idle && check.staged( ) == "0.2.0" &&
			       boot::staged_version( client, version ) && version == "0.2.0" && boot::staged_chosen( client ) &&
			       !check.press_install( ) ) )
				return false;

			return true;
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
			test_key.m_name        = test_key_setting;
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
			bool        passed = check.install( sources ) && check.done( ) && offers_arrive( events, check ) &&
			              releases.m_requests == 1 && !exists( folder.path( ) + std::string{ "/update_check.json" } );

			passed = passed && offer_follows_setting( check, config ) && two_presses_install( check, events, client.path( ) );
			board.remove( );
			check.remove( );

			return passed;
		}

		// the boot step's own question: its answer is kept, so the check behind it is told "not modified", and has as much
		// to say as without it.
		bool test_boot_question( ) {
			TempFolder      folder{ "update_boot_question" };
			fake_releases_t releases;
			releases.m_body = release_body( "v0.2.0" );
			releases.m_etag = "\"one\"";

			release_t      release;
			std::string    problem;
			check_result_t result;
			const bool     asked = newest_release( folder.path( ), options( releases, "0.1.0", 1000 ), release, problem );
			const bool     newer = asked && release.m_version == "0.2.0" && problem.empty( );

			if( !( newer && check( folder.path( ), options( releases, "0.1.0", 1000 ), result ) && result.m_notify &&
			       result.m_state == update_state_t::newer && releases.m_not_modified == 1 ) )
				return false;

			// no answer: the reason, and nothing forgotten.
			releases.m_offline = true;
			return !newest_release( folder.path( ), options( releases, "0.1.0", 1001 ), release, problem ) &&
			       !problem.empty( ) && check( folder.path( ), options( releases, "0.1.0", 1002 ), result ) &&
			       result.m_latest == "0.2.0";
		}

		// the Updates rows as the boot step reads them: updates on and pre-releases off, unless the file says otherwise.
		bool test_boot_choices( ) {
			const choices_t none = read_choices( "" );
			const choices_t file = read_choices( "version = 3\n\n[Updates]\nupdate_check = off\nupdate_prereleases = on\n"
			                                     "update_install = off\n" );
			const choices_t test = read_choices( "version = 3\n\nupdate_install = on\n"
			                                     "update_check.test_url = \"http://127.0.0.1:80/releases\"\n"
			                                     "update_check.test_key = \"ab12\"\n" );

			return none.m_check && !none.m_prereleases && none.m_install && none.m_test_url.empty( ) && !file.m_check &&
			       file.m_prereleases && !file.m_install && test.m_check && test.m_install &&
			       test.m_test_url == "http://127.0.0.1:80/releases" && test.m_test_key == "ab12";
		}

		constexpr test_t tests[]{
		    { "update check versions", &test_versions },
		    { "update check releases answer", &test_parse_releases },
		    { "update check every start", &test_every_start },
		    { "update check etag", &test_etag },
		    { "update check offline cache", &test_offline_cache },
		    { "update boot question", &test_boot_question },
		    { "update boot choices", &test_boot_choices },
		    { "update check client side", &test_client_side },
		    { "update dev offers", &test_dev_offers },
		    { "update dev apply", &test_dev_apply },
		    { "update dev client side", &test_dev_client_side },
		};
	}

	const add_tests_t add{ tests };
}
