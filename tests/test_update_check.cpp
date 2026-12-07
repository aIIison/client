#include "events.h"
#include "leaderboard.h"
#include "settings/about_page.h"
#include "settings/settings_screen.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "ui.h"
#include "update_check/update_check.h"

#include <chrono>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

// the update check (#385): versions, the once-a-day rule, the cached answer
// offline and the client's side on the leaderboard's worker.
namespace p2sr::tests {
	namespace {
		using namespace update_check;

		// a releases endpoint: answers with body, or with code when it is set.
		struct fake_releases_t {
			std::string                m_body;
			std::int32_t               m_code{ };  // non-zero: an HTTP error
			bool                       m_offline{ };
			std::size_t                m_requests{ };
			std::vector< std::string > m_urls;
			std::vector< std::string > m_agents;
		};

		std::string release_body( const char* tag ) {
			return std::string{ R"({ "tag_name": ")" } + tag + R"(", "draft": false, "prerelease": false, "html_url": "https://github.com/aIIison/client/releases/tag/)" + tag + R"(" })";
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
			request.m_sink( request.m_sink_context, releases.m_body.data( ), releases.m_body.size( ) );
			response.m_status = os::http_status_t::ok;
			response.m_code   = 200;
			return response;
		}

		check_options_t options( fake_releases_t& releases, const char* current, std::int64_t now ) {
			return { releases_url, "P2SR-Client/test", current, now, &fake_fetch, &releases, nullptr };
		}

		int order( const char* a, const char* b ) {
			version_t first, second;
			if( !parse_version( a, first ) || !parse_version( b, second ) )
				return 99;
			return compare_versions( first, second );
		}

		bool test_versions( ) {
			version_t  parsed;
			const bool parsing = parse_version( "v0.2.0-rc.1", parsed ) && parsed.m_major == 0 && parsed.m_minor == 2 && parsed.m_patch == 0 && parsed.m_pre == "rc.1" &&
			                     parse_version( "1.2.3+build.5", parsed ) && parsed.m_patch == 3 && parsed.m_pre.empty( ) && !parse_version( "1.2", parsed ) &&
			                     !parse_version( "1.2.3.4", parsed ) && !parse_version( "01.2.3", parsed ) && !parse_version( "1.2.3-", parsed ) &&
			                     !parse_version( "1.2.3-rc..1", parsed ) && !parse_version( "", parsed ) && !parse_version( nullptr, parsed ) && !parse_version( "latest", parsed );

			// semver's own precedence example, oldest first.
			const char* ladder[]{ "1.0.0-alpha", "1.0.0-alpha.1", "1.0.0-alpha.beta", "1.0.0-beta", "1.0.0-beta.2", "1.0.0-beta.11", "1.0.0-rc.1", "1.0.0" };
			bool        ordered = true;
			for( std::size_t index = 0; index + 1 < sizeof( ladder ) / sizeof( ladder[ 0 ] ); ++index )
				ordered = ordered && order( ladder[ index ], ladder[ index + 1 ] ) < 0 && order( ladder[ index + 1 ], ladder[ index ] ) > 0;

			const bool numbers = order( "0.10.0", "0.9.9" ) > 0 && order( "1.0.0", "0.99.99" ) > 0 && order( "0.2.0", "v0.2.0" ) == 0 && order( "0.2.0-rc.1", "0.1.9" ) > 0 &&
			                     order( "0.2.0-rc.1", "0.2.0" ) < 0 && order( "0.2.0-rc.2", "0.2.0-rc.10" ) < 0;
			const bool dev = is_dev_build( "0.0.0-dev" ) && is_dev_build( "0.0.0" ) && is_dev_build( "" ) && is_dev_build( nullptr ) && !is_dev_build( "0.1.0" ) &&
			                 !is_dev_build( "0.2.0-rc.1" );
			// a build's own version (#822): commits and hash, maybe dirty. it
			// reads, stays a dev build, comes before the first release, and a
			// later commit is newer.
			const bool commit_builds = parse_version( "0.0.0-dev.912+1a2b3c4d.dirty", parsed ) && parsed.m_pre == "dev.912" && is_dev_build( "0.0.0-dev.912+1a2b3c4d" ) &&
			                           is_dev_build( "0.0.0-dev.912+1a2b3c4d.dirty" ) && order( "0.0.0-dev.912+1a2b3c4d", "0.0.1" ) < 0 &&
			                           order( "0.0.0-dev.913+ffff0000", "0.0.0-dev.912+1a2b3c4d" ) > 0 && order( "0.0.0-dev.912+1a2b3c4d", "0.0.0-dev" ) > 0;

			return parsing && ordered && numbers && dev && commit_builds;
		}

		bool test_parse_release( ) {
			std::string version, page;
			const bool  release = parse_release( release_body( "v0.3.1" ), version, page ) && version == "0.3.1" && page == "https://github.com/aIIison/client/releases/tag/v0.3.1";
			// a page that isn't https is no button; a draft or an unversioned tag is no release.
			const bool plain_page = parse_release( R"({ "tag_name": "0.3.1", "html_url": "http://example.com/x" })", version, page ) && version == "0.3.1" && page.empty( );
			const bool refused    = !parse_release( R"({ "tag_name": "v0.3.1", "draft": true })", version, page ) && !parse_release( R"({ "tag_name": "nightly" })", version, page ) &&
			                     !parse_release( R"({ "message": "Not Found" })", version, page ) && !parse_release( "not json", version, page );

			return release && plain_page && refused;
		}

		// at most once a day; a clock set back counts as due; the toast's
		// version is remembered so it shows once.
		bool test_once_a_day( ) {
			TempFolder      folder{ "update_check_daily" };
			fake_releases_t releases;
			releases.m_body = release_body( "v0.2.0" );
			check_result_t result;

			bool ok = check( folder.path( ), options( releases, "0.1.0", 100000 ), result ) && result.m_checked && result.m_state == update_state_t::newer &&
			          result.m_notify && result.m_latest == "0.2.0" && result.m_page == "https://github.com/aIIison/client/releases/tag/v0.2.0" && releases.m_requests == 1 &&
			          releases.m_urls[ 0 ] == releases_url && releases.m_agents[ 0 ] == "P2SR-Client/test";

			// within the day: no request, the same answer, and no second toast.
			ok = ok && check( folder.path( ), options( releases, "0.1.0", 100000 + check_interval - 1 ), result ) && !result.m_checked && result.m_state == update_state_t::newer &&
			     !result.m_notify && result.m_latest == "0.2.0" && releases.m_requests == 1;
			// a day later it asks again; a still newer release toasts again.
			releases.m_body = release_body( "v0.3.0-rc.1" );
			ok              = ok && check( folder.path( ), options( releases, "0.1.0", 100000 + check_interval ), result ) && result.m_checked && result.m_notify && result.m_latest == "0.3.0-rc.1" &&
			     releases.m_requests == 2;
			// a clock set back is due at once.
			ok = ok && check( folder.path( ), options( releases, "0.1.0", 50 ), result ) && result.m_checked && !result.m_notify && releases.m_requests == 3;
			// the client updated: the same release is now current.
			ok = ok && check( folder.path( ), options( releases, "0.3.0-rc.1", 50 + check_interval ), result ) && result.m_state == update_state_t::current && !result.m_notify &&
			     releases.m_requests == 4;

			return ok;
		}

		// offline, and the private repo's 404: quiet, counted as the day's
		// check, and the last known release still shows.
		bool test_offline_cache( ) {
			TempFolder      folder{ "update_check_offline" };
			fake_releases_t releases;
			check_result_t  result;

			// never reached: unreachable, with the reason for p2sr_status only.
			releases.m_code = 404;
			bool ok         = check( folder.path( ), options( releases, "0.1.0", 1000 ), result ) && result.m_checked && result.m_state == update_state_t::unreachable &&
			          !result.m_notify && result.m_latest.empty( ) && result.m_problem == "http error 404" && releases.m_requests == 1;
			ok = ok && check( folder.path( ), options( releases, "0.1.0", 2000 ), result ) && !result.m_checked && result.m_state == update_state_t::unreachable &&
			     result.m_problem == "http error 404" && releases.m_requests == 1;

			// reached once, then offline: the cached newer release stays, its toast doesn't repeat.
			releases.m_code    = 0;
			releases.m_body    = release_body( "v0.2.0" );
			ok                 = ok && check( folder.path( ), options( releases, "0.1.0", 1000 + check_interval ), result ) && result.m_state == update_state_t::newer && result.m_notify;
			releases.m_offline = true;
			ok                 = ok && check( folder.path( ), options( releases, "0.1.0", 1000 + 2 * check_interval ), result ) && result.m_checked && result.m_state == update_state_t::newer &&
			     !result.m_notify && result.m_latest == "0.2.0" && !result.m_page.empty( ) && result.m_problem == "network error";

			// a development build never asks, whatever the cache says.
			const std::size_t asked = releases.m_requests;
			ok                      = ok && check( folder.path( ), options( releases, "0.0.0-dev", 1000 + 5 * check_interval ), result ) && result.m_state == update_state_t::dev && !result.m_checked &&
			     releases.m_requests == asked;

			// a damaged cache is a first check.
			write_file( folder.file( "update_check.json" ), "{ broken" );
			releases.m_offline = false;
			ok                 = ok && check( folder.path( ), options( releases, "0.1.0", 1000 + 5 * check_interval ), result ) && result.m_checked && result.m_notify;

			return ok;
		}

		// the client's side: queued on the leaderboard's worker, taken on a
		// frame, the About line filled, the frame listener gone afterwards;
		// the setting off and a development build never ask.
		bool test_client_side( ) {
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
			if( !screen.install( ) || !about.install( ui, screen, "0.1.0", "" ) || !board.install( config, store, folder.path( ) ) )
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
			static std::vector< std::string >* log_lines{ };
			log_lines     = &lines;
			sources.m_log = []( void*, const char* line ) {
				log_lines->emplace_back( line );
			};

			UpdateCheck check;
			bool        ok = check.install( sources ) && check.enabled( ) && std::strcmp( about.update( ), "Checking for updates." ) == 0 &&
			          events.listener_count( event_t::frame ) == 1;
			for( int frame = 0; ok && frame < 500 && !check.done( ); ++frame ) {
				events.dispatch( frame_event_t{ } );
				std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
			}
			ok = ok && check.done( ) && check.result( ).m_state == update_state_t::newer && std::strcmp( about.update( ), "Version 9.0.0 is out." ) == 0 &&
			     std::strcmp( about.release_page( ), "https://github.com/aIIison/client/releases/tag/v9.0.0" ) == 0 && events.listener_count( event_t::frame ) == 0 &&
			     lines.size( ) == 2 && lines[ 1 ] == "[p2sr] update check: toast: Version 9.0.0 is out. Settings > About links to it.";
			check.remove( );

			// the setting off: no request, the About line says so.
			config.set_toggle( config.find( UpdateCheck::setting_name ), false );
			const std::size_t asked = releases.m_requests;
			UpdateCheck       off;
			ok = ok && off.install( sources ) && off.done( ) && !off.enabled( ) && std::strcmp( about.update( ), "Update check is off." ) == 0 && about.release_page( )[ 0 ] == '\0';
			off.remove( );

			// a development build: no request, no listener.
			config.set_toggle( config.find( UpdateCheck::setting_name ), true );
			sources.m_version = "0.0.0-dev";
			UpdateCheck dev;
			ok = ok && dev.install( sources ) && dev.done( ) && events.listener_count( event_t::frame ) == 0 &&
			     std::strcmp( about.update( ), "A development build doesn't check for updates." ) == 0;
			std::this_thread::sleep_for( std::chrono::milliseconds{ 50 } );
			ok = ok && releases.m_requests == asked && asked == 1;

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
			ok = ok && releases.m_urls[ 0 ] == releases_url && config.set_text( config.add( test_url ), "http://127.0.0.1:1/releases" ) && stubbed.install( sources );
			for( int frame = 0; ok && frame < 500 && !stubbed.done( ); ++frame ) {
				events.dispatch( frame_event_t{ } );
				std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
			}
			ok = ok && stubbed.done( ) && releases.m_urls.back( ) == "http://127.0.0.1:1/releases";
			board.remove( );
			stubbed.remove( );
			dev.remove( );
			about.remove( );

			return ok;
		}

		constexpr test_t tests[]{
		    { "update check versions", &test_versions },
		    { "update check release answer", &test_parse_release },
		    { "update check once a day", &test_once_a_day },
		    { "update check offline cache", &test_offline_cache },
		    { "update check client side", &test_client_side },
		};
	}

	test_table_t update_check_tests( ) noexcept {
		return make_table( tests );
	}
}
