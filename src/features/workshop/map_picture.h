#pragma once

#include "render/ui_image.h"

#include <cstddef>
#include <cstdint>
#include <string>

// a workshop map's picture as a background, behind the Workshop page and the loading screen
// (menus/chamber_backdrop.h).
namespace p2sr::workshop {
	// as wide as a chamber's. a smaller picture stays as small as it is.
	inline constexpr std::int32_t behind_width{ 1920 };

	// one less wide than this shows its pixels on a large screen, so it is softened.
	inline constexpr std::int32_t sharp_width{ 1600 };

	// a picture from Steam's servers, or saved beside a map. a larger one isn't shown: a load has no time for it.
	inline constexpr std::size_t  max_picture_size{ 4 * 1024 * 1024 };
	inline constexpr std::int32_t max_picture_side{ 2560 };

	// the picture cut to 16:9. a stranger's may be all white, so what is light in it is dimmed: the text over it reads as
	// well as over a chamber's.
	image_t picture_behind( const image_t& picture );

	// the same of a picture's file. false for anything that can't be shown.
	bool read_behind( const std::string& file, image_t& behind );

	// the same of the picture saved beside a map, "workshop/<number>/<file>" as a load names it: in the game's folder,
	// or in the client's own. false without one that can be shown. it reads the disk, once for each load.
	bool read_picture_behind( const std::string& game_folder, const std::string& own_folder, const char* map,
	                          image_t& behind );

	// puts a picture just fetched in the place of the one saved beside the client's own copy of the map, which an older
	// version saved too small for a background. nothing happens without a saved one.
	void replace_saved_picture( const std::string& own_folder, std::uint64_t number, const std::string& file );

	// hands a premultiplied picture to the UI under a name that is never used again, and takes it back. source is empty
	// without one.
	void add_picture( image_t picture, char ( &source )[ 48 ] );
	void remove_picture( const char* source );
}
