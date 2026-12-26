#include "map_files.h"

#include "demo_files/map_io.h"
#include "folders.h"
#include "game_state.h"
#include "text.h"
#include "workshop_map.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string_view>
#include <system_error>
#include <utility>

namespace p2sr::workshop {
	namespace {
		namespace fs = std::filesystem;

		constexpr const char* digits{ "0123456789" };

		bool plain_letter( char letter ) noexcept {
			return letter_or_digit( letter ) || letter == '_' || letter == '-';
		}
	}

	bool plain_map_name( const char* map ) noexcept {
		// the game cuts a longer one.
		if( !workshop_map( map ) || std::strlen( map ) >= max_map_name )
			return false;

		const char* const number = map + std::strlen( "workshop/" );
		const std::size_t length = std::strspn( number, digits );

		if( length == 0 || number[ length ] != '/' )
			return false;

		const std::string_view file = number + length + 1;
		return !file.empty( ) && std::all_of( file.begin( ), file.end( ), plain_letter );
	}

	std::uint64_t map_number( const char* map ) noexcept {
		if( starts_without_case( map, "maps/" ) )
			map += std::strlen( "maps/" );

		return workshop_map( map ) ? std::strtoull( map + std::strlen( "workshop/" ), nullptr, 10 ) : 0;
	}

	// Downloads use .bsp, but an existing file may have another spelling of the extension.
	fs::path map_path( const std::string& folder, const std::string& map ) {
		const fs::path  expected = fs::u8path( folder ) / "maps" / fs::u8path( map + ".bsp" );
		std::error_code error;
		if( fs::exists( expected, error ) )
			return expected;

		fs::directory_iterator entry{ expected.parent_path( ), error };
		for( const fs::directory_iterator end; !error && entry != end; entry.increment( error ) ) {
			const fs::path& file = entry->path( );
			if( file.stem( ) == expected.stem( ) && equal_without_case( path_text( file.extension( ) ), ".bsp" ) )
				return file;
		}

		return expected;
	}

	bool map_is_here( const std::string& game_root, const std::string& own_folder, const char* map ) {
		if( !plain_map_name( map ) )
			return false;

		if( !demos::map_file( game_root, map ).empty( ) )
			return true;

		std::error_code error;
		return !own_folder.empty( ) &&
		       fs::is_regular_file( map_path( own_folder, map ), error );
	}

	namespace {
		// a file or folder name that is a number and nothing else; 0 when it isn't one.
		std::uint64_t read_number( const std::string& text ) {
			return text.size( ) <= 20 && all_digits( text ) ? std::strtoull( text.c_str( ), nullptr, 10 ) : 0;
		}

		// the game saves an item's picture as "thumb<item>.jpg".
		std::uint64_t picture_item( const fs::path& file ) {
			const std::string name = path_text( file.stem( ) );

			return starts_with( name, "thumb" ) ? read_number( name.substr( std::strlen( "thumb" ) ) ) : 0;
		}

		// the map in the folder of one number; without a file when there is none.
		found_map_t read_map_folder( const fs::path& folder ) {
			const std::string number = path_text( folder.filename( ) );
			std::error_code   error;
			found_map_t       map;

			map.m_number = read_number( number );
			if( map.m_number == 0 )
				return map;

			fs::directory_iterator entry{ folder, error };

			for( const fs::directory_iterator end; !error && entry != end; entry.increment( error ) ) {
				const fs::path& path = entry->path( );

				if( const std::uint64_t item = picture_item( path ) )
					map.m_item = item;

				const std::string name = "workshop/" + number + "/" + path_text( path.stem( ) );

				if( !equal_without_case( path_text( path.extension( ) ), ".bsp" ) || !plain_map_name( name.c_str( ) ) )
					continue;

				std::error_code no_size;
				const auto      size = entry->file_size( no_size );

				map.m_file = name;
				map.m_path = path_text( path );
				map.m_size = no_size ? 0 : static_cast< std::int64_t >( size );
			}

			return map;
		}
	}

	std::string map_of_number( const std::string& folder, std::uint64_t number ) {
		return number ? read_map_folder( fs::u8path( folder ) / "maps/workshop" / std::to_string( number ) ).m_file : std::string{ };
	}

	std::vector< found_map_t > find_map_files( const std::string& folder, const std::atomic_bool& cancel ) {
		std::vector< found_map_t > found;
		std::error_code            error;
		fs::directory_iterator     entry{ fs::u8path( folder ) / "maps/workshop", error };

		for( const fs::directory_iterator end; !error && !cancel && entry != end; entry.increment( error ) ) {
			found_map_t map = read_map_folder( entry->path( ) );

			if( !map.m_path.empty( ) )
				found.push_back( std::move( map ) );
		}

		return found;
	}

	bool picture_file( const fs::path& file ) {
		return picture_item( file ) != 0 && equal_without_case( path_text( file.extension( ) ), ".jpg" );
	}

	std::string find_picture( const std::string& folder, std::uint64_t number ) {
		std::error_code        error;
		fs::directory_iterator entry{ fs::u8path( folder ) / "maps/workshop" / std::to_string( number ), error };

		for( const fs::directory_iterator end; !error && entry != end; entry.increment( error ) ) {
			if( picture_file( entry->path( ) ) )
				return path_text( entry->path( ) );
		}

		return { };
	}

	bool read_coop( const std::string& path, bool& coop ) {
		demos::map_io_t map;
		if( !demos::read_map_io( path, map ) )
			return false;

		coop = std::any_of( map.m_entities.begin( ), map.m_entities.end( ), []( const demos::map_io_entity_t& entity ) {
			return equal_without_case( entity.m_class_name, "info_coop_spawn" );
		} );

		return true;
	}
}
