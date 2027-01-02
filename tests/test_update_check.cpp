#include "boot_update.h"
#include "demos/demo_signature.h"
#include "events.h"
#include "fake_game/printed.h"
#include "fake_game/test_client.h"
#include "files.h"
#include "leaderboard.h"
#include "private_member.h"
#include "settings/about_rows.h"
#include "settings/open_settings.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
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
	using update_check::package_kind_t;
	using update_check::UpdateCheck;

	// what this client is, for the check.
	namespace {
		std::string UpdateCheck::* g_version{ };
		std::string UpdateCheck::* g_client_folder{ };
		const package_kind_t* UpdateCheck::* g_package{ };
	}

	template struct private_member_t< g_version, &UpdateCheck::m_version >;
	template struct private_member_t< g_client_folder, &UpdateCheck::m_client_folder >;
	template struct private_member_t< g_package, &UpdateCheck::m_package >;

	namespace {
		using update_check::check;
		using update_check::check_result_t;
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

		// a client of this version, whose check reads the fake releases.
		struct check_rig_t {
			explicit check_rig_t( const char* version ) {
				UpdateCheck& check     = m_client.get< UpdateCheck >( );
				check.*g_version       = version;
				check.*g_client_folder = m_folder.path( );
				check.*g_package       = &windows_package;
				check.set_transport( &fake_fetch, &m_releases );

				m_client.set_user_data( m_data.path( ) );
			}

			// with these lines in the player's settings.ini.
			bool start( const std::string& settings = { } ) {
				put_file( m_data.file( "settings.ini" ), "version = 3\n" + settings );

				return m_client.config( ).load( m_data.path( ) ) && m_client.start< Leaderboard, UpdateCheck >( );
			}

			// the check hears the frames only while the worker is at something.
			bool working( ) {
				return m_client.events( ).listener_count( event_t::frame ) != 0;
			}

			// for at most five seconds.
			void frames_until_done( ) {
				for( int frame = 0; frame < 500 && working( ); ++frame ) {
					m_client.frame( );
					std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
				}
			}

			// Settings' About line.
			bool about_is( const char* text ) const {
				return std::strcmp( m_client.get< settings::AboutRows >( ).update( ), text ) == 0;
			}

			TempFolder      m_data{ "update_check_data" };
			TempFolder      m_folder{ "update_check_client" };
			fake_releases_t m_releases;
			TestClient      m_client;
		};

		// with the setting off nothing is requested and nothing listens.
		bool test_off_never_asks( ) {
			check_rig_t rig{ "0.1.0" };
			rig.m_releases.m_body = release_body( "v9.0.0" );

			const bool started = rig.start( "update_check = 0\n" ) && !rig.working( ) &&
			                     rig.about_is( "Update check is off." ) &&
			                     rig.m_client.get< settings::AboutRows >( ).release_page( )[ 0 ] == '\0';

			std::this_thread::sleep_for( std::chrono::milliseconds{ 50 } );
			return started && rig.m_releases.m_requests == 0;
		}

		// nor in a development build, when there is no Settings for its button.
		bool test_dev_never_asks( ) {
			check_rig_t rig{ "0.0.0-dev" };
			rig.m_releases.m_body = release_body( "v9.0.0" );

			const bool started = rig.start( ) && !rig.working( ) &&
			                     rig.about_is( "A development build doesn't check for updates." );

			std::this_thread::sleep_for( std::chrono::milliseconds{ 50 } );
			return started && rig.m_releases.m_requests == 0;
		}

		// in test mode a game test's stub address replaces the releases, and only there.
		bool test_address_replaces_releases( ) {
			const char* const stub = "http://127.0.0.1:1/releases";

			for( const bool test_mode : { false, true } ) {
				check_rig_t rig{ "0.1.0" };
				rig.m_releases.m_body = release_body( "v9.0.0" );

				if( test_mode )
					rig.m_client.set_test_mode( );

				if( !rig.start( std::string{ test_url_setting } + " = \"" + stub + "\"\n" ) )
					return false;

				rig.frames_until_done( );

				if( rig.working( ) || rig.m_releases.m_urls.back( ) != ( test_mode ? stub : releases_url ) )
					return false;
			}

			return true;
		}

		// a client folder that can't be written: the update isn't installed, and the game that starts still tells the
		// player. the next start can write: it installs the update, and the old outcome is gone.
		bool test_failed_install_is_told( ) {
			check_rig_t rig{ "0.1.0" };
			rig.m_releases.m_body = release_body( "v0.2.0" );

			// 0.2.0 waits beside an old client. folders stand where the boot writes its two files.
			const std::string folder{ rig.m_folder.path( ) };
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
			passed = passed && rig.start( );
			rig.frames_until_done( );
			passed = passed && !rig.working( ) &&
			         rig.about_is( "Version 0.2.0 couldn't be installed: the update folder can't be written. It tries again "
			                       "the next time you start." ) &&
			         rig.m_client.toasts( ) == "Update 0.2.0 couldn't be installed. Settings > General says why.\n";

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

		// a release's check: queued on the leaderboard's worker, taken on a frame, the About line filled, the player
		// told, and the frame listener gone afterwards.
		bool test_client_side( ) {
			const Printed printed;
			check_rig_t   rig{ "0.1.0" };
			rig.m_releases.m_body = release_body( "v9.0.0" );

			// it only tells of it, as the player doesn't want it installed.
			bool passed = rig.start( "update_install = 0\n" ) && rig.about_is( "Checking for updates." ) &&
			              rig.m_client.get< UpdateCheck >( ).status( ) == "update check: checking" && rig.working( );
			rig.frames_until_done( );

			const settings::AboutRows& about = rig.m_client.get< settings::AboutRows >( );
			passed                           = passed && !rig.working( ) && rig.about_is( "Version 9.0.0 is out." ) &&
			         std::strcmp( about.release_page( ), "https://github.com/aIIison/client/releases/tag/v9.0.0" ) == 0 &&
			         rig.m_releases.m_requests == 1 &&
			         rig.m_client.toasts( ) == "Version 9.0.0 is out. Settings > General links to it.\n";

			// the same in the log.
			return passed && printed.text( ) == "[p2sr] update check: Version 9.0.0 is out.\n"
			                                    "[p2sr] update check: toast: Version 9.0.0 is out. Settings > General links "
			                                    "to it.\n";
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

		// what the button on Settings' Updates heading says; empty without one.
		std::string install_button( const TestClient& client ) {
			const settings::SettingsModel& list = client.get< settings::OpenSettings >( ).screen( ).model( );

			for( std::size_t index = 0; index < *list.row_count( ); ++index ) {
				if( std::strcmp( list.rows( )[ index ].m_name, UpdateCheck::section ) == 0 )
					return list.rows( )[ index ].m_button;
			}

			return "no heading";
		}

		// pre-releases off (the default, also for the boot step), on, and off again: the offer follows, and a pending
		// confirm doesn't carry over.
		bool offer_follows_setting( TestClient& client ) {
			Config&            config  = client.config( );
			const setting_id_t setting = config.find( prereleases_setting );
			if( config.toggle( setting ) || choices_t{ }.m_prereleases || install_button( client ) != "Install 0.2.0" )
				return false;

			const bool newest = config.set_toggle( setting, true ) && install_button( client ) == "Install 0.3.0-beta.1";
			const bool asked  = client.get< UpdateCheck >( ).press_install( ) &&
			                   install_button( client ) == "Confirm install 0.3.0-beta.1";

			return newest && asked && config.set_toggle( setting, false ) && install_button( client ) == "Install 0.2.0";
		}

		// two presses: asked, then downloaded, checked and staged as chosen.
		bool two_presses_install( check_rig_t& rig ) {
			UpdateCheck&      check  = rig.m_client.get< UpdateCheck >( );
			const char* const folder = rig.m_folder.path( );
			std::string       version;

			const bool asked = check.press_install( ) && install_button( rig.m_client ) == "Confirm install 0.2.0" &&
			                   !boot::staged_version( folder, version );
			const bool confirmed = check.press_install( ) && install_button( rig.m_client ) == "Downloading 0.2.0";
			rig.frames_until_done( );

			// the button is gone, and the version waits for the next start.
			return asked && confirmed && install_button( rig.m_client ).empty( ) && !check.press_install( ) &&
			       rig.about_is( "Version 0.2.0 is downloaded: it replaces this development build the next time you start." ) &&
			       boot::staged_version( folder, version ) && version == "0.2.0" && boot::staged_chosen( folder );
		}

		// the client's side on a development build: the offers read once on the worker, the heading's button asks, then
		// stages the choice.
		bool test_dev_client_side( ) {
			check_rig_t rig{ "0.0.0-dev" };
			const auto  seed = test_seed( 31 );
			const auto  key  = demos::signature::public_key( seed );

			// a signed release on the host, and a pre-release newer than it, for the other setting.
			serve( rig.m_releases, fake_release( "0.2.0", client_files( "0.2.0" ), seed ), "0.2.0" );
			rig.m_releases.m_body.insert( 2, release_entry( "v0.3.0-beta.1", true ) + ", " );

			// the test's release key, as a game test writes it.
			rig.m_client.set_test_mode( );
			const std::string settings = std::string{ test_key_setting } + " = \"" + hex_text( key.data( ), key.size( ) ) +
			                             "\"\n";

			if( !rig.m_client.start_settings( ) || !rig.start( settings ) )
				return false;

			// the offers are read once; nothing is checked.
			rig.frames_until_done( );
			const bool read = rig.m_releases.m_requests == 1 && !exists( rig.m_data.file( "cache/update_check.json" ) );

			return read && offer_follows_setting( rig.m_client ) && two_presses_install( rig );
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
		    { "update check off never asks", &test_off_never_asks },
		    { "update check dev never asks", &test_dev_never_asks },
		    { "update check test address", &test_address_replaces_releases },
		    { "update check failed install", &test_failed_install_is_told },
		    { "update dev offers", &test_dev_offers },
		    { "update dev apply", &test_dev_apply },
		    { "update dev client side", &test_dev_client_side },
		};
	}

	const add_tests_t add{ tests };
}
