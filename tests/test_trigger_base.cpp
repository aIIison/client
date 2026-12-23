#include "clock.h"
#include "config.h"
#include "hud/share_code.h"
#include "test_support.h"
#include "tests.h"
#include "trigger_test_support.h"
#include "triggers/triggers.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace p2sr::tests {
	namespace {
		// the online update is on until the player turns the setting off.
		bool test_base_updates_setting( ) {
			Config config;
			if( !( base_updates_enabled( config ) ) )
				return false;

			const setting_id_t setting = config.find( "triggers_base_updates" );
			if( !( setting != invalid_setting && config.set_toggle( setting, false ) &&
			       !base_updates_enabled( config ) ) )
				return false;

			return config.set_toggle( setting, true ) && base_updates_enabled( config );
		}

		// the base set the client ships (scripts/triggers_base.ps1 writes it).
		fs::path shipped_folder( ) {
			return fs::path{ __FILE__ }.parent_path( ).parent_path( ) / "src" / "features" / "triggers" / "base";
		}

		// every shipped file reads, is for its own map, and says where it came from.
		bool test_base_shipped( ) {
			std::size_t       files = 0;
			std::string       commit;
			std::error_code   error_code;
			upstream_commit_t manifest;

			if( !read_upstream( shipped_folder( ).u8string( ), manifest ) ) {
				std::printf( "  %s is missing or damaged\n", upstream_file );
				return false;
			}

			// each file is its map's, from one upstream commit.
			for( const fs::directory_entry& entry : fs::directory_iterator( shipped_folder( ), error_code ) ) {
				const std::string name = entry.path( ).filename( ).u8string( );
				const std::string map  = name.substr( 0, name.find( '.' ) );

				if( name == upstream_file )
					continue;

				const std::string text = read_text( entry.path( ).u8string( ) );
				trigger_set_t     set;
				std::string       error;

				if( !read_set( text.data( ), text.size( ), set, error ) || name != map + ".triggers.json" ||
				    std::find( set.m_maps.begin( ), set.m_maps.end( ), map ) == set.m_maps.end( ) ||
				    set.m_source.m_upstream != base_upstream || set.m_source.m_commit.size( ) != 40 ||
				    ( !commit.empty( ) && set.m_source.m_commit != commit ) || set.m_source.m_file.size( ) < 5 ||
				    set.m_source.m_file.compare( set.m_source.m_file.size( ) - 4, 4, ".cfg" ) != 0 ) {
					std::printf( "  %s: %s\n", name.c_str( ), error.empty( ) ? "wrong map or source" : error.c_str( ) );
					return false;
				}

				commit = set.m_source.m_commit;
				++files;
			}

			return files > 0 && commit == manifest.m_commit;
		}

		// a shipped folder with doors (one map) and tramride (two) at commit,
		// with its upstream.json when committed_at is given.
		void write_shipped( const TempFolder& root, const char* commit, std::int64_t committed_at = 0 ) {
			std::error_code error_code;
			fs::remove_all( fs::u8path( root.file( "shipped" ) ), error_code );
			fs::create_directories( fs::u8path( root.file( "shipped" ) ), error_code );
			std::vector< trigger_set_t > sets( 2 );
			import_fixture( "doors.cfg", sets[ 0 ] );
			import_fixture( "tramride.cfg", sets[ 1 ] );
			sets[ 0 ].m_source = { base_upstream, commit, "doors.cfg" };
			sets[ 1 ].m_source = { base_upstream, commit, "tramride.cfg" };
			std::string error;
			write_base( sets, { commit, committed_at }, root.file( "shipped" ), error );

			if( !committed_at )
				fs::remove( fs::u8path( root.file( "shipped" ) ) / upstream_file, error_code );
		}

		// the first start installs, the second does nothing, a damaged file is replaced.
		bool installs_and_repairs( const std::string& shipped, const std::string& user_data ) {
			base_install_t result;
			if( !( install_base( shipped.c_str( ), user_data.c_str( ), result ) && result.m_sets == 3 &&
			       result.m_updated == 3 && result.m_failed == 0 &&
			       result.m_commit == "1111111111111111111111111111111111111111" && result.m_problem.empty( ) ) )
				return false;

			if( !( read_text( base_path( user_data.c_str( ), "sp_a1_tramride" ) ) ==
			       read_text( shipped + "/sp_a1_tramride.triggers.json" ) ) )
				return false;

			// nothing to do the second time.
			if( !( install_base( shipped.c_str( ), user_data.c_str( ), result ) && result.m_updated == 0 ) )
				return false;

			// a damaged installed file is replaced; a newer commit replaces them all.
			write_file( base_path( user_data.c_str( ), "st_a1_tramride" ), "{ broken" );
			if( !( install_base( shipped.c_str( ), user_data.c_str( ), result ) && result.m_updated == 1 ) )
				return false;

			return true;
		}

		// a newer commit replaces them all; the user's file is untouched and still wins.
		bool replaces_with_newer( const TempFolder& root, const std::string& user_file, const std::string& user_text ) {
			const std::string user_data = root.file( "user data" );
			const std::string shipped   = root.file( "shipped" );
			base_install_t    result;

			write_shipped( root, "2222222222222222222222222222222222222222" );
			if( !( install_base( shipped.c_str( ), user_data.c_str( ), result ) && result.m_updated == 3 &&
			       result.m_commit == "2222222222222222222222222222222222222222" ) )
				return false;

			trigger_set_t loaded;
			std::string   error;
			if( !( load_for_map( user_data.c_str( ), "sp_a1_tramride", loaded, error ) &&
			       loaded.m_source.m_commit == "2222222222222222222222222222222222222222" ) )
				return false;

			// the user's file is untouched and still wins over base.
			if( !( read_text( user_file ) == user_text &&
			       load_for_map( user_data.c_str( ), "mp_coop_doors", loaded, error ) && loaded.m_rules.size( ) == 2 ) )
				return false;

			return true;
		}

		// the worker does the same, off the calling thread.
		bool installs_on_worker( const TempFolder& root, const std::string& user_file, const std::string& user_text ) {
			const std::string user_data = root.file( "user data" );
			const std::string shipped   = root.file( "shipped" );

			BaseInstaller installer;
			write_shipped( root, "3333333333333333333333333333333333333333" );
			if( !( installer.start( shipped.c_str( ), user_data.c_str( ) ) ) )
				return false;

			installer.stop( );

			return installer.done( ) && installer.result( ).m_updated == 3 && installer.result( ).m_problem.empty( ) &&
			       read_text( user_file ) == user_text;
		}

		// first start fills base/, a new commit replaces it, user/ never changes.
		bool test_base_install( ) {
			TempFolder        root{ "triggers_base" };
			const std::string user_data = root.file( "user data" );
			const std::string shipped   = root.file( "shipped" );
			write_shipped( root, "1111111111111111111111111111111111111111" );

			// the player's own doors, which must survive every install.
			trigger_set_t mine;
			if( !( import_fixture( "doors.cfg", mine ) ) )
				return false;

			mine.m_rules.resize( 2 );
			std::error_code error_code;
			fs::create_directories( fs::u8path( user_data + "/triggers/user" ), error_code );
			const std::string user_file = user_path( user_data.c_str( ), "mp_coop_doors" );
			write_file( user_file, write_set( mine ) );
			const std::string user_text = read_text( user_file );

			return installs_and_repairs( shipped, user_data ) && replaces_with_newer( root, user_file, user_text ) &&
			       installs_on_worker( root, user_file, user_text );
		}

		// a base folder that can't be made, or nothing shipped: said why, and user/ still loads.
		bool test_base_unwritable( ) {
			TempFolder        root{ "triggers_base_bad" };
			const std::string user_data = root.file( "user data" );
			const std::string shipped   = root.file( "shipped" );
			write_shipped( root, "1111111111111111111111111111111111111111" );

			std::error_code error_code;
			fs::create_directories( fs::u8path( user_data + "/triggers/user" ), error_code );
			write_file( user_data + "/triggers/base", "a file where the folder belongs" );
			trigger_set_t mine;
			if( !( import_fixture( "doors.cfg", mine ) ) )
				return false;

			write_file( user_path( user_data.c_str( ), "mp_coop_doors" ), write_set( mine ) );

			base_install_t result;
			if( !( !install_base( shipped.c_str( ), user_data.c_str( ), result ) &&
			       result.m_problem.find( "can't make" ) != std::string::npos && result.m_updated == 0 ) )
				return false;

			trigger_set_t loaded;
			std::string   error;
			if( !( load_for_map( user_data.c_str( ), "mp_coop_doors", loaded, error ) && loaded.m_name == "Doors" ) )
				return false;

			if( load_for_map( user_data.c_str( ), "sp_a1_tramride", loaded, error ) )
				return false;

			// a damaged shipped file is reported and skipped; the others install.
			fs::remove( fs::u8path( user_data + "/triggers/base" ), error_code );
			write_file( shipped + "/st_a1_tramride.triggers.json", "{ broken" );
			if( !( !install_base( shipped.c_str( ), user_data.c_str( ), result ) && result.m_updated == 2 &&
			       result.m_failed == 1 && result.m_problem.find( "st_a1_tramride" ) != std::string::npos ) )
				return false;

			return !install_base( root.file( "missing" ).c_str( ), user_data.c_str( ), result ) &&
			       result.m_problem.find( "no base set" ) != std::string::npos;
		}

		// how many shipped files differ from the importer's; none are compared unless the set shipped is head's.
		std::size_t stale_shipped_files( const std::vector< trigger_set_t >& sets, const std::string& head ) {
			const std::string first =
			    read_text( ( shipped_folder( ) / ( sets[ 0 ].m_maps[ 0 ] + ".triggers.json" ) ).u8string( ) );
			std::size_t stale = 0;

			if( first.find( "\"commit\": \"" + head + "\"" ) == std::string::npos )
				return 0;

			// each map's file as the importer writes it.
			for( const trigger_set_t& set : sets ) {
				for( const std::string& map : set.m_maps ) {
					if( read_text( ( shipped_folder( ) / ( map + ".triggers.json" ) ).u8string( ) ) !=
					    write_set( set ) )
						++stale;
				}
			}

			std::printf( "  shipped set: %zu files differ from the importer's\n", stale );

			return stale;
		}

		// the community set, when a checkout sits in .tools/portal2-mtriggers (scripts/triggers_base.ps1); skipped
		// otherwise. at the shipped commit, the shipped files must be exactly what the importer makes of it.
		bool test_full_set( ) {
			const fs::path folder = fs::path{ __FILE__ }.parent_path( ).parent_path( ) / ".tools" / "portal2-mtriggers";
			std::error_code error_code;

			if( !fs::is_directory( folder, error_code ) )
				return true;

			// every .cfg round-trips.
			std::size_t files = 0, failed = 0;

			for( const fs::directory_entry& entry : fs::recursive_directory_iterator( folder, error_code ) ) {
				if( entry.path( ).extension( ) != ".cfg" || entry.path( ).filename( ) == "mtriggers.cfg" )
					continue;

				++files;

				if( !round_trips( read_text( entry.path( ).u8string( ) ),
				                  entry.path( ).filename( ).u8string( ).c_str( ) ) )
					++failed;
			}

			std::printf( "  full set: %zu files, %zu failed\n", files, failed );

			// a detached checkout's .git/HEAD is its commit.
			std::vector< trigger_set_t > sets;
			std::string                  error, head = read_text( ( folder / ".git" / "HEAD" ).u8string( ) );
			head.erase( head.find_last_not_of( "\r\n" ) + 1 );

			if( !import_upstream( folder.u8string( ).c_str( ), head.c_str( ), sets, error ) || sets.size( ) != files ) {
				std::printf( "  import_upstream: %s\n", error.c_str( ) );
				return false;
			}

			const std::size_t stale = stale_shipped_files( sets, head );

			return files > 0 && failed == 0 && stale == 0;
		}

		// a GitHub that serves one upstream commit: its commit, its tree and
		// its category files; anything else is a 404. counts every request.
		struct fake_github_t {
			std::string                                          m_commit;
			std::string                                          m_date;        // the committer date
			std::vector< std::pair< std::string, std::string > > m_files;       // path, text
			std::string                                          m_extra_path;  // listed in the tree only
			std::string                                          m_missing;     // listed, but answers 404
			std::size_t                                          m_requests{ };
			std::vector< std::string >                           m_agents;
		};

		fake_github_t make_github( const char* commit, const char* date,
		                           std::vector< std::pair< std::string, std::string > > files ) {
			fake_github_t github;
			github.m_commit = commit;
			github.m_date   = date;
			github.m_files  = std::move( files );

			return github;
		}

		os::http_response_t fake_fetch( void* context, const os::http_request_t& request ) {
			auto*             github = static_cast< fake_github_t* >( context );
			const std::string url    = request.m_url;
			++github->m_requests;
			github->m_agents.emplace_back( request.m_user_agent ? request.m_user_agent : "" );

			// the commit, its tree or one of its files.
			std::string body;

			if( url == "https://api.github.com/repos/p2sr/portal2-mtriggers/commits/HEAD" )
				body = R"({ "sha": ")" + github->m_commit +
				       R"(", "commit": { "author": { "date": "2020-01-01T00:00:00Z" }, "committer": { "date": ")" +
				       github->m_date + R"(" } } })";
			else if( url == "https://api.github.com/repos/p2sr/portal2-mtriggers/git/trees/" + github->m_commit +
			                    "?recursive=1" ) {
				body =
				    R"({ "sha": ")" + github->m_commit +
				    R"(", "truncated": false, "tree": [ { "path": "README.md", "type": "blob" }, { "path": "portal2", "type": "tree" },)"
				    R"( { "path": "portal2/mtriggers.cfg", "type": "blob" })";

				for( const auto& file : github->m_files )
					body += R"(, { "path": ")" + file.first + R"(", "type": "blob" })";

				if( !github->m_extra_path.empty( ) )
					body += R"(, { "path": ")" + github->m_extra_path + R"(", "type": "blob" })";

				body += " ] }";
			}
			else {
				for( const auto& file : github->m_files ) {
					if( url == "https://raw.githubusercontent.com/p2sr/portal2-mtriggers/" + github->m_commit + "/" +
					               file.first &&
					    file.first != github->m_missing )
						body = file.second;
				}
			}

			// anything else is a 404.
			if( body.empty( ) ) {
				os::http_response_t missing;
				missing.m_status = os::http_status_t::http_error;
				missing.m_code   = 404;

				return missing;
			}

			request.m_sink( request.m_sink_context, body.data( ), body.size( ) );
			os::http_response_t response;
			response.m_status = os::http_status_t::ok;
			response.m_code   = 200;

			return response;
		}

		base_update_options_t fake_options( fake_github_t& github, std::int64_t now ) {
			return { &fake_fetch, &github, "P2SR-Client/test", now, nullptr };
		}

		bool same_folder_files( const std::string& folder, const std::vector< std::string >& names ) {
			std::vector< std::string > found;
			std::error_code            error_code;

			for( const fs::directory_entry& entry : fs::directory_iterator( fs::u8path( folder ), error_code ) )
				found.push_back( entry.path( ).filename( ).u8string( ) );

			std::sort( found.begin( ), found.end( ) );
			std::vector< std::string > wanted = names;
			std::sort( wanted.begin( ), wanted.end( ) );

			return found == wanted;
		}

		// upstream's newer commit replaces base/; user/ is untouched.
		bool downloads_newer( const TempFolder& root, fake_github_t& github, const std::string& user_file,
		                      const std::string& user_text ) {
			const std::string user_data = root.file( "user data" );
			const std::string shipped   = root.file( "shipped" );
			const std::string base      = user_data + "/triggers/base";
			upstream_commit_t manifest;
			trigger_set_t     loaded;
			std::string       error;
			base_update_t     result;
			if( !( update_base( user_data.c_str( ), fake_options( github, 50000 ), result ) && result.m_checked &&
			       result.m_updated && result.m_problem.empty( ) && result.m_commit == github.m_commit &&
			       github.m_requests == 3 && github.m_agents[ 0 ] == "P2SR-Client/test" ) )
				return false;

			if( !( read_upstream( base, manifest ) && manifest.m_commit == github.m_commit &&
			       manifest.m_committed_at == 2000 ) )
				return false;

			if( !( same_folder_files( base, { "mp_coop_doors.triggers.json", upstream_file } ) ) )
				return false;

			if( !( same_folder_files( user_data + "/triggers", { "base", "user", "update.json" } ) ) )
				return false;

			if( !( read_text( base_path( user_data.c_str( ), "mp_coop_doors" ) ).find( "portal2/coop/doors.cfg" ) !=
			       std::string::npos ) )
				return false;

			if( !( read_text( user_file ) == user_text &&
			       load_for_map( user_data.c_str( ), "mp_coop_doors", loaded, error ) && loaded.m_rules.size( ) == 2 ) )
				return false;

			return true;
		}

		// within a day nothing is asked; after it, an unchanged upstream changes nothing.
		bool asks_once_a_day( const TempFolder& root, fake_github_t& github ) {
			const std::string user_data = root.file( "user data" );
			base_update_t     result;

			if( !( update_base( user_data.c_str( ), fake_options( github, 50000 + base_update_interval - 1 ),
			                    result ) &&
			       !result.m_checked && github.m_requests == 3 ) )
				return false;

			if( !( update_base( user_data.c_str( ), fake_options( github, 50000 + base_update_interval ), result ) &&
			       result.m_checked && !result.m_updated && github.m_requests == 4 ) )
				return false;

			return true;
		}

		// a client shipping the older commit leaves the download alone.
		bool keeps_newer_download( const TempFolder& root, const fake_github_t& github ) {
			const std::string user_data = root.file( "user data" );
			const std::string shipped   = root.file( "shipped" );
			const std::string base      = user_data + "/triggers/base";
			base_install_t    installed;
			upstream_commit_t manifest;

			// the older shipped set is not installed over it.
			if( !( install_base( shipped.c_str( ), user_data.c_str( ), installed ) && installed.m_kept_newer &&
			       installed.m_updated == 0 && installed.m_commit == github.m_commit ) )
				return false;

			if( !( read_upstream( base, manifest ) && manifest.m_commit == github.m_commit ) )
				return false;

			return true;
		}

		// one shipping a later commit replaces it, tramride included, and an older head stays out.
		bool takes_later_shipped( const TempFolder& root, fake_github_t& github, const std::string& user_file,
		                          const std::string& user_text ) {
			const std::string user_data = root.file( "user data" );
			const std::string shipped   = root.file( "shipped" );
			const std::string base      = user_data + "/triggers/base";
			base_install_t    installed;
			base_update_t     result;
			upstream_commit_t manifest;
			trigger_set_t     loaded;
			std::string       error;

			write_shipped( root, "3333333333333333333333333333333333333333", 3000 );
			if( !( install_base( shipped.c_str( ), user_data.c_str( ), installed ) && !installed.m_kept_newer &&
			       installed.m_updated == 3 && installed.m_problem.empty( ) ) )
				return false;

			if( !( read_upstream( base, manifest ) &&
			       manifest.m_commit == "3333333333333333333333333333333333333333" ) )
				return false;

			if( !( load_for_map( user_data.c_str( ), "sp_a1_tramride", loaded, error ) &&
			       loaded.m_source.m_commit == "3333333333333333333333333333333333333333" ) )
				return false;

			// upstream's head being older than the installed set changes nothing either.
			if( !( update_base( user_data.c_str( ), fake_options( github, 50000 + 3 * base_update_interval ),
			                    result ) &&
			       result.m_checked && !result.m_updated &&
			       result.m_commit == "3333333333333333333333333333333333333333" ) )
				return false;

			return read_text( user_file ) == user_text;
		}

		// a newer upstream commit replaces base/ once a day; an older shipped
		// set never undoes it, a newer one does; user/ never changes.
		bool test_base_update( ) {
			TempFolder        root{ "triggers_update" };
			const std::string user_data = root.file( "user data" );
			const std::string shipped   = root.file( "shipped" );
			const std::string base      = user_data + "/triggers/base";
			write_shipped( root, "1111111111111111111111111111111111111111", 1000 );

			// the player's own doors, which must survive every update.
			trigger_set_t mine;
			if( !( import_fixture( "doors.cfg", mine ) ) )
				return false;

			mine.m_rules.resize( 2 );
			std::error_code error_code;
			fs::create_directories( fs::u8path( user_data + "/triggers/user" ), error_code );
			const std::string user_file = user_path( user_data.c_str( ), "mp_coop_doors" );
			write_file( user_file, write_set( mine ) );
			const std::string user_text = read_text( user_file );

			base_install_t installed;
			if( !( install_base( shipped.c_str( ), user_data.c_str( ), installed ) && installed.m_updated == 3 ) )
				return false;

			// upstream moved on: doors only (tramride's two maps were dropped), at 2000.
			fake_github_t github = make_github( "2222222222222222222222222222222222222222", "1970-01-01T00:33:20Z",
			                                    { { "portal2/coop/doors.cfg", read_text( trigger_fixture( "doors.cfg" ) ) } } );
			return downloads_newer( root, github, user_file, user_text ) && asks_once_a_day( root, github ) &&
			       keeps_newer_download( root, github ) && takes_later_shipped( root, github, user_file, user_text );
		}

		os::http_response_t offline_fetch( void*, const os::http_request_t& ) {
			os::http_response_t response;
			response.m_status = os::http_status_t::network_error;

			return response;
		}

		// the update failed for this reason and left the 1111 base set as it was, with nothing behind.
		bool base_unchanged( const std::string& user_data, const std::string& doors, const base_update_t& result,
		                     const char* problem ) {
			const std::string base = user_data + "/triggers/base";
			upstream_commit_t manifest;

			return !result.m_updated && result.m_problem.find( problem ) != std::string::npos &&
			       read_upstream( base, manifest ) && manifest.m_commit == "1111111111111111111111111111111111111111" &&
			       read_text( base_path( user_data.c_str( ), "mp_coop_doors" ) ) == doors &&
			       same_folder_files( user_data + "/triggers", { "base", "update.json" } );
		}

		// a file that answers 404; the failed check still counts for the day.
		bool survives_missing_file( const TempFolder& root, fake_github_t& github, const std::string& doors,
		                            std::int64_t& now ) {
			const std::string user_data = root.file( "user data" );
			base_update_t     result;

			github.m_missing = "portal2/sp/tramride.cfg";
			if( !( !update_base( user_data.c_str( ), fake_options( github, now ), result ) && result.m_checked &&
			       base_unchanged( user_data, doors, result, "404" ) ) )
				return false;

			// the failed check still counts: nothing is asked again today.
			const std::size_t asked = github.m_requests;
			if( !( update_base( user_data.c_str( ), fake_options( github, now + 60 ), result ) && !result.m_checked &&
			       github.m_requests == asked ) )
				return false;

			github.m_missing.clear( );

			return true;
		}

		// a file that doesn't convert, and a path that would leave the staging folder.
		bool survives_bad_files( const TempFolder& root, fake_github_t& github, const std::string& doors,
		                         std::int64_t& now ) {
			const std::string user_data = root.file( "user data" );
			base_update_t     result;

			now += base_update_interval;
			github.m_files[ 1 ].second = "sar_speedrun_cc_rule \"Broken\" nonsense";
			if( !( !update_base( user_data.c_str( ), fake_options( github, now ), result ) &&
			       base_unchanged( user_data, doors, result, "doesn't convert" ) ) )
				return false;

			github.m_files[ 1 ].second = read_text( trigger_fixture( "tramride.cfg" ) );

			// a path that would leave the staging folder.
			now += base_update_interval;
			github.m_extra_path = "portal2/../../evil.cfg";
			if( !( !update_base( user_data.c_str( ), fake_options( github, now ), result ) &&
			       base_unchanged( user_data, doors, result, "won't download" ) &&
			       !fs::exists( fs::u8path( user_data ) / "evil.cfg" ) &&
			       !fs::exists( fs::u8path( root.path( ) ) / "evil.cfg" ) ) )
				return false;

			github.m_extra_path.clear( );

			return true;
		}

		// an unreadable commit answer, and no network at all.
		bool survives_bad_network( const TempFolder& root, fake_github_t& github, const std::string& doors,
		                           std::int64_t& now ) {
			const std::string user_data = root.file( "user data" );
			base_update_t     result;

			now += base_update_interval;
			github.m_date = "yesterday";
			if( !( !update_base( user_data.c_str( ), fake_options( github, now ), result ) &&
			       base_unchanged( user_data, doors, result, "unreadable" ) ) )
				return false;

			now += base_update_interval;
			base_update_options_t offline = fake_options( github, now );
			offline.m_fetch               = offline_fetch;

			if( !( !update_base( user_data.c_str( ), offline, result ) &&
			       base_unchanged( user_data, doors, result, "network error" ) ) )
				return false;

			return true;
		}

		// with all fixed, it goes through.
		bool goes_through( const TempFolder& root, fake_github_t& github, std::int64_t& now ) {
			const std::string user_data = root.file( "user data" );
			base_update_t     result;

			now += base_update_interval;
			github.m_date = "1970-01-01T00:33:20Z";

			return update_base( user_data.c_str( ), fake_options( github, now ), result ) && result.m_updated &&
			       read_text( base_path( user_data.c_str( ), "sp_a1_tramride" ) ).size( ) > 0;
		}

		// a download that fails anywhere leaves base/ as it was, says why, and
		// leaves nothing behind; a check that fails still counts for the day.
		bool test_base_update_failures( ) {
			TempFolder        root{ "triggers_update_bad" };
			const std::string user_data = root.file( "user data" );
			const std::string shipped   = root.file( "shipped" );
			const std::string base      = user_data + "/triggers/base";
			write_shipped( root, "1111111111111111111111111111111111111111", 1000 );

			// the shipped set installed, and a newer upstream to fetch.
			base_install_t installed;
			if( !( install_base( shipped.c_str( ), user_data.c_str( ), installed ) ) )
				return false;

			const std::string doors = read_text( base_path( user_data.c_str( ), "mp_coop_doors" ) );

			fake_github_t github =
			    make_github( "2222222222222222222222222222222222222222", "1970-01-01T00:33:20Z",
			                 { { "portal2/coop/doors.cfg", read_text( trigger_fixture( "doors.cfg" ) ) },
			                   { "portal2/sp/tramride.cfg", read_text( trigger_fixture( "tramride.cfg" ) ) } } );
			std::int64_t now = 100000;

			return survives_missing_file( root, github, doors, now ) &&
			       survives_bad_files( root, github, doors, now ) && survives_bad_network( root, github, doors, now ) &&
			       goes_through( root, github, now );
		}

		// the worker asks the network only when given update options.
		bool test_base_update_worker( ) {
			TempFolder        root{ "triggers_update_worker" };
			const std::string user_data = root.file( "user data" );
			write_shipped( root, "1111111111111111111111111111111111111111", 1000 );
			fake_github_t github = make_github( "1111111111111111111111111111111111111111", "1970-01-01T00:16:40Z",
			                                    { } );

			// without options nothing is asked.
			BaseInstaller off;
			if( !( off.start( root.file( "shipped" ).c_str( ), user_data.c_str( ) ) ) )
				return false;

			off.stop( );
			if( !( off.done( ) && !off.update_asked( ) && github.m_requests == 0 && off.result( ).m_updated == 3 ) )
				return false;

			// with them it asks once, and finds nothing newer.
			BaseInstaller               on;
			const base_update_options_t options = fake_options( github, 1000000 );
			if( !( on.start( root.file( "shipped" ).c_str( ), user_data.c_str( ), &options ) ) )
				return false;

			on.stop( );

			return on.done( ) && on.update_asked( ) && on.update_result( ).m_checked &&
			       !on.update_result( ).m_updated && on.update_result( ).m_problem.empty( ) && github.m_requests == 1;
		}

		// opt-in, like the leaderboard's live test: an empty file named
		// p2sr_live_tests in the working directory asks the real GitHub once.
		// a base set marked as older than any commit makes the update due.
		bool test_base_update_live( ) {
			std::error_code error_code;

			if( !fs::exists( "p2sr_live_tests", error_code ) )
				return true;

			// an installed set older than any commit.
			TempFolder        root{ "triggers_update_live" };
			const std::string user_data = root.file( "user data" );
			const std::string base      = user_data + "/triggers/base";
			fs::create_directories( fs::u8path( base ), error_code );
			fs::create_directories( fs::u8path( user_data + "/triggers/user" ), error_code );
			write_file( base + "/" + upstream_file,
			            write_upstream( { "0000000000000000000000000000000000000000", 1 } ) );

			// ask the real GitHub.
			base_update_t               result;
			const base_update_options_t options{ nullptr, nullptr, "P2SR-Client/live-test", unix_time( ), nullptr };
			const bool                  updated = update_base( user_data.c_str( ), options, result );
			upstream_commit_t           manifest;
			read_upstream( base, manifest );
			std::size_t maps = 0;

			for( const fs::directory_entry& entry : fs::directory_iterator( fs::u8path( base ), error_code ) )
				maps += entry.path( ).filename( ).u8string( ) != upstream_file;

			std::printf( "  live update: %s, %s at %lld, %zu map files%s%s\n", updated ? "ok" : "failed",
			             manifest.m_commit.c_str( ), static_cast< long long >( manifest.m_committed_at ), maps,
			             result.m_problem.empty( ) ? "" : ": ", result.m_problem.c_str( ) );

			return updated && result.m_updated && maps > 100 && result.m_commit == manifest.m_commit;
		}

		constexpr test_t tests[]{
		    { "triggers update setting", test_base_updates_setting },
		    { "triggers base shipped", test_base_shipped },
		    { "triggers base install", test_base_install },
		    { "triggers base unwritable", test_base_unwritable },
		    { "triggers base update", test_base_update },
		    { "triggers base update failures", test_base_update_failures },
		    { "triggers base update worker", test_base_update_worker },
		    { "triggers base update live", test_base_update_live },
		    { "triggers full set", test_full_set },
		};
	}

	test_table_t trigger_base_tests( ) noexcept {
		return make_table( tests );
	}
}
