#pragma once

#include "config.h"
#include "hud_layout.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

// a HUD element's options, saved with each layout: the common ones (size, opacity, background) and the element's own
// small table. every value is a whole number: a toggle 0 or 1, a choice the index of its pick, a number itself. pure
// functions, so the tests cover them without a UI.
namespace p2sr::hud {
	enum class option_type_t : std::int32_t {
		toggle,
		choice,
		number,
	};

	// one option an element offers. plain data with static storage: an
	// element's table lives as long as the element.
	struct option_t {
		const char*             m_id;     // snake_case, saved with the layout ("splits")
		const char*             m_label;  // sentence case, shown in the editor ("Splits shown")
		option_type_t           m_type;
		std::int32_t            m_default;  // toggle 0 or 1, choice index, number value
		std::int32_t            m_minimum;  // number only
		std::int32_t            m_maximum;  // number only
		std::int32_t            m_step;     // number only: what - and + move it by, and the values it takes
		const setting_choice_t* m_choices;  // choice only: ids saved, labels shown
		std::size_t             m_choice_count;
		const char*             m_unit;  // number only, after the value ("%", "u/s"); null for none

		// a heading over this option that starts a group of the ones after it ("Graphs"); null for none. each option
		// with look_group goes under the common ones instead.
		const char* m_group;
	};

	// the heading over the common options and the element's own that say how it looks: its title, labels and layout.
	inline constexpr const char* look_group{ "Look" };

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

	// how an element of numbers looks: its title, their labels, and a column or one line.
	inline constexpr option_t title_option{ in_look( on( "title", "Title" ) ) };
	inline constexpr option_t labels_option{ in_look( on( "labels", "Axis labels" ) ) };

	inline constexpr setting_choice_t numbers_layouts[]{ { "column", "Column" }, { "row", "Row" } };
	inline constexpr option_t         layout_option{
        "layout", "Layout", option_type_t::choice, 0, 0, 0, 0, numbers_layouts, 2, nullptr, look_group };

	// an element's own options at most, and the choices one may offer (the
	// editor shows them as one segmented control).
	inline constexpr std::size_t max_element_options{ 16 };
	inline constexpr std::size_t max_option_choices{ 4 };

	// the common options, first in every element's values.
	inline constexpr std::size_t option_size{ 0 };        // number, percent of the element's own size
	inline constexpr std::size_t option_opacity{ 1 };     // number, percent
	inline constexpr std::size_t option_background{ 2 };  // toggle, the panel behind the content
	inline constexpr std::size_t common_option_count{ 3 };
	inline constexpr std::size_t max_options{ common_option_count + max_element_options };

	const option_t* common_options( ) noexcept;

	// an element's values in one layout: the common options, then the
	// element's own in its table's order.
	using option_values_t = std::array< std::int32_t, max_options >;

	// an element's whole table: the common options and its own.
	struct option_table_t {
		const option_t* m_options{ };  // the element's own; may be null for none
		std::size_t     m_count{ };

		std::size_t count( ) const noexcept {
			return common_option_count + m_count;
		}

		// by index in the values: a common option, then the element's; null past the end.
		const option_t* at( std::size_t index ) const noexcept;

		// the index of the option with this id; count( ) for none.
		std::size_t find( const char* id ) const noexcept;
	};

	// a group's heading, in characters at most: the editor's row holds it.
	inline constexpr std::size_t max_group_heading{ 15 };

	// a table an element may declare: at most max_element_options, every id a snake_case identifier taken by no other
	// option (the common ones included), every default valid, a choice with 1 to max_option_choices choices, a number
	// with a step that reaches its default and a group heading 1 to max_group_heading characters long.
	bool valid_options( const option_t* options, std::size_t count ) noexcept;

	// the editor's rows: the common options, the element's own in look_group, then the rest in the table's order.
	// this row's option, by its index in the values; count( ) past the last row.
	std::size_t option_in_row( const option_table_t& table, std::size_t row ) noexcept;

	// the heading over a row, "" for none: "Look" over the first, then a group's (option_t::m_group), or "Content"
	// when the first of the rest starts none.
	const char* row_heading( const option_table_t& table, std::size_t row ) noexcept;

	// whether a value is one the option takes.
	bool valid_value( const option_t& option, std::int32_t value ) noexcept;

	// the index of a choice option's pick with this id; -1 for none.
	std::int32_t find_choice( const option_t& option, const std::string& id ) noexcept;

	// every option at its default; past the table's end 0.
	option_values_t default_values( const option_table_t& table ) noexcept;

	// the value moved by steps (-1 or +1, ten at once): a number as every number control steps (number_steps.h; the
	// size by tens) within its range and on its values, a choice to the previous or next pick, a toggle switched.
	// stays where it is at either end.
	std::int32_t step_value( const option_t& option, std::int32_t value, double steps ) noexcept;

	// a number option's value closest to value, in its range and on its steps.
	std::int32_t nearest_value( const option_t& option, double value ) noexcept;

	// a number option's value from typed text, which may keep its unit
	// ("120 %"); false, leaving value, when it isn't a number.
	bool parse_number( const option_t& option, const char* text, std::int32_t& value ) noexcept;

	// the values that differ from the defaults, as words after a layout's
	// placement: " size=120 splits=5 decimals=1". a choice is saved by its
	// id, so a table may reorder its choices; "" when all are defaults.
	std::string format_options( const option_table_t& table, const option_values_t& values );

	// the values in text written by format_options, the rest left at their
	// defaults. a word for an option the table doesn't have (an older or
	// newer client's) or with a value the option doesn't take is skipped.
	option_values_t parse_options( const option_table_t& table, const char* text );

	// one layout's setting for an element: its placement, then its options that aren't at their defaults: "1 top_right
	// -0.025 0.044 size=120". parse_setting is false, and leaves both alone, for a placement it can't read; a setting
	// from before the options reads as every option at its default.
	std::string format_setting( const placement_t& placement, const option_table_t& table,
	                            const option_values_t& values );
	bool        parse_setting( const char* text, const option_table_t& table, placement_t& placement,
	                           option_values_t& values );

	// how the editor shows a value: "120%", "500 u/s", a choice's label, "On" or "Off".
	void format_value( const option_t& option, std::int32_t value, char* buffer, std::size_t size ) noexcept;

	// the common options as HudRegistry hands them to the UI for every
	// element (Ui::set_hud_element_style): the size as a scale (1 the
	// element's own), the opacity from 0 to 1, and whether the panel shows.
	float scale_of( const option_values_t& values ) noexcept;
	float opacity_of( const option_values_t& values ) noexcept;
	bool  panel_of( const option_values_t& values ) noexcept;
}
