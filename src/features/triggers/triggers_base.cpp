#include "config.h"
#include "files.h"
#include "json.h"
#include "triggers.h"

#include <algorithm>
#include <filesystem>
#include <system_error>

namespace p2sr::triggers {
	namespace {
		namespace fs = std::filesystem;

		constexpr const char* set_extension{ ".triggers.json" };

		// the base sets' online update; on by default.
		constexpr const char* update_setting{ "triggers_base_updates" };

		// the map a shipped file is for: its name without set_extension; empty for other files.
		std::string map_of( const fs::path& path ) {
			const std::string name   = path.filename( ).u8string( );
			const std::size_t length = std::char_traits< char >::length( set_extension );
			if( name.size( ) <= length || name.compare( name.size( ) - length, length, set_extension ) != 0 )
				return { };

			return name.substr( 0, name.size( ) - length );
		}

		void fail( base_install_t& result, const std::string& problem ) {
			++result.m_failed;
			if( result.m_problem.empty( ) )
				result.m_problem = problem;
		}

		// the maps whose files are in folder.
		std::vector< std::string > maps_in( const fs::path& folder ) {
			std::vector< std::string > maps;
			std::error_code            error_code;
			for( fs::directory_iterator it{ folder, error_code }, end; !error_code && it != end; it.increment( error_code ) ) {
				std::string map = map_of( it->path( ) );
				if( !map.empty( ) )
					maps.push_back( std::move( map ) );
			}

			return maps;
		}
	}

	bool is_commit( const std::string& text ) noexcept {
		return text.size( ) == 40 && std::all_of( text.begin( ), text.end( ), []( char character ) {
			       return ( character >= '0' && character <= '9' ) || ( character >= 'a' && character <= 'f' );
		       } );
	}

	bool read_upstream( const std::string& folder, upstream_commit_t& out ) {
		out = { };
		std::string   text;
		json::value_t root;
		if( !read_file( ( fs::u8path( folder ) / upstream_file ).u8string( ), text ) || !json::parse( text.data( ), text.size( ), root ) ||
		    json::text( root, "upstream" ) != base_upstream )
			return false;

		upstream_commit_t read{ json::text( root, "commit" ), json::integer( root, "committed_at" ) };
		if( !is_commit( read.m_commit ) || read.m_committed_at <= 0 )
			return false;

		out = std::move( read );
		return true;
	}

	std::string write_upstream( const upstream_commit_t& commit ) {
		// a commit is 40 hex digits, so nothing here needs escaping.
		return std::string{ "{\n  \"version\": 1,\n  \"upstream\": \"" } + base_upstream + "\",\n  \"commit\": \"" + commit.m_commit + "\",\n  \"committed_at\": " +
		       std::to_string( commit.m_committed_at ) + "\n}\n";
	}

	bool write_base( const std::vector< trigger_set_t >& sets, const upstream_commit_t& commit, const std::string& folder, std::string& error ) {
		// one file per map: a second category for a map would replace the first.
		std::vector< std::string > written;
		for( const trigger_set_t& set : sets ) {
			const std::string text = write_set( set );
			for( const std::string& map : set.m_maps ) {
				if( std::find( written.begin( ), written.end( ), map ) != written.end( ) ) {
					error = map + " has more than one category (" + set.m_source.m_file + ")";
					return false;
				}
				written.push_back( map );
				const std::string path = ( fs::u8path( folder ) / ( map + set_extension ) ).u8string( );
				if( !write_file( path, text ) ) {
					error = "can't write " + path;
					return false;
				}
			}
		}

		const std::string path = ( fs::u8path( folder ) / upstream_file ).u8string( );
		if( !write_file( path, write_upstream( commit ) ) ) {
			error = "can't write " + path;
			return false;
		}

		return true;
	}

	bool import_upstream( const char* checkout, const char* commit, std::vector< trigger_set_t >& sets, std::string& error ) {
		sets.clear( );
		const fs::path  root = fs::u8path( checkout ? checkout : "" );
		std::error_code error_code;
		if( !fs::is_directory( root, error_code ) ) {
			error = std::string( checkout ? checkout : "" ) + " is not a folder";
			return false;
		}

		// sorted, so the output is the same on every OS and every run.
		std::vector< fs::path > files;
		for( fs::recursive_directory_iterator it{ root, error_code }, end; !error_code && it != end; it.increment( error_code ) ) {
			if( it->path( ).extension( ) == ".cfg" && it->path( ).filename( ) != "mtriggers.cfg" )
				files.push_back( it->path( ) );
		}
		if( error_code ) {
			error = root.u8string( ) + ": " + error_code.message( );
			return false;
		}
		std::sort( files.begin( ), files.end( ) );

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
		setting_id_t updates = config.find( update_setting );
		if( updates == invalid_setting )
			updates = config.add( { update_setting, "client", "Triggers", "Update the community trigger sets",
			                        "Once a day, download newer split triggers from p2sr/portal2-mtriggers; your own sets in triggers/user are never changed.",
			                        setting_type_t::toggle, 1.0, 0.0, 1.0, nullptr, false } );
		return updates == invalid_setting || config.toggle( updates );
	}

	bool install_base( const char* shipped, const char* user_data, base_install_t& result ) {
		result = { };
		std::error_code error_code;
		const fs::path  from = fs::u8path( shipped ? shipped : "" );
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
			fail( result, "can't make " + to.u8string( ) + ( make_error ? ": " + make_error.message( ) : std::string{ } ) );
			return false;
		}

		// an online update from a later commit than the shipped one stays.
		upstream_commit_t shipped_commit, installed_commit;
		const bool        shipped_known   = read_upstream( from.u8string( ), shipped_commit );
		const bool        installed_known = read_upstream( to.u8string( ), installed_commit );
		if( installed_known && installed_commit.m_commit != shipped_commit.m_commit && installed_commit.m_committed_at > shipped_commit.m_committed_at ) {
			result.m_sets       = maps_in( to ).size( );
			result.m_commit     = installed_commit.m_commit;
			result.m_kept_newer = true;
			return true;
		}

		// the shipped set replaces another commit as a whole: maps it doesn't have go.
		std::vector< std::string > shipped_maps = maps_in( from );
		if( installed_commit.m_commit != shipped_commit.m_commit ) {
			for( const std::string& map : maps_in( to ) ) {
				std::error_code remove_error;
				if( std::find( shipped_maps.begin( ), shipped_maps.end( ), map ) == shipped_maps.end( ) && !fs::remove( fs::u8path( base_path( user_data, map.c_str( ) ) ), remove_error ) )
					fail( result, "can't remove the old " + map + " set" );
			}
		}

		for( fs::directory_iterator it{ from, error_code }, end; !error_code && it != end; it.increment( error_code ) ) {
			const std::string map = map_of( it->path( ) );
			if( map.empty( ) )
				continue;

			++result.m_sets;
			std::string   text, error;
			trigger_set_t set;
			if( !read_file( it->path( ).u8string( ), text ) || !read_set( text.data( ), text.size( ), set, error ) ) {
				fail( result, "the shipped " + map + " set is damaged" + ( error.empty( ) ? std::string{ } : ": " + error ) );
				continue;
			}
			if( result.m_commit.empty( ) )
				result.m_commit = set.m_source.m_commit;

			// the installed file stays when it reads and comes from the same
			// commit; a damaged one is replaced.
			const std::string path = base_path( user_data, map.c_str( ) );
			std::string       installed_text;
			trigger_set_t     installed;
			if( read_file( path, installed_text ) && read_set( installed_text.data( ), installed_text.size( ), installed, error ) && installed.m_source.m_commit == set.m_source.m_commit )
				continue;

			if( write_file( path, text ) )
				++result.m_updated;
			else
				fail( result, "can't write " + path );
		}
		if( error_code )
			fail( result, from.u8string( ) + ": " + error_code.message( ) );

		// the manifest goes last, so a half-done install is redone next start.
		if( shipped_known && result.m_failed == 0 && installed_commit.m_commit != shipped_commit.m_commit &&
		    !write_file( ( to / upstream_file ).u8string( ), write_upstream( shipped_commit ) ) )
			fail( result, "can't write " + ( to / upstream_file ).u8string( ) );

		return result.m_failed == 0;
	}

	BaseInstaller::~BaseInstaller( ) {
		stop( );
	}

	bool BaseInstaller::start( const char* shipped, const char* user_data, const base_update_options_t* update ) {
		if( m_thread.joinable( ) )
			return false;

		m_done.store( false, std::memory_order_relaxed );
		m_cancel.store( false, std::memory_order_relaxed );
		m_shipped       = shipped ? shipped : "";
		m_user_data     = user_data ? user_data : "";
		m_update_result = { };
		m_update_asked  = update != nullptr;
		if( update ) {
			m_update              = *update;
			m_user_agent          = update->m_user_agent ? update->m_user_agent : "";
			m_update.m_user_agent = m_user_agent.c_str( );
			m_update.m_cancel     = &m_cancel;
		}
		try {
			m_thread = std::thread( [ this ] {
				install_base( m_shipped.c_str( ), m_user_data.c_str( ), m_result );
				if( m_update_asked )
					update_base( m_user_data.c_str( ), m_update, m_update_result );
				m_done.store( true, std::memory_order_release );
			} );
		} catch( const std::system_error& ) {
			m_result           = { };
			m_result.m_problem = "the base set couldn't be installed: no worker thread";
			m_done.store( true, std::memory_order_release );
			return false;
		}

		return true;
	}

	void BaseInstaller::stop( ) {
		m_cancel.store( true, std::memory_order_relaxed );
		if( m_thread.joinable( ) )
			m_thread.join( );
	}
}
