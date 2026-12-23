#include "boot_update.h"

#include "files.h"
#include "text.h"
#include "update_check/semver.h"

#include <algorithm>
#include <filesystem>
#include <system_error>
#include <vector>

namespace p2sr::boot {
	namespace {
		namespace fs = std::filesystem;

		// one item the swap replaces, relative to the client folder.
		struct entry_t {
			std::string m_path;  // '/' separated: "ui", "p2sr.exe", "mods/livesplit"
			bool        m_had_old{ };
		};

		fs::path path_of( const std::string& folder, const std::string& relative ) {
			return fs::u8path( folder ) / fs::u8path( relative );
		}

		std::string journal_path( const std::string& client_folder ) {
			return update_folder( client_folder ) + "/applying.txt";
		}

		std::string backup_folder( const std::string& client_folder ) {
			return update_folder( client_folder ) + "/backup";
		}

		// folders whose items are replaced one by one, so the player's own
		// files in them stay (scripts/install.ps1 does the same).
		bool merged_folder( const std::string& name ) {
			return name == "mods" || name == "triggers";
		}

		// what the package carries for a first install only: the client
		// folder already is the installed client.
		bool installer_only( const std::string& name ) {
			return name == "Install.cmd";
		}

		std::vector< std::string > sorted_names( const fs::path& folder ) {
			std::vector< std::string > names;
			std::error_code            error;

			for( fs::directory_iterator it{ folder, error }, end; !error && it != end; it.increment( error ) )
				names.push_back( it->path( ).filename( ).u8string( ) );

			std::sort( names.begin( ), names.end( ) );

			return names;
		}

		std::vector< entry_t > staged_entries( const std::string& client_folder ) {
			const fs::path         staged = fs::u8path( staged_folder( client_folder ) );
			std::vector< entry_t > entries;
			std::error_code        error;

			for( const std::string& name : sorted_names( staged ) ) {
				if( installer_only( name ) )
					continue;

				if( merged_folder( name ) && fs::is_directory( staged / fs::u8path( name ), error ) ) {
					for( const std::string& child : sorted_names( staged / fs::u8path( name ) ) )
						entries.push_back( { name + "/" + child, false } );

					continue;
				}

				entries.push_back( { name, false } );
			}

			for( entry_t& entry : entries )
				entry.m_had_old = fs::exists( path_of( client_folder, entry.m_path ), error );

			return entries;
		}

		bool write_journal( const std::string& client_folder, const std::vector< entry_t >& entries ) {
			std::string text;

			for( const entry_t& entry : entries )
				text += std::string{ entry.m_had_old ? "1 " : "0 " } + entry.m_path + "\n";

			return write_file( journal_path( client_folder ), text );
		}

		bool read_journal( const std::string& client_folder, std::vector< entry_t >& entries ) {
			std::string text;

			if( !read_file( journal_path( client_folder ), text ) )
				return false;

			std::size_t start = 0;
			while( start < text.size( ) ) {
				std::size_t end = text.find( '\n', start );
				if( end == std::string::npos )
					end = text.size( );

				const std::string line = text.substr( start, end - start );
				if( line.size( ) > 2 && ( line[ 0 ] == '0' || line[ 0 ] == '1' ) && line[ 1 ] == ' ' )
					entries.push_back( { line.substr( 2 ), line[ 0 ] == '1' } );

				start = end + 1;
			}

			return true;
		}

		bool move( const fs::path& from, const fs::path& to, std::string& problem ) {
			std::error_code error;
			fs::create_directories( to.parent_path( ), error );
			error.clear( );
			fs::rename( from, to, error );

			if( !error )
				return true;

			problem = from.filename( ).u8string( ) + " couldn't be moved: " + error.message( );
			return false;
		}

		// puts each entry's old item back and the new one back into
		// staged/, newest first. an entry the swap hadn't reached is left
		// as it is. false when an item couldn't be moved back.
		bool roll_back( const std::string& client_folder, const std::vector< entry_t >& entries,
		                std::string& problem ) {
			const std::string staged = staged_folder( client_folder );
			const std::string backup = backup_folder( client_folder );
			bool              whole  = true;

			for( auto it = entries.rbegin( ); it != entries.rend( ); ++it ) {
				const fs::path  current = path_of( client_folder, it->m_path );
				const fs::path  old     = path_of( backup, it->m_path );
				const fs::path  fresh   = path_of( staged, it->m_path );
				std::error_code error;
				std::string     reason;

				if( fs::exists( old, error ) ) {
					if( fs::exists( current, error ) && !move( current, fresh, reason ) )
						whole = false;
					else if( !move( old, current, reason ) )
						whole = false;
				}
				else if( !it->m_had_old && fs::exists( current, error ) && !fs::exists( fresh, error ) &&
				         !move( current, fresh, reason ) ) {
					whole = false;
				}

				if( !reason.empty( ) && problem.find( reason ) == std::string::npos )
					problem += "; putting it back failed: " + reason;
			}

			return whole;
		}

		void write_result( const std::string& client_folder, const std::string& version, bool applied,
		                   const std::string& problem ) {
			write_file( update_folder( client_folder ) + "/result.txt",
			            version + "\n" + ( applied ? "applied" : "failed" ) + "\n" + problem + "\n" );
		}

		// the first line of a small text file, trimmed.
		std::string first_line( const std::string& path ) {
			std::string text;

			if( !read_file( path, text, 4096 ) )
				return { };

			return trim( text.substr( 0, text.find( '\n' ) ) );
		}
	}

	std::string update_folder( const std::string& client_folder ) {
		return client_folder + "/update";
	}

	std::string staging_folder( const std::string& client_folder ) {
		return update_folder( client_folder ) + "/staging";
	}

	std::string staged_folder( const std::string& client_folder ) {
		return update_folder( client_folder ) + "/staged";
	}

	bool mark_staged( const std::string& client_folder, const std::string& version, bool chosen ) {
		return write_file( update_folder( client_folder ) + "/staged.txt", version + ( chosen ? "\nchosen\n" : "\n" ) );
	}

	bool staged_version( const std::string& client_folder, std::string& version ) {
		std::error_code error;
		version = first_line( update_folder( client_folder ) + "/staged.txt" );

		return !version.empty( ) && fs::is_directory( fs::u8path( staged_folder( client_folder ) ), error );
	}

	bool staged_chosen( const std::string& client_folder ) {
		std::string text;

		if( !read_file( update_folder( client_folder ) + "/staged.txt", text, 4096 ) )
			return false;

		const std::size_t end = text.find( '\n' );
		return end != std::string::npos && trim( text.substr( end + 1 ) ) == "chosen";
	}

	void discard_staged( const std::string& client_folder ) {
		std::error_code error;
		fs::remove( fs::u8path( update_folder( client_folder ) + "/staged.txt" ), error );
		fs::remove_all( fs::u8path( staged_folder( client_folder ) ), error );
		fs::remove_all( fs::u8path( staging_folder( client_folder ) ), error );
	}

	apply_t apply_update( const std::string& client_folder, const char* own_version, const char* boot, const char* core,
	                      std::string& version, std::string& problem ) {
		version.clear( );
		problem.clear( );
		std::error_code error;

		// a swap that never finished (a crash, a power cut): its old files
		// go back first, whatever happens next.
		std::vector< entry_t > interrupted;

		if( read_journal( client_folder, interrupted ) ) {
			std::string reason{ "the last update was interrupted" };
			if( !roll_back( client_folder, interrupted, reason ) ) {
				// keep the journal: the next start tries again.
				write_result( client_folder, first_line( update_folder( client_folder ) + "/staged.txt" ), false,
				              reason );
				problem = reason;

				return apply_t::failed;
			}

			fs::remove( fs::u8path( journal_path( client_folder ) ), error );
		}

		// the last swap's old files; p2sr.exe's stays until the old boot
		// binary that waited for the new one has exited.
		fs::remove_all( fs::u8path( backup_folder( client_folder ) ), error );

		if( !staged_version( client_folder, version ) ) {
			version.clear( );
			return apply_t::nothing;
		}

		// a development build installs only the release the player chose
		// for it in Settings, even though it compares as older; it
		// never installs an update of its own. elsewhere an update that
		// isn't newer (the player installed one by hand since) is dropped.
		const bool dev = update_check::is_dev_build( own_version );
		if( dev && !staged_chosen( client_folder ) )
			return apply_t::nothing;

		if( !dev && !update_check::newer_version( version.c_str( ), own_version ) ) {
			discard_staged( client_folder );
			return apply_t::nothing;
		}

		const std::string staged = staged_folder( client_folder );
		if( !fs::is_regular_file( path_of( staged, boot ), error ) ||
		    !fs::is_regular_file( path_of( staged, core ), error ) ) {
			problem = std::string{ "the downloaded update has no " } + boot + " or " + core;
			discard_staged( client_folder );
			write_result( client_folder, version, false, problem );

			return apply_t::failed;
		}

		const std::vector< entry_t > entries = staged_entries( client_folder );
		if( !write_journal( client_folder, entries ) ) {
			problem = "the update folder can't be written";
			write_result( client_folder, version, false, problem );

			return apply_t::failed;
		}

		const std::string backup = backup_folder( client_folder );

		for( const entry_t& entry : entries ) {
			const fs::path current = path_of( client_folder, entry.m_path );
			if( ( entry.m_had_old && !move( current, path_of( backup, entry.m_path ), problem ) ) ||
			    !move( path_of( staged, entry.m_path ), current, problem ) ) {
				if( roll_back( client_folder, entries, problem ) )
					fs::remove( fs::u8path( journal_path( client_folder ) ), error );

				write_result( client_folder, version, false, problem );
				return apply_t::failed;
			}
		}

		fs::remove( fs::u8path( journal_path( client_folder ) ), error );
		discard_staged( client_folder );
		fs::remove_all( fs::u8path( backup ), error );
		write_result( client_folder, version, true, { } );

		return apply_t::applied;
	}

	bool take_update_result( const std::string& client_folder, update_result_t& result ) {
		result                 = { };
		const std::string path = update_folder( client_folder ) + "/result.txt";
		std::string       text;

		if( !read_file( path, text, 4096 ) )
			return false;

		std::error_code error;
		fs::remove( fs::u8path( path ), error );
		std::size_t start = 0;
		std::string lines[ 3 ];

		for( std::string& line : lines ) {
			const std::size_t end = text.find( '\n', start );
			line  = trim( text.substr( start, end == std::string::npos ? std::string::npos : end - start ) );
			start = end == std::string::npos ? text.size( ) : end + 1;
		}

		result.m_version = lines[ 0 ];
		result.m_applied = lines[ 1 ] == "applied";
		result.m_problem = lines[ 2 ];

		return !result.m_version.empty( );
	}
}
