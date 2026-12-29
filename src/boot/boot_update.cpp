#include "boot_update.h"

#include "files.h"
#include "folders.h"
#include "text.h"
#include "update_check/semver.h"
#include "user_data.h"

#include <algorithm>
#include <filesystem>
#include <system_error>
#include <utility>
#include <vector>

namespace p2sr::boot {
	namespace {
		namespace fs = std::filesystem;

		// why this start couldn't install its update, for the core, when result.txt couldn't be written.
		constexpr const char* result_variable{ "P2SR_UPDATE_RESULT" };

		// the startup film's files. the program that plays them is beside p2sr.
		constexpr const char* film_folder{ "splash" };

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

		std::string result_path( const std::string& client_folder ) {
			return update_folder( client_folder ) + "/result.txt";
		}

		std::string backup_folder( const std::string& client_folder ) {
			return update_folder( client_folder ) + "/backup";
		}

		// folders whose items are replaced one by one, so the player's own files in them stay, as in
		// scripts/install.ps1. on Linux the client's folder is the user data folder too.
		bool merged_folder( const std::string& name ) {
			return name == "mods" || name == "triggers" || name == "viewsnaps";
		}

		// what the package carries for a first install only: the client
		// folder already is the installed client.
		bool installer_only( const std::string& name ) {
			return name == "Install.cmd";
		}

		std::vector< std::string > sorted_names( const fs::path& folder ) {
			std::vector< std::string > names;
			std::error_code            error;

			for( fs::directory_iterator it{ folder, error }, end; !error && it != end; it.increment( error ) ) {
				std::string name = path_text( it->path( ).filename( ) );
				if( !name.empty( ) )
					names.push_back( std::move( name ) );
			}

			std::sort( names.begin( ), names.end( ) );

			return names;
		}

		// compared a piece at a time: the film has 70 MB.
		bool same_file( const std::string& first, const std::string& second ) {
			constexpr std::size_t piece{ 1024 * 1024 };
			std::string           a, b;

			for( std::size_t offset = 0;; offset += piece ) {
				if( !read_file_part( first, offset, piece, a ) || !read_file_part( second, offset, piece, b ) || a != b )
					return false;

				if( a.size( ) < piece )
					return true;
			}
		}

		std::vector< entry_t > staged_entries( const std::string& client_folder ) {
			const fs::path         staged = fs::u8path( staged_folder( client_folder ) );
			std::vector< entry_t > entries;
			std::error_code        error;

			for( const std::string& name : sorted_names( staged ) ) {
				if( installer_only( name ) || ( name == film_folder && keeps_film( client_folder ) ) )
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

			// "1 path" for an item that had an old one, "0 path" for a new one.
			for( std::size_t start = 0; start < text.size( ); ) {
				const std::string line   = next_line( text, start );
				const bool        marked = line[ 0 ] == '0' || line[ 0 ] == '1';
				if( line.size( ) > 2 && marked && line[ 1 ] == ' ' )
					entries.push_back( { line.substr( 2 ), line[ 0 ] == '1' } );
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

		// puts one item back as it was before the swap, the new one into staged/ again. one
		// the swap hadn't reached stays as it is. false, with why, when it couldn't be moved.
		bool put_back( const std::string& client_folder, const entry_t& entry, std::string& reason ) {
			const fs::path  current = path_of( client_folder, entry.m_path );
			const fs::path  old     = path_of( backup_folder( client_folder ), entry.m_path );
			const fs::path  fresh   = path_of( staged_folder( client_folder ), entry.m_path );
			std::error_code error;

			if( fs::exists( old, error ) ) {
				if( fs::exists( current, error ) && !move( current, fresh, reason ) )
					return false;

				return move( old, current, reason );
			}

			// a new item without an old one.
			const bool moved_in = !entry.m_had_old && fs::exists( current, error ) && !fs::exists( fresh, error );
			return !moved_in || move( current, fresh, reason );
		}

		// the same for each entry, newest first. false when an item couldn't be moved back.
		bool roll_back( const std::string& client_folder, const std::vector< entry_t >& entries,
		                std::string& problem ) {
			bool whole = true;

			for( auto entry = entries.rbegin( ); entry != entries.rend( ); ++entry ) {
				std::string reason;

				if( put_back( client_folder, *entry, reason ) )
					continue;

				whole = false;

				if( problem.find( reason ) == std::string::npos )
					problem += "; putting it back failed: " + reason;
			}

			return whole;
		}

		// the outcome, which the core tells the player. when the update folder can't be written, neither can result.txt,
		// so a failure then goes to the core in the environment.
		void write_result( const std::string& client_folder, const std::string& version, bool applied,
		                   const std::string& problem ) {
			const std::string text = version + "\n" + ( applied ? "applied" : "failed" ) + "\n" + problem + "\n";

			if( !write_file( result_path( client_folder ), text ) && !applied )
				os::set_environment_variable( result_variable, text );
		}

		// the first line of a small text file, trimmed.
		std::string first_line( const std::string& path ) {
			std::string text;

			if( !read_file( path, text, 4096 ) )
				return { };

			std::size_t start = 0;
			return trim( next_line( text, start ) );
		}

		// a swap that never finished (a crash, a power cut): its old files go back first,
		// whatever happens next. false when they couldn't.
		bool finish_interrupted( const std::string& client_folder, std::string& problem ) {
			std::vector< entry_t > interrupted;

			if( !read_journal( client_folder, interrupted ) )
				return true;

			std::string reason{ "the last update was interrupted" };
			if( !roll_back( client_folder, interrupted, reason ) ) {
				// the journal stays: the next start tries again.
				problem = reason;
				return false;
			}

			std::error_code error;
			fs::remove( fs::u8path( journal_path( client_folder ) ), error );

			return true;
		}

		// whether this build installs the staged version: a development build only the one
		// the player chose for it, though it compares as older; any other only a newer one.
		bool wanted( const std::string& client_folder, const char* own_version, const std::string& version ) {
			if( update_check::dev_build( own_version ) )
				return staged_chosen( client_folder );

			// the player installed a newer one by hand since.
			if( !update_check::newer_version( version.c_str( ), own_version ) ) {
				discard_staged( client_folder );
				return false;
			}

			return true;
		}

		// the old item to backup/, the new one in its place.
		bool swap_item( const std::string& client_folder, const entry_t& entry, std::string& problem ) {
			const fs::path current = path_of( client_folder, entry.m_path );
			if( entry.m_had_old && !move( current, path_of( backup_folder( client_folder ), entry.m_path ), problem ) )
				return false;

			return move( path_of( staged_folder( client_folder ), entry.m_path ), current, problem );
		}

		// every item of the package, under a journal; what it moved goes back when one
		// can't be.
		bool swap_all( const std::string& client_folder, std::string& problem ) {
			const std::vector< entry_t > entries = staged_entries( client_folder );
			if( !write_journal( client_folder, entries ) ) {
				problem = "the update folder can't be written";
				return false;
			}

			std::error_code error;

			for( const entry_t& entry : entries ) {
				if( swap_item( client_folder, entry, problem ) )
					continue;

				if( roll_back( client_folder, entries, problem ) )
					fs::remove( fs::u8path( journal_path( client_folder ) ), error );

				return false;
			}

			fs::remove( fs::u8path( journal_path( client_folder ) ), error );
			return true;
		}
	}

	std::string update_folder( const std::string& client_folder ) {
		return client_folder + "/update";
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

		// after the version's line.
		const std::size_t end = text.find( '\n' );
		return end != std::string::npos && trim( text.substr( end + 1 ) ) == "chosen";
	}

	bool keeps_film( const std::string& client_folder ) {
		const fs::path                   installed = path_of( client_folder, film_folder );
		const fs::path                   staged    = path_of( staged_folder( client_folder ), film_folder );
		const std::vector< std::string > names     = sorted_names( staged );

		// a package without a film replaces none.
		if( names.empty( ) )
			return true;

		for( const std::string& name : names )
			if( !same_file( path_text( staged / fs::u8path( name ) ), path_text( installed / fs::u8path( name ) ) ) )
				return false;

		return names == sorted_names( installed );
	}

	void discard_staged( const std::string& client_folder ) {
		std::error_code error;
		fs::remove( fs::u8path( update_folder( client_folder ) + "/staged.txt" ), error );
		fs::remove_all( fs::u8path( staged_folder( client_folder ) ), error );

		// clients up to v0.1.0-beta.11 unpacked into this folder first, and one that was cut short left it behind.
		fs::remove_all( fs::u8path( update_folder( client_folder ) + "/staging" ), error );
	}

	apply_t apply_update( const std::string& client_folder, const char* own_version, const char* boot, const char* core,
	                      std::string& version, std::string& problem ) {
		version.clear( );
		problem.clear( );

		// a restart from the game still has the last start's failure.
		os::set_environment_variable( result_variable, { } );

		if( !finish_interrupted( client_folder, problem ) ) {
			const std::string mark = update_folder( client_folder ) + "/staged.txt";
			write_result( client_folder, first_line( mark ), false, problem );

			return apply_t::failed;
		}

		// the last swap's old files; p2sr.exe's stays until the old boot
		// binary that waited for the new one has exited.
		std::error_code error;
		fs::remove_all( fs::u8path( backup_folder( client_folder ) ), error );

		if( !staged_version( client_folder, version ) ) {
			version.clear( );
			return apply_t::nothing;
		}

		if( !wanted( client_folder, own_version, version ) )
			return apply_t::nothing;

		const std::string staged = staged_folder( client_folder );
		if( !fs::is_regular_file( path_of( staged, boot ), error ) ||
		    !fs::is_regular_file( path_of( staged, core ), error ) ) {
			problem = std::string{ "the downloaded update has no " } + boot + " or " + core;
			discard_staged( client_folder );
			write_result( client_folder, version, false, problem );

			return apply_t::failed;
		}

		if( !swap_all( client_folder, problem ) ) {
			write_result( client_folder, version, false, problem );
			return apply_t::failed;
		}

		discard_staged( client_folder );
		fs::remove_all( fs::u8path( backup_folder( client_folder ) ), error );
		write_result( client_folder, version, true, { } );

		return apply_t::applied;
	}

	bool take_update_result( const std::string& client_folder, update_result_t& result ) {
		result                 = { };
		const std::string path = result_path( client_folder );

		// the variable is this start's, so a file beside it is an older one.
		std::string text = os::environment_variable( result_variable );

		if( text.empty( ) && !read_file( path, text, 4096 ) )
			return false;

		std::error_code error;
		fs::remove( fs::u8path( path ), error );

		std::size_t start = 0;
		result.m_version  = trim( next_line( text, start ) );
		result.m_applied  = trim( next_line( text, start ) ) == "applied";
		result.m_problem  = trim( next_line( text, start ) );

		return !result.m_version.empty( );
	}
}
