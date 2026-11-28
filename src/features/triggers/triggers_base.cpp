#include "files.h"
#include "triggers.h"

#include <algorithm>
#include <filesystem>
#include <system_error>

namespace p2sr::triggers {
	namespace {
		namespace fs = std::filesystem;

		constexpr const char* set_extension{ ".triggers.json" };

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

		return result.m_failed == 0;
	}

	BaseInstaller::~BaseInstaller( ) {
		stop( );
	}

	bool BaseInstaller::start( const char* shipped, const char* user_data ) {
		if( m_thread.joinable( ) )
			return false;

		m_done.store( false, std::memory_order_relaxed );
		m_shipped   = shipped ? shipped : "";
		m_user_data = user_data ? user_data : "";
		try {
			m_thread = std::thread( [ this ] {
				install_base( m_shipped.c_str( ), m_user_data.c_str( ), m_result );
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
		if( m_thread.joinable( ) )
			m_thread.join( );
	}
}
