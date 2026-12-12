#pragma once

#include "config.h"
#include "feature_table.h"

#include <cstddef>
#include <cstdint>
#include <string>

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

	// an element's settings from when the HUD had one layout for every
	// mode, hud_<id>_visible, _anchor, _x and _y (HudRegistry::add): kept
	// only to move what they hold into the layouts (#336), so the Settings
	// list leaves them out.
	bool single_layout_setting( const char* name ) noexcept;

	// the inputs element's shortest press from before it was the element's
	// option (#787): kept only to move a player's value into the layouts,
	// so the Settings list leaves it out too.
	inline constexpr const char* old_inputs_hold_setting{ "hud_inputs_hold" };

	// an element's place: the anchor and the offset, fractions of the screen.
	struct layout_t {
		anchor_t m_anchor{ anchor_t::top_left };
		float    m_x{ };
		float    m_y{ };
	};

	// the HUD layouts (#336): one per mode, each with its own elements
	// shown and their places. coop challenge mode is challenge mode.
	enum class layout_id_t : std::int32_t {
		challenge_mode,
		fullgame,
		practice,
		count
	};

	inline constexpr std::size_t layout_count{ static_cast< std::size_t >( layout_id_t::count ) };

	inline constexpr std::uint32_t layout_bit( layout_id_t layout ) noexcept {
		return 1u << static_cast< std::uint32_t >( layout );
	}

	// the stored names ("cm", "fullgame", "practice") and the labels the
	// editor shows; null for an unknown layout. layout_named is false for
	// an unknown name.
	const char* layout_name( layout_id_t layout ) noexcept;
	const char* layout_label( layout_id_t layout ) noexcept;
	bool        layout_named( const char* name, layout_id_t& layout ) noexcept;

	// the layout a mode uses: practice whenever practice mode is on, else
	// challenge mode while the map is played in challenge mode (in coop
	// too), else fullgame.
	layout_id_t choose_layout( run_mode_t mode, bool challenge_mode ) noexcept;

	// an element in one layout: where it sits and whether it shows.
	struct placement_t {
		layout_t m_layout{ };
		bool     m_visible{ true };
	};

	bool same_placement( const placement_t& a, const placement_t& b ) noexcept;

	// a placement as one layout's setting holds it: "1 top_right -0.025 0.044".
	// parse_placement is false, and leaves placement alone, for anything else.
	std::string format_placement( const placement_t& placement );
	bool        parse_placement( const char* text, placement_t& placement );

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
	// shares of the screen height (40 and 8 of 900 pixels), like the stored
	// layouts' positions, so a layout lands in the same place at any
	// Interface scale.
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

	// a box resized by a handle at its bottom-right corner held at x, y
	// (#875), its top-left corner staying put. it keeps its shape (the size
	// option is one scale), so the edge farther past the pointer follows it,
	// and a right or bottom edge within distance pixels of a target line
	// (snap_box's targets) moves onto it, the other edge with it. the scale
	// stays between least and most of the box's, and the box on the screen.
	// the guides are what the final box lines up with; distance 0 snaps
	// nothing and shows no guides.
	snap_t snap_resize( const box_t& box, float x, float y, float least, float most, const box_t* others, std::size_t other_count, float screen_width, float screen_height, float margin,
	                    float distance ) noexcept;
}
