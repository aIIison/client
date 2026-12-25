#include "viewsnaps_base.h"

#include "files.h"
#include "find_or_add.h"
#include "folders.h"
#include "srconfigs_routes.h"
#include "viewsnaps.h"

#include <algorithm>
#include <filesystem>
#include <system_error>
#include <utility>

namespace p2sr::viewsnaps {
	namespace {
		namespace fs = std::filesystem;

		// the base sets' online update; on by default.
		constexpr const char* update_setting{ "viewsnaps_base_updates" };

		fs::path viewsnaps_folder( const char* user_data ) {
			return fs::u8path( user_data ? user_data : "" ) / "viewsnaps";
		}

		// every file in folder by name, with its text; false when one can't be read. one whose name isn't text isn't ours.
		bool folder_files( const fs::path& folder, std::vector< std::pair< std::string, std::string > >& files ) {
			files.clear( );
			std::error_code error_code;
			bool            all_read = true;

			for( fs::directory_iterator it{ folder, error_code }, end; !error_code && it != end;
			     it.increment( error_code ) ) {
				std::string name = path_text( it->path( ).filename( ) );
				if( name.empty( ) || !it->is_regular_file( error_code ) )
					continue;

				std::string text;
				all_read = read_file( it->path( ).u8string( ), text ) && all_read;
				files.emplace_back( std::move( name ), std::move( text ) );
			}

			// sorted, so two folders with the same files compare equal.
			std::sort( files.begin( ), files.end( ) );

			return all_read && !error_code;
		}

		// how many of a folder's files are map sets: all but the manifest.
		std::size_t set_count( const std::vector< std::pair< std::string, std::string > >& files ) {
			return static_cast< std::size_t >( std::count_if( files.begin( ), files.end( ), []( const auto& file ) {
				return file.first != upstream::manifest_file;
			} ) );
		}

		// a new folder with these files; false with the reason, and no folder left.
		bool write_fresh( const fs::path& fresh, const std::vector< std::pair< std::string, std::string > >& files,
		                  std::string& problem ) {
			std::error_code error_code;
			fs::remove_all( fresh, error_code );
			fs::create_directories( fresh, error_code );

			if( !fs::is_directory( fresh, error_code ) ) {
				problem = "can't make " + fresh.u8string( );
				return false;
			}

			for( const auto& [ name, text ] : files ) {
				const std::string path = ( fresh / fs::u8path( name ) ).u8string( );
				if( write_file( path, text ) )
					continue;

				problem = "can't write " + path;
				fs::remove_all( fresh, error_code );

				return false;
			}

			return true;
		}

		void fail( upstream::install_t& result, const std::string& problem ) {
			++result.m_failed;

			if( result.m_problem.empty( ) )
				result.m_problem = problem;
		}

		// the latest commit's viewsnap.cfg converted into fresh; false with the reason.
		bool download( const upstream::options_t& options, const upstream::commit_t& latest, const std::string&,
		               const std::string& fresh, std::string& problem ) {
			// fetch the file with the snaps.
			const std::string url = upstream::raw_url( base_upstream, latest.m_commit, upstream_cfg );
			std::string       text;

			if( !upstream::fetch( options, url, text, problem ) )
				return false;

			// a file without a single route isn't one we understand.
			const std::vector< snap_route_t > routes = parse_srconfigs_routes( text );
			if( routes.empty( ) ) {
				problem = "upstream " + latest.m_commit.substr( 0, 7 ) + " doesn't convert: " + upstream_cfg +
				          " has no viewsnap routes";

				return false;
			}

			if( !write_base( routes, latest, fresh ) ) {
				problem = "can't write " + fresh;
				return false;
			}

			return true;
		}
	}

	std::string installed_base( const char* user_data ) {
		return ( viewsnaps_folder( user_data ) / "base" ).u8string( );
	}

	std::string base_to_read( const char* shipped, const char* user_data ) {
		const std::string  shipped_folder = shipped ? shipped : "";
		const std::string  installed      = installed_base( user_data );
		upstream::commit_t shipped_commit, installed_commit;

		// which commit is each set from?
		upstream::read_manifest( shipped_folder, base_upstream, shipped_commit );
		const bool installed_known = upstream::read_manifest( installed, base_upstream, installed_commit );

		if( !installed_known || installed_commit.m_committed_at < shipped_commit.m_committed_at )
			return shipped_folder;

		return installed;
	}

	bool write_base( const std::vector< snap_route_t >& routes, const upstream::commit_t& commit,
	                 const std::string& folder ) {
		// the manifest goes last, so a half-written set is never taken for whole.
		return write_route_folder( folder, routes, srconfigs_credit( commit.m_commit ) ) &&
		       write_file( ( fs::u8path( folder ) / upstream::manifest_file ).u8string( ),
		                   upstream::write_manifest( base_upstream, commit ) );
	}

	bool install_base( const char* shipped, const char* user_data, upstream::install_t& result ) {
		result = { };
		std::error_code error_code;

		// read both sets, the shipped one and what is installed.

		const fs::path from = fs::u8path( shipped ? shipped : "" );
		if( !fs::is_directory( from, error_code ) ) {
			fail( result, "no base set ships next to the core (" + from.u8string( ) + ")" );
			return false;
		}

		std::vector< std::pair< std::string, std::string > > shipped_files, installed_files;

		if( !folder_files( from, shipped_files ) ) {
			fail( result, "the shipped base set in " + from.u8string( ) + " can't be read" );
			return false;
		}

		const fs::path to = fs::u8path( installed_base( user_data ) );
		folder_files( to, installed_files );

		// which commit is each set from?
		upstream::commit_t shipped_commit, installed_commit;
		upstream::read_manifest( from.u8string( ), base_upstream, shipped_commit );
		const bool installed_known = upstream::read_manifest( to.u8string( ), base_upstream, installed_commit );

		result.m_sets   = set_count( shipped_files );
		result.m_commit = shipped_commit.m_commit;

		// an online update from a later commit than the shipped one stays.
		if( installed_known && installed_commit.m_commit != shipped_commit.m_commit &&
		    installed_commit.m_committed_at > shipped_commit.m_committed_at ) {
			result.m_sets       = set_count( installed_files );
			result.m_commit     = installed_commit.m_commit;
			result.m_kept_newer = true;

			return true;
		}

		if( installed_files == shipped_files )
			return true;

		// anything else: a copy beside it replaces the installed set as a whole.
		const fs::path root  = viewsnaps_folder( user_data );
		const fs::path fresh = root / "base.new";
		const fs::path old   = root / "base.old";
		std::string    problem;

		if( !write_fresh( fresh, shipped_files, problem ) ) {
			fail( result, problem );
			return false;
		}

		if( !upstream::replace_folder( to.u8string( ), fresh.u8string( ), old.u8string( ), problem ) ) {
			fail( result, problem );
			fs::remove_all( fresh, error_code );

			return false;
		}

		result.m_updated = result.m_sets;

		return true;
	}

	bool update_base( const char* user_data, const upstream::options_t& options, upstream::result_t& result ) {
		return upstream::update( viewsnaps_folder( user_data ).u8string( ), base_upstream, &download, options, result );
	}

	bool base_updates_enabled( Config& config ) {
		const setting_id_t updates =
		    find_or_add( config, { update_setting, "client", section, "Keep community routes up to date",
		                           "Checks once a day. Your own are never changed.", setting_type_t::toggle, 1.0, 0.0,
		                           1.0, nullptr } );

		return updates == invalid_setting || config.toggle( updates );
	}
}
