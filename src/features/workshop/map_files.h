#pragma once

#include <cstdint>
#include <string>

// the workshop maps in the game's folder, where the stock game keeps the ones it downloaded:
// maps/workshop/<number>/<file>.bsp.
namespace p2sr::workshop {
	// a map's name as the game starts it, "workshop/<number>/<file>", in letters that are one word of a console command.
	bool plain_map_name( const char* map ) noexcept;

	// such a name whose file is there.
	bool map_is_here( const std::string& game_root, const char* map );

	// the name of the map with this number; empty when it isn't there.
	std::string find_map_file( const std::string& game_root, std::uint64_t number );
}
