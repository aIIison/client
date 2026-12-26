#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// the files of workshop maps: maps/workshop/<number>/<file>.bsp with the map's picture, thumb<item>.jpg, beside it, in
// the game's folder for the ones the stock game downloaded, and in the user data folder for the client's own. they are
// only read.
namespace p2sr::workshop {
	// a map's name as the game starts it, "workshop/<number>/<file>", in letters that are one word of a console command.
	bool plain_map_name( const char* map ) noexcept;

	// the number in it, also with "maps/" before it, as a load names the map; 0 for any other map.
	std::uint64_t map_number( const char* map ) noexcept;

	// the path with the extension as it is on disk, or the name to use for a new download.
	std::filesystem::path map_path( const std::string& folder, const std::string& map );

	// such a name whose file is there, in the game's folders or in the client's own workshop folder.
	bool map_is_here( const std::string& game_root, const std::string& own_folder, const char* map );

	// the map with this number, "workshop/<number>/<file>", in a folder that holds maps/workshop; empty without one.
	std::string map_of_number( const std::string& folder, std::uint64_t number );

	struct found_map_t {
		std::uint64_t m_number{ };  // the file's own, which the folder is named after
		std::uint64_t m_item{ };    // its page on the Workshop, by the name of the picture beside it; 0 without one
		std::int64_t  m_size{ };    // in bytes
		std::string   m_file;       // "workshop/<number>/<file>"
		std::string   m_path;       // the whole path
	};

	// the maps in a folder that holds maps/workshop. it reads the disk, so on a worker; cancel ends it early.
	std::vector< found_map_t > find_map_files( const std::string& folder, const std::atomic_bool& cancel );

	// whether a file is the picture beside a map, by its name.
	bool picture_file( const std::filesystem::path& file );

	// the picture beside the map of this number, in a folder that holds maps/workshop; empty without one.
	std::string find_picture( const std::string& folder, std::uint64_t number );

	// whether the map is for two players, by its entities. false when the file isn't a map. on a worker too.
	bool read_coop( const std::string& path, bool& coop );
}
