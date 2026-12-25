#include "map_files.h"

#include "demo_files/map_io.h"
#include "game_state.h"
#include "text.h"
#include "workshop_end.h"

#include <cstring>
#include <filesystem>
#include <system_error>

namespace p2sr::workshop {
	namespace {
		namespace fs = std::filesystem;

		constexpr const char* digits{ "0123456789" };
		constexpr const char* plain_letters{ "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-" };
	}

	bool plain_map_name( const char* map ) noexcept {
		// the game cuts a longer one.
		if( !workshop_map( map ) || std::strlen( map ) >= max_map_name )
			return false;

		const char* const number = map + std::strlen( "workshop/" );
		const std::size_t length = std::strspn( number, digits );

		if( length == 0 || number[ length ] != '/' )
			return false;

		const char* const file = number + length + 1;

		return file[ 0 ] && file[ std::strspn( file, plain_letters ) ] == '\0';
	}

	bool map_is_here( const std::string& game_root, const char* map ) {
		return plain_map_name( map ) && !demos::map_file( game_root, map ).empty( );
	}

	std::string find_map_file( const std::string& game_root, std::uint64_t number ) {
		if( game_root.empty( ) )
			return { };

		const std::string folder = "workshop/" + std::to_string( number );
		std::error_code   error;

		fs::directory_iterator file{ fs::u8path( game_root ) / "portal2/maps" / folder, error };

		for( const fs::directory_iterator end; !error && file != end; file.increment( error ) ) {
			const fs::path&   path = file->path( );
			const std::string name = folder + "/" + path.stem( ).u8string( );

			if( equal_without_case( path.extension( ).u8string( ), ".bsp" ) && plain_map_name( name.c_str( ) ) )
				return name;
		}

		return { };
	}
}
