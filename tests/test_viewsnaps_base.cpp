#include "clock.h"
#include "config.h"
#include "files.h"
#include "test_support.h"
#include "tests.h"
#include "viewsnaps/routes.h"
#include "viewsnaps/viewsnaps.h"
#include "viewsnaps/viewsnaps_base.h"
#include "viewsnaps_test_support.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace p2sr::tests {
	namespace {
		// ---- the base set in user data, updated online -------------------------------

		// a GitHub that serves one srconfigs commit: its commit and its
		// viewsnap.cfg; anything else is a 404. counts every request.
		struct fake_srconfigs_t {
			std::string                m_commit;
			std::string                m_date;  // the committer date
			std::string                m_cfg;   // viewsnap.cfg's text; empty answers 404
			std::size_t                m_requests{ };
			std::vector< std::string > m_agents;
		};

		fake_srconfigs_t make_srconfigs( const char* commit, const char* date, std::string cfg ) {
			fake_srconfigs_t github;
			github.m_commit = commit;
			github.m_date   = date;
			github.m_cfg    = std::move( cfg );

			return github;
		}

		os::http_response_t fake_fetch( void* context, const os::http_request_t& request ) {
			auto*             github = static_cast< fake_srconfigs_t* >( context );
			const std::string url    = request.m_url;
			++github->m_requests;
			github->m_agents.emplace_back( request.m_user_agent ? request.m_user_agent : "" );

			// the two addresses it serves.
			std::string body;

			if( url == "https://api.github.com/repos/p2sr/srconfigs/commits/HEAD" )
				body = R"({ "sha": ")" + github->m_commit + R"(", "commit": { "committer": { "date": ")" +
				       github->m_date + R"(" } } })";
			else if( url == "https://raw.githubusercontent.com/p2sr/srconfigs/" + github->m_commit +
			                    "/srconfigs/viewsnap.cfg" )
				body = github->m_cfg;

			// anything else is a 404.
			os::http_response_t response;

			if( body.empty( ) ) {
				response.m_status = os::http_status_t::http_error;
				response.m_code   = 404;

				return response;
			}

			request.m_sink( request.m_sink_context, body.data( ), body.size( ) );
			response.m_status = os::http_status_t::ok;
			response.m_code   = 200;

			return response;
		}

		upstream::options_t fake_options( fake_srconfigs_t& github, std::int64_t now ) {
			return { &fake_fetch, &github, "P2SR-Client/test", now, nullptr };
		}

		std::vector< std::string > folder_names( const std::string& folder ) {
			std::vector< std::string > names;
			std::error_code            error;

			for( const auto& entry : std::filesystem::directory_iterator( std::filesystem::u8path( folder ), error ) )
				names.push_back( entry.path( ).filename( ).u8string( ) );

			std::sort( names.begin( ), names.end( ) );
			return names;
		}

		// a shipped base set of srconfigs' routes from commit at committed_at.
		bool write_shipped( const std::string& folder, const char* commit, std::int64_t committed_at ) {
			std::error_code error;
			std::filesystem::remove_all( std::filesystem::u8path( folder ), error );

			return write_base( srconfigs_routes( ), { commit, committed_at }, folder );
		}

		// nothing installed yet: the shipped set is read, installed once, and a damaged file is put back.
		bool installs_shipped_base( const std::string& shipped, const std::string& user_data ) {
			const std::string base = installed_base( user_data.c_str( ) );

			// nothing installed yet: the shipped set is read.
			if( !( base_to_read( shipped.c_str( ), user_data.c_str( ) ) == shipped ) )
				return false;

			upstream::install_t installed;
			if( !( install_base( shipped.c_str( ), user_data.c_str( ), installed ) && installed.m_sets >= 15 &&
			       installed.m_updated == installed.m_sets && installed.m_problem.empty( ) &&
			       folder_names( base ) == folder_names( shipped ) &&
			       base_to_read( shipped.c_str( ), user_data.c_str( ) ) == base ) )
				return false;

			if( !( install_base( shipped.c_str( ), user_data.c_str( ), installed ) && installed.m_updated == 0 ) )
				return false;

			// a damaged file is put back.
			if( !( write_file( base + "/sp_a2_bts3.viewsnaps.json", "broken" ) &&
			       install_base( shipped.c_str( ), user_data.c_str( ), installed ) &&
			       installed.m_updated == installed.m_sets &&
			       read_text( base + "/sp_a2_bts3.viewsnaps.json" ) ==
			           read_text( shipped + "/sp_a2_bts3.viewsnaps.json" ) ) )
				return false;

			return true;
		}

		// viewsnap.cfg with every sar_on_load line but Column Blocker's dropped.
		std::string column_blocker_only( ) {
			const std::string cfg = read_text( fixture_path( "fixtures/sar_import/srconfigs/srconfigs/viewsnap.cfg" ) );
			std::string       column;

			// line by line.
			for( std::size_t at = 0, end = 0; at < cfg.size( ); at = end + 1 ) {
				end                    = std::min( cfg.find( '\n', at ), cfg.size( ) );
				const std::string line = cfg.substr( at, end - at );

				if( line.find( "sar_on_load" ) == std::string::npos ||
				    line.find( "sp_a2_column_blocker" ) != std::string::npos )
					column += line + "\n";
			}

			return column;
		}

		bool on_column_blocker( const snap_route_t& route ) {
			return file_map( route ) == "sp_a2_column_blocker";
		}

		// srconfigs moved on: the newer set replaces the installed one, and is asked for once a day.
		// leaves the fake GitHub's commit in commit.
		bool takes_newer_commit( const std::string& shipped, const std::string& user_data, std::string& commit ) {
			const std::string base = installed_base( user_data.c_str( ) );

			// at 2000 only Column Blocker's routes are left.
			fake_srconfigs_t   github = make_srconfigs( "2222222222222222222222222222222222222222",
			                                            "1970-01-01T00:33:20Z", column_blocker_only( ) );
			upstream::result_t result;
			if( !( update_base( user_data.c_str( ), fake_options( github, 50000 ), result ) && result.m_checked &&
			       result.m_updated && result.m_problem.empty( ) && result.m_commit == github.m_commit &&
			       github.m_requests == 2 && github.m_agents[ 0 ] == "P2SR-Client/test" ) )
				return false;

			// the manifest, the files and the routes read are the new commit's.
			upstream::commit_t manifest;
			if( !( upstream::read_manifest( base, base_upstream, manifest ) && manifest.m_commit == github.m_commit &&
			       manifest.m_committed_at == 2000 ) )
				return false;

			if( !( folder_names( base ) ==
			       std::vector< std::string >{ "sp_a2_column_blocker.viewsnaps.json", upstream::manifest_file } ) )
				return false;

			if( !( folder_names( user_data + "/viewsnaps" ) ==
			       std::vector< std::string >{ "base", "update.json", "user" } ) )
				return false;

			if( !( read_text( base + "/sp_a2_column_blocker.viewsnaps.json" ).find( "commit 2222222" ) !=
			       std::string::npos ) )
				return false;

			const std::vector< snap_route_t > all       = srconfigs_routes( );
			const auto                        on_column = std::count_if( all.begin( ), all.end( ), on_column_blocker );
			if( !( on_column > 0 &&
			       read_route_folder( base_to_read( shipped.c_str( ), user_data.c_str( ) ), true ).size( ) ==
			           static_cast< std::size_t >( on_column ) ) )
				return false;

			// within a day nothing is asked; after it, an unchanged upstream changes nothing.
			if( !( update_base( user_data.c_str( ), fake_options( github, 50000 + upstream::update_interval - 1 ),
			                    result ) &&
			       !result.m_checked && github.m_requests == 2 ) )
				return false;

			if( !( update_base( user_data.c_str( ), fake_options( github, 50000 + upstream::update_interval ),
			                    result ) &&
			       result.m_checked && !result.m_updated && github.m_requests == 3 ) )
				return false;

			commit = github.m_commit;

			return true;
		}

		// a client shipping the older commit leaves the download alone; one shipping a later commit replaces it.
		bool shipped_replaces_only_older( const std::string& shipped, const std::string& user_data,
		                                  const std::string& commit ) {
			const std::string   base = installed_base( user_data.c_str( ) );
			upstream::install_t installed;
			upstream::commit_t  manifest;

			// a client shipping the older commit leaves the download alone...
			if( !( install_base( shipped.c_str( ), user_data.c_str( ), installed ) && installed.m_kept_newer &&
			       installed.m_updated == 0 && installed.m_commit == commit &&
			       base_to_read( shipped.c_str( ), user_data.c_str( ) ) == base ) )
				return false;

			// ...and one shipping a later commit is read at once and replaces it.
			if( !( write_shipped( shipped, "3333333333333333333333333333333333333333", 3000 ) &&
			       base_to_read( shipped.c_str( ), user_data.c_str( ) ) == shipped ) )
				return false;

			if( !( install_base( shipped.c_str( ), user_data.c_str( ), installed ) && !installed.m_kept_newer &&
			       installed.m_updated == installed.m_sets &&
			       upstream::read_manifest( base, base_upstream, manifest ) &&
			       manifest.m_commit == "3333333333333333333333333333333333333333" &&
			       folder_names( base ) == folder_names( shipped ) ) )
				return false;

			return true;
		}

		// the shipped set is installed into user data and read from there; a newer srconfigs commit replaces it once a
		// day; an older shipped set never undoes that, a newer one does; viewsnaps/user/ never changes.
		bool test_base_install_and_update( ) {
			TempFolder        root{ "viewsnaps_update" };
			const std::string user_data = root.file( "user data" );
			const std::string shipped   = root.file( "shipped" );

			if( !write_shipped( shipped, "1111111111111111111111111111111111111111", 1000 ) )
				return false;

			// the player's own routes, which must survive every update.
			const std::string user_file = user_data + "/viewsnaps/user/sp_a2_bts3.viewsnaps.json";
			std::error_code   error;
			std::filesystem::create_directories( std::filesystem::u8path( user_data + "/viewsnaps/user" ), error );
			if( !( write_file( user_file, "{ \"version\": 3, \"routes\": [] }\n" ) ) )
				return false;

			// each step goes on from the one before.
			std::string commit;

			if( !( installs_shipped_base( shipped, user_data ) && takes_newer_commit( shipped, user_data, commit ) &&
			       shipped_replaces_only_older( shipped, user_data, commit ) ) )
				return false;

			return read_text( user_file ) == "{ \"version\": 3, \"routes\": [] }\n";
		}

		os::http_response_t offline_fetch( void*, const os::http_request_t& ) {
			os::http_response_t response;
			response.m_status = os::http_status_t::network_error;

			return response;
		}

		// the update failed saying why, and base/ is the shipped one with nothing left beside it.
		bool base_unchanged( const upstream::result_t& result, const char* problem, const std::string& user_data,
		                     const std::string& bts3 ) {
			const std::string  base = installed_base( user_data.c_str( ) );
			upstream::commit_t manifest;

			return !result.m_updated && result.m_problem.find( problem ) != std::string::npos &&
			       upstream::read_manifest( base, base_upstream, manifest ) &&
			       manifest.m_commit == "1111111111111111111111111111111111111111" &&
			       read_text( base + "/sp_a2_bts3.viewsnaps.json" ) == bts3 &&
			       folder_names( user_data + "/viewsnaps" ) == std::vector< std::string >{ "base", "update.json" };
		}

		// a download that fails anywhere leaves base/ as it was, says why, and
		// leaves nothing behind; a check that fails still counts for the day.
		bool test_base_update_failures( ) {
			TempFolder          root{ "viewsnaps_update_bad" };
			const std::string   user_data = root.file( "user data" );
			const std::string   shipped   = root.file( "shipped" );
			const std::string   base      = installed_base( user_data.c_str( ) );
			upstream::install_t installed;
			if( !( write_shipped( shipped, "1111111111111111111111111111111111111111", 1000 ) &&
			       install_base( shipped.c_str( ), user_data.c_str( ), installed ) ) )
				return false;

			const std::string bts3 = read_text( base + "/sp_a2_bts3.viewsnaps.json" );

			fake_srconfigs_t   github = make_srconfigs( "2222222222222222222222222222222222222222",
			                                            "1970-01-01T00:33:20Z", "" );
			std::int64_t       now    = 100000;
			upstream::result_t result;

			// viewsnap.cfg answers 404.
			if( !( !update_base( user_data.c_str( ), fake_options( github, now ), result ) && result.m_checked &&
			       base_unchanged( result, "404", user_data, bts3 ) ) )
				return false;

			// the failed check still counts: nothing is asked again today.
			const std::size_t asked = github.m_requests;
			if( !( update_base( user_data.c_str( ), fake_options( github, now + 60 ), result ) && !result.m_checked &&
			       github.m_requests == asked ) )
				return false;

			// a file with no routes in it.
			now += upstream::update_interval;
			github.m_cfg = "// nothing here\n";
			if( !( !update_base( user_data.c_str( ), fake_options( github, now ), result ) &&
			       base_unchanged( result, "doesn't convert", user_data, bts3 ) ) )
				return false;

			// an unreadable commit answer, and no network at all.
			now += upstream::update_interval;
			github.m_cfg  = read_text( fixture_path( "fixtures/sar_import/srconfigs/srconfigs/viewsnap.cfg" ) );
			github.m_date = "yesterday";
			if( !( !update_base( user_data.c_str( ), fake_options( github, now ), result ) &&
			       base_unchanged( result, "unreadable", user_data, bts3 ) ) )
				return false;

			now += upstream::update_interval;
			upstream::options_t offline = fake_options( github, now );
			offline.m_fetch             = offline_fetch;

			if( !( !update_base( user_data.c_str( ), offline, result ) &&
			       base_unchanged( result, "network error", user_data, bts3 ) ) )
				return false;

			// with all fixed, it goes through.
			now += upstream::update_interval;
			github.m_date = "1970-01-01T00:33:20Z";

			return update_base( user_data.c_str( ), fake_options( github, now ), result ) && result.m_updated &&
			       read_text( base + "/sp_a2_bts3.viewsnaps.json" ).find( "commit 2222222" ) != std::string::npos;
		}

		// a folder with a file in it, which can be listed.
		std::filesystem::path folder_with_file( const std::string& folder ) {
			const std::filesystem::path path = std::filesystem::u8path( folder );
			std::error_code             error;
			std::filesystem::create_directories( path, error );
			write_file( ( path / "inside.txt" ).u8string( ), "x" );

			return path;
		}

		// another program has something open in both folders, as an antivirus does right after they were written: Windows
		// then refuses to rename them, but what is in them can be moved and deleted.
		bool test_replace_while_open( ) {
			TempFolder        root{ "viewsnaps_base_open" };
			const std::string base  = root.file( "base" );
			const std::string fresh = root.file( "base.new" );
			const char*       newer = "2222222222222222222222222222222222222222";
			const char*       map   = "sp_a2_column_blocker.viewsnaps.json";

			if( !write_shipped( base, "1111111111111111111111111111111111111111", 1000 ) ||
			    !write_base( parse_srconfigs_routes( column_blocker_only( ) ), { newer, 2000 }, fresh ) )
				return false;

			// an empty folder has the new file's name: a file can't be moved over it, but it can be deleted first.
			const std::filesystem::path taken = std::filesystem::u8path( base ) / map;
			std::error_code             error;
			std::filesystem::remove( taken, error );
			std::filesystem::create_directory( taken, error );

			// a folder in each stays open until the end.
			const std::filesystem::directory_iterator old_open{ folder_with_file( base + "/old" ) };
			const std::filesystem::directory_iterator new_open{ folder_with_file( fresh + "/new" ) };
			std::string                               problem;
			const bool                                replaced = upstream::replace_set( base, fresh, problem );
			if( !replaced )
				std::printf( "  %s\n", problem.c_str( ) );

			// the new set as a whole, and none of the old one's files.
			upstream::commit_t manifest;

			return replaced && problem.empty( ) && upstream::read_manifest( base, base_upstream, manifest ) &&
			       manifest.m_commit == newer && read_text( base + "/" + map ).find( "2222222" ) != std::string::npos &&
			       folder_names( base ) == std::vector< std::string >{ "new", map, upstream::manifest_file };
		}

		// a set that can't be replaced as a whole has no manifest, so nobody takes it for one: the shipped one is read,
		// and the next start installs it again.
		bool test_half_replaced( ) {
			TempFolder          root{ "viewsnaps_base_half" };
			const std::string   user_data = root.file( "user data" );
			const std::string   shipped   = root.file( "shipped" );
			const std::string   base      = installed_base( user_data.c_str( ) );
			upstream::install_t installed;

			if( !write_shipped( shipped, "1111111111111111111111111111111111111111", 1000 ) ||
			    !install_base( shipped.c_str( ), user_data.c_str( ), installed ) )
				return false;

			// a folder with something in it has the name of a file of the new set.
			const std::string name = base + "/sp_a2_column_blocker.viewsnaps.json";
			std::error_code   error;
			std::filesystem::remove( std::filesystem::u8path( name ), error );
			const std::filesystem::path taken = folder_with_file( name );

			fake_srconfigs_t   github = make_srconfigs( "2222222222222222222222222222222222222222",
			                                            "1970-01-01T00:33:20Z", column_blocker_only( ) );
			upstream::result_t result;
			upstream::commit_t manifest;
			const bool         refused = !update_base( user_data.c_str( ), fake_options( github, 100000 ), result ) &&
			                     !result.m_updated &&
			                     result.m_problem.find( "can't replace the set" ) != std::string::npos;

			const bool none = !upstream::read_manifest( base, base_upstream, manifest ) &&
			                  base_to_read( shipped.c_str( ), user_data.c_str( ) ) == shipped &&
			                  folder_names( user_data + "/viewsnaps" ) ==
			                      std::vector< std::string >{ "base", "update.json" };

			// it is gone at the next start.
			std::filesystem::remove_all( taken, error );
			const bool again = install_base( shipped.c_str( ), user_data.c_str( ), installed ) &&
			                   installed.m_updated == installed.m_sets &&
			                   folder_names( base ) == folder_names( shipped ) &&
			                   base_to_read( shipped.c_str( ), user_data.c_str( ) ) == base;

			return refused && none && again;
		}

		// the worker asks the network only when given update options; the
		// row that allows it is on by default.
		bool test_base_update_worker( ) {
			TempFolder        root{ "viewsnaps_update_worker" };
			const std::string user_data = root.file( "user data" );
			const std::string shipped   = root.file( "shipped" );
			if( !( write_shipped( shipped, "1111111111111111111111111111111111111111", 1000 ) ) )
				return false;

			fake_srconfigs_t github = make_srconfigs( "1111111111111111111111111111111111111111",
			                                          "1970-01-01T00:16:40Z", "" );

			// without update options nothing is asked.
			BaseInstaller off;
			if( !( off.start( shipped.c_str( ), user_data.c_str( ) ) ) )
				return false;

			off.stop( );
			if( !( off.done( ) && !off.update_asked( ) && github.m_requests == 0 &&
			       off.result( ).m_updated == off.result( ).m_sets && off.result( ).m_sets > 0 ) )
				return false;

			// with them it asks once.
			BaseInstaller             on;
			const upstream::options_t options = fake_options( github, 1000000 );
			if( !( on.start( shipped.c_str( ), user_data.c_str( ), &options ) ) )
				return false;

			on.stop( );
			if( !( on.done( ) && on.update_asked( ) && on.update_result( ).m_checked &&
			       !on.update_result( ).m_updated && on.update_result( ).m_problem.empty( ) &&
			       github.m_requests == 1 ) )
				return false;

			// the row is on by default and turns it off.
			Config             config;
			const bool         enabled = base_updates_enabled( config );
			const setting_id_t setting = config.find( "viewsnaps_base_updates" );
			if( !( enabled && setting != invalid_setting &&
			       std::string{ config.info( setting )->m_section } == section && config.set_toggle( setting, false ) &&
			       !base_updates_enabled( config ) ) )
				return false;

			return true;
		}

		// opt-in, like the triggers' live test: an empty file named
		// p2sr_live_tests in the working directory asks the real GitHub once.
		// a base set marked as older than any commit makes the update due.
		bool test_base_update_live( ) {
			std::error_code error;

			if( !std::filesystem::exists( "p2sr_live_tests", error ) )
				return true;

			// an installed set older than any commit.
			TempFolder        root{ "viewsnaps_update_live" };
			const std::string user_data = root.file( "user data" );
			const std::string base      = installed_base( user_data.c_str( ) );
			std::filesystem::create_directories( std::filesystem::u8path( base ), error );
			write_file( base + "/" + upstream::manifest_file,
			            upstream::write_manifest( base_upstream, { "0000000000000000000000000000000000000000", 1 } ) );

			// ask the real GitHub.
			upstream::result_t        result;
			const upstream::options_t options{ nullptr, nullptr, "P2SR-Client/live-test", unix_time( ), nullptr };
			const bool                ok     = update_base( user_data.c_str( ), options, result );
			const std::size_t         routes = read_route_folder( base, true ).size( );
			std::printf( "  live update: %s, %s, %zu routes%s%s\n", ok ? "ok" : "failed", result.m_commit.c_str( ),
			             routes, result.m_problem.empty( ) ? "" : ": ", result.m_problem.c_str( ) );

			return ok && result.m_updated && routes >= 15;
		}

		constexpr test_t tests[]{
		    { "viewsnaps base set installed and updated", test_base_install_and_update },
		    { "viewsnaps base update failures", test_base_update_failures },
		    { "viewsnaps base replaced while open", test_replace_while_open },
		    { "viewsnaps base half replaced", test_half_replaced },
		    { "viewsnaps base update worker", test_base_update_worker },
		    { "viewsnaps base update live", test_base_update_live },
		};
	}

	test_table_t viewsnaps_base_tests( ) noexcept {
		return make_table( tests );
	}
}
