#pragma once

#include "render/ui_image.h"

#include <array>
#include <cstddef>
#include <cstdint>

// the custom crosshair and quickhud's shapes: lists of rects around the screen's centre pixel, which the overlay draws
// (WorldDraw::add_screen_rect) and the settings' preview rasterizes. sizes are pixels and may be fractions of one: a
// rect's edge pixels show as much as it covers of them. pure, for the tests.
namespace p2sr::crosshair {
	// one rect: x and y its top-left corner in pixels from the centre pixel (which covers 0 to 1), width and height in
	// pixels, its colour 0xAARRGGBB, and a key that stays with the same part of the shape from one build to the next,
	// so the overlay tweens a colour change instead of popping it.
	struct rect_t {
		float         m_x;
		float         m_y;
		float         m_width;
		float         m_height;
		std::uint32_t m_colour;
		std::uint32_t m_key;
	};

	// how far each side of the quickhud keeps from the centre pixel, in
	// pixels at scale 1; a picture set's sides keep the same distance.
	inline constexpr float quickhud_reach{ 16.0f };

	// enough for every style with its outline.
	inline constexpr std::size_t max_rects{ 32 };

	struct rect_list_t {
		std::array< rect_t, max_rects > m_rects{ };
		std::size_t                     m_count{ };

		// false when the list is full.
		bool add( const rect_t& rect ) noexcept;
	};

	enum class crosshair_style_t : std::uint8_t {
		classic,  // four arms around a gap
		t_shape,  // the arms but the top one
		dot,      // the centre dot only
	};

	// how lengths and pictures are scaled to the screen.
	enum class scaling_t : std::uint8_t {
		smooth,  // fractions of a pixel kept and drawn soft at the edges; pictures filtered
		point,   // every length rounded to whole pixels; pictures nearest pixel
	};

	// the crosshair's options, in pixels as drawn at scale 1.
	struct crosshair_options_t {
		crosshair_style_t m_style{ crosshair_style_t::classic };
		float             m_size{ 6.0f };       // each arm's length
		float             m_gap{ 3.0f };        // from the centre pixel to an arm
		float             m_thickness{ 2.0f };  // the arms' and dot's width
		float             m_outline{ 1.0f };    // a black border this wide round each part; 0 for none
		bool              m_centre_dot{ };      // a dot on the centre too (always, in the dot style)
		std::uint32_t     m_colour{ 0xFFFFFFFFu };
		scaling_t         m_scaling{ scaling_t::smooth };
		float             m_pixels{ };  // a crosshair picture's width; 0: its own
	};

	enum class quickhud_style_t : std::uint8_t {
		brackets,  // a bracket each side, the stock look
		bars,      // a bar each side
		squares,   // a small square each side
	};

	// the quickhud's options.
	struct quickhud_options_t {
		quickhud_style_t m_style{ quickhud_style_t::brackets };
		std::uint32_t    m_blue{ 0xFF40A0FFu };
		std::uint32_t    m_orange{ 0xFFFFA020u };
		scaling_t        m_scaling{ scaling_t::smooth };
	};

	// what the quickhud shows: the held portal gun, which portals it can
	// fire and which are placed.
	struct quickhud_state_t {
		bool m_held{ };
		bool m_can_fire[ 2 ]{ };  // blue, orange
		bool m_placed[ 2 ]{ };

		bool operator==( const quickhud_state_t& other ) const noexcept {
			const bool same_blue   = m_can_fire[ 0 ] == other.m_can_fire[ 0 ] && m_placed[ 0 ] == other.m_placed[ 0 ];
			const bool same_orange = m_can_fire[ 1 ] == other.m_can_fire[ 1 ] && m_placed[ 1 ] == other.m_placed[ 1 ];

			return m_held == other.m_held && same_blue && same_orange;
		}

		bool operator!=( const quickhud_state_t& other ) const noexcept {
			return !( *this == other );
		}
	};

	// a length scaled to whole pixels: at least minimum for a length that
	// isn't 0.
	std::int32_t scaled_pixels( float value, float scale, std::int32_t minimum = 1 ) noexcept;

	// a length at scale as scaling draws it: as it is when smooth, else
	// scaled_pixels; 0 for a length that isn't above 0.
	float scaled_length( float value, float scale, scaling_t scaling, std::int32_t minimum = 1 ) noexcept;

	// the crosshair at scale into out (emptied first): each part's outline
	// first, then the part.
	void crosshair_rects( const crosshair_options_t& options, float scale, rect_list_t& out ) noexcept;

	// the quickhud at scale into out (emptied first): nothing while no portal gun is held; a side for
	// each portal the gun can fire, filled while that portal is placed and an outline while it isn't. brackets show an
	// unplaced portal at a third of its alpha.
	void quickhud_rects( const quickhud_options_t& options, const quickhud_state_t& state, float scale,
	                     rect_list_t& out ) noexcept;

	// a colour setting's text (util/colour.h's parse_hex_colour: "#RRGGBB", with two more digits for its alpha,
	// "#RRGGBBAA", or the short "#RGB" and "#RGBA"; the '#' optional, either case) as 0xAARRGGBB, alpha 0xFF when it
	// has none; false, out unchanged, for anything else.
	bool parse_colour( const char* text, std::uint32_t& out ) noexcept;

	// where a pixel starts in an RGBA image width pixels wide.
	inline std::size_t pixel_offset( std::int32_t x, std::int32_t y, std::int32_t width ) noexcept {
		return ( static_cast< std::size_t >( y ) * static_cast< std::size_t >( width ) +
		         static_cast< std::size_t >( x ) ) *
		       4;
	}

	// -- drawn into an image, for the preview: straight alpha, rows top first, the centre pixel at half its width and height --

	// an image with nothing in it yet.
	image_t clear_image( std::int32_t width, std::int32_t height );

	// a colour over one pixel of an image.
	void blend_colour( std::uint8_t* pixel, const float ( &colour )[ 3 ], float alpha ) noexcept;

	// rects over what the image has: a pixel a rect covers in part at that part of its alpha; what falls outside is cut.
	void rasterize( const rect_list_t& rects, image_t& image ) noexcept;

	// -- the game's own (crosshair_stock.cpp) --

	// its crosshair across: 10 pixels each way of the centre dot (docs/re/crosshair.md).
	inline constexpr float stock_crosshair_pixels{ 21.0f };

	// its crosshair at scale into out (emptied first): a white dot in the centre and one each way, a pixel each at every scale.
	void stock_crosshair_rects( float scale, rect_list_t& out ) noexcept;

	// its portal indicator as it looks at scale, over what the image has: a bracket each side of the centre, the blue one
	// filled as if its portal were placed. nothing at scale 0.
	void rasterize_stock_indicator( float scale, image_t& image ) noexcept;

	// how far that goes from the centre at its stock size, in pixels.
	inline constexpr float stock_indicator_reach{ 43.0f };
}
