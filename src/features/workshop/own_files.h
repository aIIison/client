#pragma once

#include <cstdint>
#include <string>

// the files of the client's own workshop maps, in a folder that holds maps/workshop/<number>/<file>.bsp with its picture,
// and, while one downloads, downloading/<number>_<download>.part. it all touches the disk, so on a worker; only the names
// don't.
namespace p2sr::workshop {
	// what a download has free on the disk before it starts: Steam keeps a copy of its own.
	inline constexpr std::uint64_t copies_of_a_map{ 2 };

	// the map as the game starts it, "workshop/<number>/<file>", for the file name Steam gives. that comes from a
	// stranger: only its last part counts, and only letters, digits, '_' and '-' stay as they are.
	std::string own_map_name( std::uint64_t number, const std::string& steam_file );

	// where Steam writes a download to. each has a file of its own, as Steam may still write a cancelled one's.
	std::string part_file( const std::string& folder, std::uint64_t number, std::uint32_t download );

	// where the picture of a map that downloads waits for it.
	std::string part_picture( const std::string& folder, std::uint64_t number );

	// deletes what is left of earlier downloads, makes the folders and looks for room. null, or why it can't start.
	const char* prepare_download( const std::string& folder, std::uint64_t size );

	struct finished_file_t {
		std::string   m_folder;
		std::string   m_part;     // part_file's
		std::string   m_map;      // own_map_name's
		std::uint64_t m_item{ };  // its page on the Workshop, which its picture is named after; 0 while unknown
		std::uint64_t m_size{ };  // what the file has to have; 0 when Steam didn't say
		std::uint64_t m_limit{ };
		std::string   m_playing;  // the map the game is in: it stays
	};

	// checks what Steam wrote, puts it in its place with its picture, if there is one, and makes room for it. null, or
	// why it was thrown away.
	const char* finish_download( const finished_file_t& file );

	// deletes what downloads left behind.
	void clear_downloads( const std::string& folder );

	// deletes the maps not played for longest until all fit in limit bytes, but neither of these two.
	void keep_within( const std::string& folder, std::uint64_t limit, const std::string& added, const std::string& playing );

	// deletes one of these maps, "workshop/<number>/<file>", with its picture, and their folder unless it holds anything
	// else. false when the map is still there.
	bool delete_map( const std::string& folder, const std::string& map );

	// a map's date is when it was last played, or downloaded: Steam dates every file to 1980. a map that isn't there is
	// left alone.
	void mark_played( const std::string& folder, const std::string& map );
}
