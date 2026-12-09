#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// the custom crosshair and quickhud's shapes (#774): lists of axis-aligned
// rects in whole pixels around the screen's centre pixel, which the
// overlay draws (engine/world_draw.h, add_screen_rect) and the settings'
// preview rasterizes. Pure, for the tests.
namespace p2sr::crosshair {
	// one rect: x and y its top-left corner in pixels from the centre pixel
	// (which covers 0 to 1), width and height in pixels, its colour
	// 0xAARRGGBB, and a key that stays with the same part of the shape from
	// one build to the next, so the overlay tweens a colour change instead
	// of popping it.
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
	inline constexpr std::int32_t quickhud_reach{ 16 };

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

	// the crosshair's options, in pixels as drawn at scale 1.
	struct crosshair_options_t {
		crosshair_style_t m_style{ crosshair_style_t::classic };
		std::int32_t      m_size{ 6 };       // each arm's length
		std::int32_t      m_gap{ 3 };        // from the centre pixel to an arm
		std::int32_t      m_thickness{ 2 };  // the arms' and dot's width
		std::int32_t      m_outline{ 1 };    // a black border this wide round each part; 0 for none
		bool              m_centre_dot{ };   // a dot on the centre too (always, in the dot style)
		std::uint32_t     m_colour{ 0xFFFFFFFFu };
	};

	enum class quickhud_style_t : std::uint8_t {
		brackets,  // a bracket each side, the stock look
		bars,      // a bar each side
		squares,   // a small square each side
	};

	// the quickhud's options.
	struct quickhud_options_t {
		bool             m_hidden{ };  // no quickhud at all, the stock brackets neither (#953)
		quickhud_style_t m_style{ quickhud_style_t::brackets };
		std::uint32_t    m_blue{ 0xFF40A0FFu };
		std::uint32_t    m_orange{ 0xFFFFA020u };
	};

	// what the quickhud shows: the held portal gun, which portals it can
	// fire and which are placed.
	struct quickhud_state_t {
		bool m_held{ };
		bool m_can_fire[ 2 ]{ };  // blue, orange
		bool m_placed[ 2 ]{ };

		bool operator==( const quickhud_state_t& other ) const noexcept {
			return m_held == other.m_held && m_can_fire[ 0 ] == other.m_can_fire[ 0 ] && m_can_fire[ 1 ] == other.m_can_fire[ 1 ] &&
			       m_placed[ 0 ] == other.m_placed[ 0 ] && m_placed[ 1 ] == other.m_placed[ 1 ];
		}
		bool operator!=( const quickhud_state_t& other ) const noexcept {
			return !( *this == other );
		}
	};

	// a length scaled to whole pixels: at least minimum for a length that
	// isn't 0.
	std::int32_t scaled_pixels( std::int32_t value, float scale, std::int32_t minimum = 1 ) noexcept;

	// the crosshair at scale into out (emptied first): each part's outline
	// first, then the part.
	void crosshair_rects( const crosshair_options_t& options, float scale, rect_list_t& out ) noexcept;

	// the quickhud at scale into out (emptied first): nothing while it is
	// hidden or no portal gun is held; a side for each portal the gun can fire, filled
	// while that portal is placed and an outline while it isn't. brackets
	// show an unplaced portal at a third of its alpha.
	void quickhud_rects( const quickhud_options_t& options, const quickhud_state_t& state, float scale, rect_list_t& out ) noexcept;

	// "#RRGGBB" or "RRGGBB" (either case) as 0xFFRRGGBB; false, out
	// unchanged, for anything else.
	bool parse_colour( const char* text, std::uint32_t& out ) noexcept;

	// the colour with its alpha replaced: 0 to 255.
	std::uint32_t with_alpha( std::uint32_t colour, std::int32_t alpha ) noexcept;

	// rects drawn over rgba (side by side pixels, straight alpha, rows top
	// first), the centre pixel at side / 2 each way; what falls outside is
	// cut.
	void rasterize( const rect_list_t& rects, std::int32_t side, std::uint8_t* rgba ) noexcept;
}
