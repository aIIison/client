#pragma once

#include "config.h"

// a row of Settings with only buttons (settings_model.h, row_tool_t).
namespace p2sr::settings {
	// its setting is only its place in the list and is never saved: nothing sets it.
	inline setting_info_t button_row( const char* name, const char* section, const char* label,
	                                  const char* description ) {
		setting_info_t row{ };
		row.m_name        = name;
		row.m_owner       = "client";
		row.m_section     = section;
		row.m_label       = label;
		row.m_description = description;
		row.m_type        = setting_type_t::toggle;
		row.m_maximum     = 1.0;

		return row;
	}
}
