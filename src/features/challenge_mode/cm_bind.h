#pragma once

#include "cm_model.h"
#include "ui.h"

#include <cstddef>

// how the chamber table's rows, the chapter pills and a bar graph are bound
// into a screen's data model: the challenge mode browser and the run-finished
// panel's level select show the same rows and pills, so both bind them here.
namespace p2sr::cm {
	inline const ui_field_t chamber_row_fields[]{
	    { "index", ui_value_t::integer, offsetof( chamber_row_t, m_index ), 0 },
	    { "number", ui_value_t::text, offsetof( chamber_row_t, m_number ), sizeof( chamber_row_t::m_number ) },
	    { "name", ui_value_t::text, offsetof( chamber_row_t, m_name ), sizeof( chamber_row_t::m_name ) },
	    { "pb", ui_value_t::text, offsetof( chamber_row_t, m_pb ), sizeof( chamber_row_t::m_pb ) },
	    { "world_record", ui_value_t::text, offsetof( chamber_row_t, m_world_record ),
	      sizeof( chamber_row_t::m_world_record ) },
	    { "gap", ui_value_t::text, offsetof( chamber_row_t, m_gap ), sizeof( chamber_row_t::m_gap ) },
	    { "has_pb", ui_value_t::toggle, offsetof( chamber_row_t, m_has_pb ), 0 },
	    { "has_gap", ui_value_t::toggle, offsetof( chamber_row_t, m_has_gap ), 0 },
	    { "gap_behind", ui_value_t::toggle, offsetof( chamber_row_t, m_gap_behind ), 0 },
	    { "attempts", ui_value_t::integer, offsetof( chamber_row_t, m_attempts ), 0 },
	};

	inline const ui_field_t choice_fields[]{
	    { "id", ui_value_t::integer, offsetof( choice_row_t, m_id ), 0 },
	    { "value", ui_value_t::text, offsetof( choice_row_t, m_value ), sizeof( choice_row_t::m_value ) },
	    { "entry", ui_value_t::integer, offsetof( choice_row_t, m_entry ), 0 },
	};

	inline const ui_field_t chapter_tab_fields[]{
	    { "index", ui_value_t::integer, offsetof( chapter_tab_t, m_index ), 0 },
	    { "label", ui_value_t::text, offsetof( chapter_tab_t, m_label ), sizeof( chapter_tab_t::m_label ) },
	};

	inline const ui_field_t bar_fields[]{
	    { "height", ui_value_t::integer, offsetof( bar_t, m_height ), 0 },
	    { "pb", ui_value_t::toggle, offsetof( bar_t, m_pb ), 0 },
	};

	template < std::size_t count >
	constexpr std::size_t field_count( const ui_field_t ( & )[ count ] ) noexcept {
		return count;
	}
}
