#pragma once

#include "custom_actions/custom_actions.h"
#include "settings/row_places.h"

#include <string>

// a setting a SAR setup changes in certain places only (#1243, #1269):
// sar_on_load with cond or conds naming maps, where the player plays or a
// srconfigs category with such a place. Apply adds it to the Settings row's
// values by place (row_places.h, sar_apply.cpp), after the row's own, and
// Undo puts the row's places back as they were. Plain data, portable.
namespace p2sr::sar_import {
	struct place_change_t {
		// where: "Only in" bits, maps, or both.
		settings::place_t m_place;

		// the Settings row (step_kind_t::setting, by its setting's name) and
		// its value there, as the row takes it typed ("1", "30").
		custom_actions::step_t m_step;

		// a switch on only there, as SAR's "on in this place" is: the row
		// is off everywhere else, so its own value goes off too.
		bool m_normal_off{ };

		// for the review: the row as its page names it, its value so, and
		// where the SAR setup said it ("extra.cfg, line 12").
		std::string m_label;
		std::string m_value_label;
		std::string m_from;
	};
}
