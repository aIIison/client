#pragma once

#include "config.h"

#include <cstddef>
#include <cstdint>

// where a HUD element sits, and the HUD layout editor's geometry: anchors,
// snapping with guides, clamping and hit testing. Pure functions on plain
// numbers, so the tests cover them without a UI.
//
// A position is an anchor (a corner, an edge's middle or the centre) plus an
// offset in fractions of the screen: the element's own anchor point sits at
// the screen's anchor point moved by the offset. An element anchored to the
// right keeps its distance from the right edge on any screen, a centred one
// stays centred, whatever its size and the aspect ratio.
namespace p2sr::hud {
	enum class anchor_t : std::int32_t {
		top_left,
		top,
		top_right,
		left,
		center,
		right,
		bottom_left,
		bottom,
		bottom_right,
		count
	};

	inline constexpr std::size_t anchor_count{ static_cast< std::size_t >( anchor_t::count ) };

	// the anchor point as fractions: 0 the left (top) edge, 0.5 the middle, 1 the right (bottom).
	float anchor_x( anchor_t anchor ) noexcept;
	float anchor_y( anchor_t anchor ) noexcept;

	// the stored names ("top_left", ...) and labels ("Top left", ...); null
	// for an unknown anchor. anchor_named is false for an unknown name.
	const char* anchor_name( anchor_t anchor ) noexcept;
	const char* anchor_label( anchor_t anchor ) noexcept;
	bool        anchor_named( const char* name, anchor_t& anchor ) noexcept;

	// every anchor as a choice setting's list, anchor_count entries in anchor_t's order.
	const setting_choice_t* anchor_choices( ) noexcept;

	// an element's placement settings, hud_<id>_anchor, _x and _y
	// (HudRegistry::add): the layout editor sets them, so the Settings list
	// leaves them out (#310).
	bool placement_setting( const char* name ) noexcept;

	// an element's place: the anchor and the offset, fractions of the screen.
	struct layout_t {
		anchor_t m_anchor{ anchor_t::top_left };
		float    m_x{ };
		float    m_y{ };
	};

	// a rectangle in screen pixels, from its top-left corner.
	struct box_t {
		float m_x{ };
		float m_y{ };
		float m_width{ };
		float m_height{ };
	};

	// the element's box for a layout, its size and the screen's.
	box_t layout_box( const layout_t& layout, float width, float height, float screen_width, float screen_height ) noexcept;

	// the layout that puts a box where it is, measured from the given anchor.
	layout_t box_layout( const box_t& box, anchor_t anchor, float screen_width, float screen_height ) noexcept;

	// the anchor a box belongs to: the third of the screen its centre is in,
	// across and down, so a box near the right edge stays there.
	anchor_t nearest_anchor( const box_t& box, float screen_width, float screen_height ) noexcept;

	// the box moved back inside the screen; one larger than the screen keeps
	// its top-left corner on it.
	box_t clamp_box( const box_t& box, float screen_width, float screen_height ) noexcept;

	// the topmost box (the last one in the list) that contains the point;
	// -1 for none. boxes with a zero size are never hit.
	std::int32_t hit_box( const box_t* boxes, std::size_t count, float x, float y ) noexcept;

	// the safe margin from the screen edges and the snapping distance, as
	// shares of the screen height: 40 and 8 pixels at the UI's 900-pixel
	// design height (ui_dp_ratio), so they scale like the elements do.
	inline constexpr float safe_margin_share{ 40.0f / 900.0f };
	inline constexpr float snap_distance_share{ 8.0f / 900.0f };

	// what a guide line lines up with.
	enum class guide_source_t : std::int32_t {
		screen_edge,
		screen_center,
		safe_margin,
		element,
	};

	// one guide line drawn while dragging: a vertical line at x = position,
	// or a horizontal one at y = position, in screen pixels.
	struct guide_t {
		bool           m_vertical{ };
		float          m_position{ };
		guide_source_t m_source{ };
	};

	inline constexpr std::size_t max_guides{ 8 };

	struct snap_t {
		box_t       m_box;  // the box after snapping
		guide_t     m_guides[ max_guides ]{ };
		std::size_t m_guide_count{ };
	};

	// snap a box being dragged: on each axis its nearest edge or centre line
	// within distance pixels of a target line moves onto it. targets are the
	// screen's edges and centre lines, the safe margin inside each edge
	// (margin pixels), and the edges and centres of the other boxes. the
	// guides are every target line the snapped box lines up with. distance 0
	// snaps nothing (Alt while dragging) and shows no guides.
	snap_t snap_box( const box_t& box, const box_t* others, std::size_t other_count, float screen_width, float screen_height, float margin, float distance ) noexcept;
}
