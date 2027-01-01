#pragma once

#include "blake3.h"
#include "crosshair_shapes.h"
#include "render/ui_image.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

// the custom crosshair's and quickhud's pictures: PNG files the player puts in <user data>/crosshairs. a crosshair
// picture is one file there, a quickhud picture set a folder with one per side and state (set_files). scanning and
// loading touch the disk, so never per frame. plain functions, for the tests.
namespace p2sr::crosshair {
	// the folder in the user data folder.
	inline constexpr const char* pictures_folder{ "crosshairs" };

	// the choice that draws the shapes instead of a picture; it is each
	// picture setting's default.
	inline constexpr const char* shapes_choice{ "shapes" };

	// how many files and sets a scan lists, and their names' longest length.
	inline constexpr std::size_t max_pictures{ 24 };
	inline constexpr std::size_t max_picture_name{ 47 };

	// a picture's largest side, in pixels (ui_images.h, max_ui_image_side),
	// and its file's largest size.
	inline constexpr std::int32_t max_picture_side{ 256 };
	inline constexpr std::size_t  max_picture_bytes{ 4 * 1024 * 1024 };

	// a picture set's files, by side (0 blue, 1 orange) and state (0 not
	// placed, 1 placed).
	inline constexpr const char* set_files[ 2 ][ 2 ]{
	    { "blue_empty.png", "blue_placed.png" },
	    { "orange_empty.png", "orange_placed.png" },
	};

	// the longest line about what a scan left out: a Settings row's note.
	inline constexpr std::size_t max_left_out_text{ 159 };

	// the names a scan found, sorted, without their ".png", and a line naming the ones it left out, with the reason:
	// "Not listed: set2 (blue_empty.png is missing)". those it has no room for are counted; "" with none.
	struct picture_names_t {
		std::array< std::array< char, max_picture_name + 1 >, max_pictures > m_names{ };
		std::size_t                                                          m_count{ };
		std::string                                                          m_left_out;

		bool operator==( const picture_names_t& other ) const noexcept;
		bool operator!=( const picture_names_t& other ) const noexcept {
			return !( *this == other );
		}
	};

	// why name (without ".png") can't be listed; "" when it can: 1 to max_picture_name letters, digits, spaces, '-',
	// '_' or '.', not starting with '.' or a space, and not "shapes". so a setting's file names stay plain text.
	const char* name_problem( const std::string& name ) noexcept;

	// the crosshair pictures (*.png files, the extension in any case) and
	// the picture sets (folders holding every set_files) in folder, each
	// sorted and at most max_pictures; empty for a folder that isn't there.
	void scan_pictures( const std::string& folder, picture_names_t& files, picture_names_t& sets );

	enum class picture_error_t : std::uint8_t {
		none,
		unreadable,  // missing, or can't be read
		not_png,     // not a PNG file, or a broken one
		too_large,   // over max_picture_side a side, or max_picture_bytes
	};

	// a short reason for a toast: "isn't a PNG file", ...
	const char* picture_error_text( picture_error_t error ) noexcept;

	// the crosshair picture called name, as its file in folder is called: the extension can be in any case. name and
	// ".png" when it isn't there.
	std::string picture_file( const std::string& folder, const std::string& name );

	// the PNG file at path as straight-alpha RGBA (what add_ui_image takes), and the BLAKE3 of the bytes it was decoded
	// from: a demo says by it which picture was drawn, whatever the file becomes.
	picture_error_t load_picture( const std::string& path, image_t& out, blake3_digest_t* digest = nullptr );

	// where a picture goes: its top-left corner in pixels from the centre
	// pixel's top-left corner, and its size, all whole pixels.
	struct picture_place_t {
		std::int32_t m_left;
		std::int32_t m_top;
		std::int32_t m_width;
		std::int32_t m_height;
	};

	// a picture width by height at scale, centred on the centre pixel.
	picture_place_t centred_place( std::int32_t width, std::int32_t height, float scale ) noexcept;

	// a quickhud side's picture (side 0 blue, on the left; 1 orange, on the
	// right) at scale: its inner edge quickhud_reach from the centre pixel,
	// centred up and down.
	picture_place_t side_place( int side, std::int32_t width, std::int32_t height, float scale ) noexcept;

	// a crosshair picture's layer: where it goes and the colour it is
	// multiplied by, 0xAARRGGBB.
	struct picture_layer_t {
		picture_place_t m_place;
		std::uint32_t   m_tint;
	};

	// the most layers a crosshair picture has: eight for the outline, one
	// for the picture.
	inline constexpr std::size_t max_picture_layers{ 9 };

	// a crosshair picture at scale into out (max_picture_layers of them), in drawing order: with an outline, eight
	// black copies moved its width each way, then the picture, tinted by the crosshair's colour, options.m_pixels
	// across (its own width while that is 0). how many layers there are.
	std::size_t crosshair_picture_layers( std::int32_t width, std::int32_t height, const crosshair_options_t& options,
	                                      float scale, picture_layer_t* out ) noexcept;

	// a picture's straight-alpha RGBA and its size.
	struct picture_pixels_t {
		const std::uint8_t* m_pixels;
		std::int32_t        m_width;
		std::int32_t        m_height;
	};

	// a picture width by height pixels large, its pixels mixed as the renderer mixes them when it filters: the preview's,
	// where draw_picture would take the nearest pixel.
	image_t filtered_picture( const picture_pixels_t& picture, std::int32_t width, std::int32_t height );

	// a picture multiplied by tint (0xAARRGGBB) and drawn over rgba (side by side pixels) at
	// place, the centre pixel at side / 2 each way, nearest pixel when scaled; what falls outside is cut. the
	// preview's counterpart of rasterize.
	void draw_picture( const picture_pixels_t& picture, const picture_place_t& place, std::int32_t side,
	                   std::uint8_t* rgba, std::uint32_t tint = 0xFFFFFFFFu ) noexcept;
}
