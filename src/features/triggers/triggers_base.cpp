#include "config.h"
#include "files.h"
#include "find_or_add.h"
#include "triggers.h"

#include <algorithm>
#include <filesystem>
#include <system_error>

// the base set: what the client ships, installed into <user data>/triggers/base/ and made from upstream's files.
namespace p2sr::triggers {
	namespace {
		namespace fs = std::filesystem;

		// the base sets' online update; on by default.
		constexpr const char* update_setting{ "triggers_base_updates" };

		void fail( base_install_t& result, const std::string& problem ) {
			++result.m_failed;

			if( result.m_problem.empty( ) )
				result.m_problem = problem;
		}

		// the maps whose files are in folder.
		std::vector< std::string > maps_in( const fs::path& folder ) {
			std::vector< std::string > maps;
			std::error_code            error_code;

			for( fs::directory_iterator it{ folder, error_code }, end; !error_code && it != end;
			     it.increment( error_code ) ) {
				std::string map = map_of_file( it->path( ).filename( ).u8string( ) );
				if( !map.empty( ) )
					maps.push_back( std::move( map ) );
			}

			return maps;
		}
	}

	bool read_upstream( const std::string& folder, upstream_commit_t& out ) {
		return upstream::read_manifest( folder, base_upstream, out );
	}

	std::string write_upstream( const upstream_commit_t& commit ) {
		return upstream::write_manifest( base_upstream, commit );
	}

	bool write_base( const std::vector< trigger_set_t >& sets, const upstream_commit_t& commit,
	                 const std::string& folder, std::string& error ) {
		// one file per map: a second category for a map would replace the first.
		std::vector< std::string > written;

		// the maps' files.
		for( const trigger_set_t& set : sets ) {
			const std::string text = write_set( set );

			for( const std::string& map : set.m_maps ) {
				if( std::find( written.begin( ), written.end( ), map ) != written.end( ) ) {
					error = map + " has more than one category (" + set.m_source.m_file + ")";
					return false;
				}

				written.push_back( map );

				const std::string path = ( fs::u8path( folder ) / ( map + std::string{ set_extension } ) ).u8string( );
				if( !write_file( path, text ) ) {
					error = "can't write " + path;
					return false;
				}
			}
		}

		// and which commit they are from.
		const std::string path = ( fs::u8path( folder ) / upstream_file ).u8string( );
		if( !write_file( path, write_upstream( commit ) ) ) {
			error = "can't write " + path;
			return false;
		}

		return true;
	}

	bool import_upstream( const char* checkout, const char* commit, std::vector< trigger_set_t >& sets,
	                      std::string& error ) {

		const fs::path  root = fs::u8path( checkout ? checkout : "" );
		std::error_code error_code;

		if( !fs::is_directory( root, error_code ) ) {
			error = std::string( checkout ? checkout : "" ) + " is not a folder";
			return false;
		}

		// sorted, so the output is the same on every OS and every run.
		std::vector< fs::path > files;

		for( fs::recursive_directory_iterator it{ root, error_code }, end; !error_code && it != end;
		     it.increment( error_code ) ) {
			if( it->path( ).extension( ) == ".cfg" && it->path( ).filename( ) != "mtriggers.cfg" )
				files.push_back( it->path( ) );
		}

		if( error_code ) {
			error = root.u8string( ) + ": " + error_code.message( );
			return false;
		}

		std::sort( files.begin( ), files.end( ) );

		// each file's sets, with where they came from.
		for( const fs::path& path : files ) {
			const std::string            file = path.lexically_relative( root ).generic_u8string( );
			std::string                  text;
			std::vector< trigger_set_t > imported;

			if( !read_file( path.u8string( ), text ) ) {
				error = file + ": can't be read";
				return false;
			}

			if( !import_sar( text.data( ), text.size( ), imported, error ) ) {
				error = file + ": " + error;
				return false;
			}

			for( trigger_set_t& set : imported ) {
				set.m_source = { base_upstream, commit ? commit : "", file };
				sets.push_back( std::move( set ) );
			}
		}

		return true;
	}

	bool base_updates_enabled( Config& config ) {
		setting_info_t info{ };
		info.m_name        = update_setting;
		info.m_owner       = "client";
		info.m_section     = "Triggers";
		info.m_label       = "Update the community trigger sets";
		info.m_description = "Once a day, download newer split triggers from p2sr/portal2-mtriggers; your own "
		                     "sets in triggers/user are never changed.";
		info.m_type        = setting_type_t::toggle;
		info.m_default     = 1.0;
		info.m_maximum     = 1.0;

		const setting_id_t updates = find_or_add( config, info );

		return updates == invalid_setting || config.toggle( updates );
	}

	namespace {
		// removes the installed maps the shipped set doesn't have.
		void remove_old_maps( const fs::path& from, const fs::path& to, const char* user_data,
		                      base_install_t& result ) {
			const std::vector< std::string > shipped = maps_in( from );

			for( const std::string& map : maps_in( to ) ) {
				if( std::find( shipped.begin( ), shipped.end( ), map ) != shipped.end( ) )
					continue;

				std::error_code remove_error;
				if( !fs::remove( fs::u8path( base_path( user_data, map.c_str( ) ) ), remove_error ) )
					fail( result, "can't remove the old " + map + " set" );
			}
		}

		// installs one shipped file, unless the installed one is as good.
		void install_map( const fs::path& file, const std::string& map, const char* user_data,
		                  base_install_t& result ) {
			// the shipped set.
			std::string   text, error;
			trigger_set_t set;

			if( !read_file( file.u8string( ), text ) || !read_set( text.data( ), text.size( ), set, error ) ) {
				const std::string why = error.empty( ) ? error : ": " + error;
				fail( result, "the shipped " + map + " set is damaged" + why );

				return;
			}

			if( result.m_commit.empty( ) )
				result.m_commit = set.m_source.m_commit;

			// the installed file stays when it reads and comes from the same
			// commit; a damaged one is replaced.
			const std::string path = base_path( user_data, map.c_str( ) );
			std::string       installed_text;
			trigger_set_t     installed;

			const bool readable = read_file( path, installed_text ) &&
			                      read_set( installed_text.data( ), installed_text.size( ), installed, error );
			if( readable && installed.m_source.m_commit == set.m_source.m_commit )
				return;

			if( write_file( path, text ) )
				++result.m_updated;
			else
				fail( result, "can't write " + path );
		}
	}

	bool install_base( const char* shipped, const char* user_data, base_install_t& result ) {
		result = { };
		std::error_code error_code;

		// what ships.
		const fs::path from = fs::u8path( shipped ? shipped : "" );
		if( !fs::is_directory( from, error_code ) ) {
			fail( result, "no base set ships next to the core (" + from.u8string( ) + ")" );
			return false;
		}

		// a file where the folder belongs, or a folder that can't be made:
		// nothing is installed, and the user/ sets still load.
		const fs::path  to = fs::u8path( user_data ? user_data : "" ) / "triggers" / "base";
		std::error_code make_error;
		fs::create_directories( to, make_error );

		if( !fs::is_directory( to, error_code ) ) {
			const std::string why = make_error ? ": " + make_error.message( ) : "";
			fail( result, "can't make " + to.u8string( ) + why );

			return false;
		}

		// an online update from a later commit than the shipped one stays.
		upstream_commit_t shipped_commit, installed_commit;
		const bool        shipped_known   = read_upstream( from.u8string( ), shipped_commit );
		const bool        installed_known = read_upstream( to.u8string( ), installed_commit );
		const bool        other_commit    = installed_commit.m_commit != shipped_commit.m_commit;

		if( installed_known && other_commit && installed_commit.m_committed_at > shipped_commit.m_committed_at ) {
			result.m_sets       = maps_in( to ).size( );
			result.m_commit     = installed_commit.m_commit;
			result.m_kept_newer = true;

			return true;
		}

		// the shipped set replaces another commit as a whole: maps it doesn't have go.
		if( other_commit )
			remove_old_maps( from, to, user_data, result );

		// then each shipped map.
		for( fs::directory_iterator it{ from, error_code }, end; !error_code && it != end;
		     it.increment( error_code ) ) {
			const std::string map = map_of_file( it->path( ).filename( ).u8string( ) );
			if( map.empty( ) )
				continue;

			++result.m_sets;
			install_map( it->path( ), map, user_data, result );
		}

		if( error_code )
			fail( result, from.u8string( ) + ": " + error_code.message( ) );

		// the manifest goes last, so a half-done install is redone next start.
		if( !shipped_known || !other_commit || result.m_failed != 0 )
			return result.m_failed == 0;

		const std::string manifest = ( to / upstream_file ).u8string( );
		if( !write_file( manifest, write_upstream( shipped_commit ) ) )
			fail( result, "can't write " + manifest );

		return result.m_failed == 0;
	}
}
