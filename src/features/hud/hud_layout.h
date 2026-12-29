#pragma once

#include "config.h"
#include "feature_table.h"

#include <cstddef>
#include <cstdint>
#include <string>

// where a HUD element sits, and the HUD layout editor's geometry: anchors, snapping with guides, clamping and hit
// testing. Pure functions on plain numbers, so the tests cover them without a UI.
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

	// an element's place: its own anchor point sits at the screen's anchor point (a corner, an edge's middle or the
	// centre) moved by the offset, in fractions of the screen. so one anchored to the right keeps its distance from
	// the right edge on any screen, whatever its size.
	struct layout_t {
		anchor_t m_anchor{ anchor_t::top_left };
		float    m_x{ };
		float    m_y{ };
	};

	// where the element's anchor point is on the screen, as fractions of it, kept inside.
	float screen_x( const layout_t& layout ) noexcept;
	float screen_y( const layout_t& layout ) noexcept;

	// the HUD layouts: one per mode, each with its own elements
	// shown and their places. coop challenge mode is challenge mode.
	enum class layout_id_t : std::int32_t {
		challenge_mode,
		fullgame,
		practice,
		count
	};

	inline constexpr std::size_t layout_count{ static_cast< std::size_t >( layout_id_t::count ) };

	constexpr std::uint32_t layout_bit( layout_id_t layout ) noexcept {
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
	box_t layout_box( const layout_t& layout, float width, float height, float screen_width,
	                  float screen_height ) noexcept;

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

	// the safe margin from the screen edges and the snapping distance, as shares of the screen height (40 and 8 of 900
	// pixels), like the stored layouts' positions, so a layout lands in the same place at any Interface scale.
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

	// what a box snaps to: the other boxes and the screen, with a safe margin
	// inside each edge, from as far as distance pixels; 0 snaps nothing.
	struct snap_area_t {
		const box_t* m_others;
		std::size_t  m_other_count;
		float        m_width;
		float        m_height;
		float        m_margin;
		float        m_distance;
	};

	// snap a box being dragged: on each axis its nearest edge or centre line moves onto the target line within the
	// area's distance. targets are the screen's edges and centre lines, the safe margin inside each edge and the
	// other boxes' edges and centres. the guides are the targets it lines up with.
	snap_t snap_box( const box_t& box, const snap_area_t& area ) noexcept;

	// a box resized by its bottom-right handle held at x, y, its top-left corner staying put. it keeps its shape: the
	// edge farther past the pointer follows it, or snaps as in snap_box, the other edge with it. the scale stays
	// between least and most of the box's, and the box on the screen, or as far past its edge as it was.
	snap_t snap_resize( const box_t& box, float x, float y, float least, float most,
	                    const snap_area_t& area ) noexcept;
}
