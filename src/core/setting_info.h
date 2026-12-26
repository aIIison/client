#pragma once

#include "config.h"

#include <cstddef>

// what a setting's row says about the values it holds.
namespace p2sr {
	// text and choice settings keep a string; the rest a number.
	inline bool stores_text( const setting_info_t& info ) noexcept {
		return info.m_type == setting_type_t::text || info.m_type == setting_type_t::choice;
	}

	// how many choices a choice setting offers now: its list ends at the first null id.
	inline std::size_t offered_count( const setting_info_t& info ) noexcept {
		std::size_t count = 0;
		while( count < info.m_choice_count && info.m_choices[ count ].m_id )
			++count;

		return count;
	}
}
