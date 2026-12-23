// the held folders, and the look-up of a path in them.
#include "held_files.h"

#include "text.h"

#include <algorithm>
#include <filesystem>
#include <mutex>
#include <utility>

namespace p2sr {
	namespace {
		// a held folder's files by their folded path.
		using folder_t = std::map< std::string, std::shared_ptr< const std::string > >;

		std::mutex                        g_mutex;
		std::map< std::string, folder_t > g_folders;

		// one spelling for every way to write a path: '/' between its parts, no "..", and no case, which Windows
		// ignores too.
		std::string folded( const std::string& path ) {
			std::string text = lowercase( path );
			std::replace( text.begin( ), text.end( ), '\\', '/' );

			return std::filesystem::u8path( text ).lexically_normal( ).generic_u8string( );
		}
	}

	void hold_ui_files( const std::string& folder, held_files_t files ) {
		folder_t held;

		for( auto& [ path, bytes ] : files )
			held.emplace( folded( path ), std::make_shared< const std::string >( std::move( bytes ) ) );

		const std::lock_guard lock{ g_mutex };
		g_folders[ folded( folder ) + "/" ] = std::move( held );
	}

	void release_ui_files( const std::string& folder ) {
		const std::lock_guard lock{ g_mutex };
		g_folders.erase( folded( folder ) + "/" );
	}

	bool held_ui_file( const std::string& path, std::shared_ptr< const std::string >& bytes ) {
		const std::string     wanted = folded( path );
		const std::lock_guard lock{ g_mutex };

		for( const auto& [ folder, files ] : g_folders ) {
			if( wanted.compare( 0, folder.size( ), folder ) != 0 )
				continue;

			const auto file = files.find( wanted.substr( folder.size( ) ) );
			bytes           = file == files.end( ) ? nullptr : file->second;

			return true;
		}

		return false;
	}
}
