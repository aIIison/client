#include "viewsnaps_base.h"

#include "files.h"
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

		// every file in folder by name, with its text; false when one can't be read.
		bool folder_files( const fs::path& folder, std::vector< std::pair< std::string, std::string > >& files ) {
			files.clear( );
			std::error_code error_code;
			bool            ok = true;
			for( fs::directory_iterator it{ folder, error_code }, end; !error_code && it != end;
			     it.increment( error_code ) ) {
				if( !it->is_regular_file( ) )
					continue;
				std::string text;
				ok = read_file( it->path( ).u8string( ), text ) && ok;
				files.emplace_back( it->path( ).filename( ).u8string( ), std::move( text ) );
			}
			std::sort( files.begin( ), files.end( ) );

			return ok && !error_code;
		}

		void fail( upstream::install_t& result, const std::string& problem ) {
			++result.m_failed;
			if( result.m_problem.empty( ) )
				result.m_problem = problem;
		}

		// the latest commit's viewsnap.cfg converted into fresh; false with the reason.
		bool download( const upstream::options_t& options, const upstream::commit_t& latest, const std::string&,
		               const std::string& fresh, std::string& problem ) {
			std::string text;
			if( !upstream::fetch( options, upstream::raw_url( base_upstream, latest.m_commit, upstream_cfg ), text,
			                      problem ) )
				return false;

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
		upstream::commit_t shipped_commit, installed_commit;
		const std::string  installed = installed_base( user_data );
		upstream::read_manifest( shipped ? shipped : "", base_upstream, shipped_commit );
		if( !upstream::read_manifest( installed, base_upstream, installed_commit ) ||
		    installed_commit.m_committed_at < shipped_commit.m_committed_at )
			return shipped ? shipped : "";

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
		const fs::path  from = fs::u8path( shipped ? shipped : "" );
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
		result.m_sets = static_cast< std::size_t >(
		    std::count_if( shipped_files.begin( ), shipped_files.end( ),
		                   []( const auto& file ) { return file.first != upstream::manifest_file; } ) );

		// an online update from a later commit than the shipped one stays.
		upstream::commit_t shipped_commit, installed_commit;
		upstream::read_manifest( from.u8string( ), base_upstream, shipped_commit );
		const bool installed_known = upstream::read_manifest( to.u8string( ), base_upstream, installed_commit );
		result.m_commit            = shipped_commit.m_commit;
		if( installed_known && installed_commit.m_commit != shipped_commit.m_commit &&
		    installed_commit.m_committed_at > shipped_commit.m_committed_at ) {
			result.m_sets = static_cast< std::size_t >(
			    std::count_if( installed_files.begin( ), installed_files.end( ),
			                   []( const auto& file ) { return file.first != upstream::manifest_file; } ) );
			result.m_commit     = installed_commit.m_commit;
			result.m_kept_newer = true;
			return true;
		}
		if( installed_files == shipped_files )
			return true;

		// anything else: a copy beside it replaces the installed set as a whole.
		const fs::path root  = viewsnaps_folder( user_data );
		const fs::path fresh = root / "base.new";
		fs::remove_all( fresh, error_code );
		fs::create_directories( fresh, error_code );
		if( !fs::is_directory( fresh, error_code ) ) {
			fail( result, "can't make " + fresh.u8string( ) );
			return false;
		}
		for( const auto& file : shipped_files ) {
			if( !write_file( ( fresh / fs::u8path( file.first ) ).u8string( ), file.second ) ) {
				fail( result, "can't write " + ( fresh / fs::u8path( file.first ) ).u8string( ) );
				fs::remove_all( fresh, error_code );
				return false;
			}
		}
		std::string problem;
		if( !upstream::replace_folder( to.u8string( ), fresh.u8string( ), ( root / "base.old" ).u8string( ),
		                               problem ) ) {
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
		setting_id_t updates = config.find( update_setting );
		if( updates == invalid_setting )
			updates = config.add( { update_setting, "client", section, "Update the community viewsnap routes",
			                        "Once a day, download newer viewsnap routes from p2sr/srconfigs; your own routes "
			                        "in viewsnaps/user are never changed.",
			                        setting_type_t::toggle, 1.0, 0.0, 1.0, nullptr } );
		return updates == invalid_setting || config.toggle( updates );
	}
}
