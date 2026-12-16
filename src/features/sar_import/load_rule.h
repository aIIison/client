#pragma once

#include "custom_actions/custom_actions.h"
#include "settings/row_conditions.h"

#include <string>
#include <vector>

// the hand-over from the SAR setup import (#1243) to Load rules (#1245): a
// setting a SAR setup changed at certain loads (sar_on_load with cond or
// conds) that the client's "Only in" can't say, because it names maps, a
// srconfigs category, or a value other than on with off elsewhere. Until
// Load rules lands the import lists these as "needs Load rules" and applies
// none of them; then it hands plan_t::m_load_rules (sar_plan.h) over as they
// are. Plain data, portable.
namespace p2sr::sar_import {
	struct load_rule_t {
		// when the rule acts: a load of one of m_maps (any map when empty),
		// where m_where holds (row condition bits, row_conditions.h; anywhere
		// when 0) and, when m_category isn't empty, in that srconfigs
		// category ("sp_cm", "amc"; its place is in m_where already).
		std::vector< std::string > m_maps;
		settings::condition_t      m_where{ settings::only_in::anywhere };
		std::string                m_category;

		// what it sets: a Settings row (step_kind_t::setting, by its setting's
		// name) or a game option (step_kind_t::option, by its variable), to
		// m_value as the row takes it typed ("1", "30", a choice's id).
		custom_actions::step_t m_step;

		// for the review: the row as its page names it, its value so, and
		// where the SAR setup said it ("extra.cfg, line 12").
		std::string m_label;
		std::string m_value_label;
		std::string m_from;
	};
}
