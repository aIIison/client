#pragma once

#include "ui.h"

#include <algorithm>
#include <cstddef>

// the toasts in the bottom-right corner (ui_backend.cpp shows them): how long
// each kind stays, how many show at once, how tall each one's slot is and how
// high the stack sits, so it clears the HUD's elements in that corner and a
// screen's .footer, .hints and backdrop caption.
namespace p2sr::toast_stack {
	constexpr std::size_t max_shown{ 3 };         // a fourth makes the oldest leave
	constexpr float       margin_dp{ 40.0f };     // from the right and bottom edges
	constexpr float       width_dp{ 420.0f };     // the column the stack fills
	constexpr float       clearance_dp{ 16.0f };  // between the stack and what it clears
	constexpr float       move_seconds{ 0.2f };   // a toast growing in or folding away, the stack moving; the theme's medium motion
	constexpr double      fade_seconds{ 0.2 };    // a toast fading out: the theme's .toast transition

	// how long a toast stays before it fades: errors longest, so they can be
	// read, warnings longer than news.
	constexpr double seconds( toast_t kind ) noexcept {
		return kind == toast_t::error ? 8.0 : kind == toast_t::warning ? 6.0
		                                                               : 4.0;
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
	constexpr float clear( float bottom, const box_t& box, float screen_width, float screen_height, float dp ) noexcept {
		const float column  = screen_width - ( margin_dp + width_dp ) * dp;
		const bool  reaches = box.m_width > 0.0f && box.m_height > 0.0f && box.m_x + box.m_width > column && box.m_y + box.m_height > screen_height * 0.75f;
		return reaches ? std::max( bottom, screen_height - box.m_y + clearance_dp * dp ) : bottom;
	}
}
