#pragma once

#include "cm_finish.h"
#include "cm_model.h"
#include "ui.h"
#include "ui_bind.h"

#include <cstddef>

// how the chamber table's rows, the chapter pills, a bar graph and a finished
// attempt's result are bound into a screen's data model: the challenge mode
// browser and the run-finished panels show the same ones, so all bind them here.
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
	    { "attempts", ui_value_t::text, offsetof( chamber_row_t, m_attempts ), sizeof( chamber_row_t::m_attempts ) },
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

	inline void bind_result( model_binder_t& bind, finish_result_t& result ) {
		// the time against the PB.
		bind.value( "time", result.m_time );
		bind.value( "delta", result.m_delta );
		bind.value( "has_delta", result.m_has_delta );
		bind.value( "behind", result.m_behind );
		bind.value( "new_pb", result.m_new_pb );
		bind.value( "pb_label", result.m_pb_label );
		bind.value( "pb", result.m_pb );

		// whether it was saved.
		bind.value( "saved", result.m_saved );
		bind.value( "status", result.m_status );
		bind.value( "fix", result.m_fix );
	}
}
