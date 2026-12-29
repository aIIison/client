#pragma once

#include "ui.h"

#include <algorithm>
#include <cstddef>

// the numbers of the toasts in the bottom-right corner (ui_backend_toasts.cpp shows them): how long
// each stays, how many show at once, and where the stack sits to clear what is in that corner.
namespace p2sr::toast_stack {
	inline constexpr std::size_t max_shown{ 3 };         // a fourth makes the oldest leave
	inline constexpr float       margin_dp{ 40.0f };     // from the right and bottom edges
	inline constexpr float       width_dp{ 420.0f };     // the column the stack fills
	inline constexpr float       clearance_dp{ 16.0f };  // between the stack and what it clears

	// a toast growing in or folding away, and the stack moving: the theme's medium motion.
	inline constexpr float move_seconds{ 0.2f };

	// a toast fading out: the theme's .toast transition.
	inline constexpr double fade_seconds{ 0.2 };

	// how long a toast stays before it fades: errors longest, so they can be
	// read, warnings longer than news.
	constexpr double seconds( toast_t kind ) noexcept {
		switch( kind ) {
		case toast_t::error:
			return 8.0;
		case toast_t::warning:
			return 6.0;
		default:
			return 4.0;
		}
	}

	// a slot's height follows its toast's, which changes when the text wraps
	// differently or the dp changes with the screen's size: refit when they
	// differ by half a pixel or more.
	constexpr bool refit( float slot, float toast ) noexcept {
		return slot - toast >= 0.5f || toast - slot >= 0.5f;
	}

	// a box on the screen, in pixels from the top left.
	struct box_t {
		float m_x;
		float m_y;
		float m_width;
		float m_height;
	};

	// the stack's bottom offset in pixels, raised from bottom when needed to
	// clear box: one that reaches into the stack's column and into the
	// screen's bottom quarter. start from margin_dp * dp and fold in every box.
	constexpr float clear( float bottom, const box_t& box, float screen_width, float screen_height,
	                       float dp ) noexcept {
		// an empty box is in nobody's way.
		if( box.m_width <= 0.0f || box.m_height <= 0.0f )
			return bottom;

		// does it reach into the stack's column, near the bottom?
		const float column    = screen_width - ( margin_dp + width_dp ) * dp;
		const bool  in_column = box.m_x + box.m_width > column;
		const bool  low       = box.m_y + box.m_height > screen_height * 0.75f;
		if( !in_column || !low )
			return bottom;

		return std::max( bottom, screen_height - box.m_y + clearance_dp * dp );
	}

	// whether box is a panel along the screen's right side, an editor's: the stack stands beside it, not above.
	constexpr bool tall( const box_t& box, float screen_width, float screen_height ) noexcept {
		return box.m_x > screen_width * 0.5f && box.m_x < screen_width && box.m_height > screen_height * 0.5f;
	}

	// the stack's right offset in pixels, moved from right when needed to stand beside such a panel.
	constexpr float beside( float right, const box_t& box, float screen_width, float dp ) noexcept {
		return std::max( right, screen_width - box.m_x + clearance_dp * dp );
	}
}
