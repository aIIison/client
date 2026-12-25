#include "stamped_files.h"

#include "folders.h"
#include "text.h"

#include <algorithm>
#include <filesystem>
#include <system_error>

// which game files and loaded libraries a demo's data names.
namespace p2sr::demos {
	namespace {
		namespace fs = std::filesystem;

		void forward_slashes( std::string& path ) {
			std::replace( path.begin( ), path.end( ), '\\', '/' );
		}
	}

	std::string fold_path( const std::string& path ) {
		std::string folded = lowercase( path );
		forward_slashes( folded );

		return folded;
	}

	// -- the game's files --

	namespace {
		// the base game's and the two shipped DLCs' directories hold every stock map's CRC.
		bool stock_directory( const std::string& lower ) noexcept {
			return ends_with( lower, "/portal2/pak01_dir.vpk" ) || ends_with( lower, "/portal2_dlc1/pak01_dir.vpk" ) ||
			       ends_with( lower, "/portal2_dlc2/pak01_dir.vpk" );
		}

		// any other DLC folder is a mod's.
		bool in_mod_folder( const std::string& lower ) noexcept {
			const std::size_t dlc = lower.find( "/portal2_dlc" );

			return dlc != std::string::npos && lower.find( "/portal2_dlc1/" ) == std::string::npos &&
			       lower.find( "/portal2_dlc2/" ) == std::string::npos;
		}

		// the run files below one of the game's folders.
		void add_run_files( const fs::path& root, const fs::path& folder, std::vector< std::string >& files ) {
			constexpr auto options = fs::directory_options::skip_permission_denied;

			std::error_code                  error;
			fs::recursive_directory_iterator entry{ folder, options, error }, last;

			for( ; !error && entry != last; entry.increment( error ) ) {
				// a folder that can't be opened would end the walk: it is passed over.
				if( entry->is_directory( error ) && listing_error( entry->path( ) ) )
					entry.disable_recursion_pending( );

				if( !entry->is_regular_file( error ) )
					continue;

				// relative to the game folder: a demo never carries where the player installed the game.
				std::string path = path_text( entry->path( ).lexically_relative( root ) );

				if( run_file( "/" + path ) )
					files.push_back( std::move( path ) );
			}
		}
	}

	bool run_file( const std::string& path ) noexcept {
		const std::string lower = lowercase( path );

		// a script changes the game wherever it is.
		if( ends_with( lower, ".nut" ) || lower.find( "/scripts/talker/" ) != std::string::npos )
			return true;

		if( !ends_with( lower, ".vpk" ) )
			return false;

		return stock_directory( lower ) || in_mod_folder( lower );
	}

	std::vector< std::string > run_files( const std::string& game_root ) {
		std::vector< std::string > files;
		std::error_code            error;
		const fs::path             root = fs::u8path( game_root );

		// the game's own folders: portal2, its DLCs and the update.
		for( fs::directory_iterator folder{ root, error }, end; !error && folder != end; folder.increment( error ) ) {
			const std::string name = path_text( folder->path( ).filename( ) );

			if( !folder->is_directory( error ) || ( !starts_with( name, "portal2" ) && name != "update" ) )
				continue;

			add_run_files( root, folder->path( ), files );
			error.clear( );
		}

		std::sort( files.begin( ), files.end( ) );

		return files;
	}

	// -- the loaded libraries --

	namespace {
		// path's part below folder (both folded), with '/': false when path isn't inside folder.
		bool inside( const std::string& folded, const std::string& folder, const char* path, std::string& below ) {
			if( folder.empty( ) || folded.size( ) <= folder.size( ) + 1 )
				return false;

			if( folded.compare( 0, folder.size( ), folder ) != 0 || folded[ folder.size( ) ] != '/' )
				return false;

			below = std::string( path ).substr( folder.size( ) + 1 );
			forward_slashes( below );

			return true;
		}

		// a library the mods or the client registered by name; empty without one.
		std::string registered_name( const classify_t& where, const std::string& folded ) {
			if( folded == where.m_client_library )
				return stamp::client_name;

			const auto name = where.m_names.find( folded );

			return name != where.m_names.end( ) ? name->second : std::string{ };
		}

		// the client's own library, or a native mod's.
		bool registered( const classify_t& where, const std::string& folded ) {
			return folded == where.m_client_library ||
			       std::find( where.m_mods.begin( ), where.m_mods.end( ), folded ) != where.m_mods.end( );
		}
	}

	bool classify( const classify_t& where, const char* path, bool server_plugin, stamp_module_t& out ) {
		if( !path || !path[ 0 ] )
			return false;

		// its file name, unless it turns out to be in a folder we know.
		const std::string folded = fold_path( path );
		const std::size_t slash  = folded.rfind( '/' );

		out        = { };
		out.m_path = path;
		out.m_file = std::string( path ).substr( slash == std::string::npos ? 0 : slash + 1 );

		if( server_plugin ) {
			out.m_kind = stamp::kind_server_plugin;
			return true;
		}

		if( registered( where, folded ) ) {
			out.m_kind = stamp::kind_registered;
			out.m_name = registered_name( where, folded );
			return true;
		}

		// anything else the client loads from its own folder (the bundled DXVK, helper libraries): part of the
		// client, under no name, by its path in that folder.
		const std::size_t client_slash = where.m_client_library.rfind( '/' );

		if( client_slash != std::string::npos &&
		    inside( folded, where.m_client_library.substr( 0, client_slash ), path, out.m_file ) ) {
			out.m_kind = stamp::kind_registered;
			return true;
		}

		// the game's own binaries, by their path in its folder: a demo never carries where the player installed
		// the game.
		if( !inside( folded, where.m_game_root, path, out.m_file ) )
			return false;

		out.m_kind = stamp::kind_first_party;

		return true;
	}
}
