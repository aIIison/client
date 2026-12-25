#pragma once

#include "render/ui_image.h"

#include <cstddef>
#include <cstdint>
#include <string>

// a workshop map's picture as a background: small and blurred, for the Workshop page and the loading screen
// (menus/chamber_backdrop.h).
namespace p2sr::workshop {
	inline constexpr std::int32_t behind_width{ 256 };
	inline constexpr std::int32_t behind_height{ 144 };

	// what shows for a map without a picture: this chamber's, a calm one in greys and blues.
	inline constexpr const char* plain_chamber{ "sp_a4_tb_catch" };

	// a picture beside a map, as Steam's own servers may have it. the limits hold for what is read during a load: a
	// larger one isn't shown.
	inline constexpr std::size_t  max_saved_size{ 4 * 1024 * 1024 };
	inline constexpr std::int32_t max_saved_side{ 2560 };

	// the picture cut to 16:9, shrunk and blurred. a stranger's may be all white, so what is light in it is dimmed: the
	// text over it reads as well as over a chamber's.
	image_t picture_behind( const image_t& picture );

	// the same of the picture saved beside a map, "workshop/<number>/<file>" as a load names it: in the game's folder,
	// or in the client's own. false without one that can be shown. it reads the disk, once for each load.
	bool read_picture_behind( const std::string& game_folder, const std::string& own_folder, const char* map,
	                          image_t& behind );

	// hands a picture to the UI under a name that is never used again, and takes it back. source is empty without one.
	void add_picture( const image_t& picture, char ( &source )[ 48 ] );
	void remove_picture( const char* source );
}
