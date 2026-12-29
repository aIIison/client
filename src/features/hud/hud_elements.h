#pragma once

#include "hud.h"

#include <cstddef>
#include <cstdint>

// the client's own HUD elements: the table of them (hud_elements.cpp) and what their files share.
// Each element's options, values and drawing are in a file of its own, hud_<element>.cpp.
namespace p2sr::hud {
	// one of the client's elements, and the top-left corner it had by
	// default before elements were anchored: a config still holding
	// that corner gets the new default.
	struct built_in_t {
		hud_element_t m_element;
		layout_t      m_old{ };
	};

	// Hud::element_count of them, in the order of the indexes below.
	extern const built_in_t built_in[];

	inline constexpr std::size_t timer_element{ 0 };
	inline constexpr std::size_t status_element{ 1 };
	inline constexpr std::size_t inputs_element{ 2 };
	inline constexpr std::size_t speed_element{ 3 };
	inline constexpr std::size_t attempt_element{ 4 };
	inline constexpr std::size_t first_readout{ 5 };  // position, angles, velocity: Hud::readout_count
	inline constexpr std::size_t performance_element{ first_readout + Hud::readout_count };
	inline constexpr std::size_t jump_element{ performance_element + 1 };
	inline constexpr std::size_t sync_element{ jump_element + 1 };
	inline constexpr std::size_t connection_element{ sync_element + 1 };

	// each element's own options, in its file. its document binds them as
	// <id>_view.<option>; a toggle shows or hides a part of it.
	extern const option_table_t timer_options;
	extern const option_table_t status_options;
	extern const option_table_t inputs_options;
	extern const option_table_t speed_options;
	extern const option_table_t attempt_options;
	extern const option_table_t position_options;
	extern const option_table_t angles_options;
	extern const option_table_t velocity_options;
	extern const option_table_t performance_options;
	extern const option_table_t jump_options;
	extern const option_table_t sync_options;
	extern const option_table_t connection_options;

	// a toggle that is on by default, and one that is off.
	constexpr option_t on( const char* id, const char* label ) noexcept {
		return { id, label, option_type_t::toggle, 1, 0, 1, 0, nullptr, 0, nullptr, nullptr };
	}

	constexpr option_t off( const char* id, const char* label ) noexcept {
		return { id, label, option_type_t::toggle, 0, 0, 1, 0, nullptr, 0, nullptr, nullptr };
	}

	// an option that says how the element looks, next to the common ones.
	constexpr option_t in_look( option_t option ) noexcept {
		option.m_group = look_group;
		return option;
	}

	// how an element of numbers shows: its title, their labels, and a column or one line.
	inline constexpr setting_choice_t readout_layout_choices[]{ { "column", "Column" }, { "row", "Row" } };
	inline constexpr option_t         readout_title{ in_look( on( "title", "Title" ) ) };
	inline constexpr option_t         readout_labels{ in_look( on( "labels", "Axis labels" ) ) };
	inline constexpr option_t         readout_layout{
        "layout", "Layout", option_type_t::choice, 0, 0, 0, 0, readout_layout_choices, 2, nullptr, look_group };

	// a list row's fields for a number at offset in the row (a readout_axis_t):
	// its text, and its width in characters.
	inline ui_field_t number_text( const char* name, std::size_t offset ) noexcept {
		return { name, ui_value_t::text, offset + offsetof( readout_axis_t, m_text ),
		         sizeof( readout_axis_t::m_text ) };
	}

	inline ui_field_t number_width( const char* name, std::size_t offset ) noexcept {
		return { name, ui_value_t::integer, offset + offsetof( readout_axis_t, m_fit ) + offsetof( fit_t, m_width ),
		         0 };
	}
}
