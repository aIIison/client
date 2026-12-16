#pragma once

#include "custom_actions/custom_actions.h"
#include "custom_actions/step_rows.h"
#include "load_rule.h"
#include "sar_script.h"
#include "triggers/triggers.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// what importing a SAR setup changes (#1243), worked out from what the files
// set up (sar_script.h) and the game's binds, before anything changes:
//   binds     each key whose bind went through SAR gets the client's own:
//             a toggle alias becomes p2sr_setting_toggle, a +/- pair the
//             hold binds, a value switch p2sr_setting_switch, scroll
//             redirects and several steps a custom action, srconfigs'
//             cm_only and its kind "Only in" on that action; a plain game
//             command stays as it is
//   settings  SAR cvars through the table (sar_tables.h), game cvars only
//             SAR set, srconfigs' svars, sar_on_load rules that only say
//             where ("Only in" on the row)
//   actions   the custom actions those binds need
//   triggers  sar_speedrun_cc_* sets and their hookups
//   load rules  sar_on_load rules tied to maps or values "Only in" can't
//             say, added as load rules (#1245, load_rule.h)
//   skipped   everything else, each with why
// Game cvars a cfg sets itself keep working as they are and are only
// counted. Portable and UI-free; never per frame.
namespace p2sr::sar_import {
	// one key's bind, before and after.
	struct bind_change_t {
		std::int32_t               m_code{ };
		std::string                m_before;
		std::vector< std::string > m_parts;         // the new bind's ';' parts; an action's part is empty until it has an id
		std::int32_t               m_action{ -1 };  // the plan's action whose bind takes the empty part
		std::string                m_what;          // what the key does now, for the review: "Fullbright · Toggle"
		std::string                m_file;          // the cfg that binds the key; empty for the game's own bind
		std::size_t                m_line{ };       // the bind's line there
	};

	// the new bind, an action's id in its place.
	std::string bind_text( const bind_change_t& change, std::uint32_t action_id );

	// a Settings row or game option to a new value, and maybe its "Only in".
	struct setting_change_t {
		custom_actions::step_t m_step;  // setting or option, the row, the new value
		std::string            m_label;
		std::string            m_where;   // its page and section
		std::string            m_before;  // the value now, as the row takes it
		std::string            m_before_label;
		std::string            m_after_label;
		bool                   m_follows{ };  // a row that works with another (Fullbright's brightness): stored even while that one is off
		bool                   m_conditioned{ };
		settings::condition_t  m_condition{ settings::only_in::anywhere };
		std::string            m_from;
	};

	// a custom action the import makes; its id comes when it is added.
	struct action_plan_t {
		custom_actions::action_t m_action;
		std::string              m_summary;  // "Toggle · Mouse wheel up does Use"
		std::string              m_from;
	};

	struct skip_t {
		std::string m_what;
		std::string m_reason;
		std::string m_from;
	};

	struct plan_t {
		std::vector< bind_change_t >           m_binds;
		std::vector< setting_change_t >        m_settings;
		std::vector< action_plan_t >           m_actions;
		std::vector< triggers::trigger_set_t > m_triggers;
		std::vector< load_rule_t >             m_load_rules;
		std::vector< skip_t >                  m_skipped;
		std::vector< std::string >             m_notes;  // for the review: each file that binds imported keys again, and that the client keeps them
		std::vector< file_read_t >             m_files;
		std::size_t                            m_kept{ };  // game cvars the cfgs set themselves, which keep working
		bool                                   m_srconfigs{ };

		// nothing would change.
		bool empty( ) const noexcept {
			return m_binds.empty( ) && m_settings.empty( ) && m_actions.empty( ) && m_triggers.empty( ) && m_load_rules.empty( );
		}
	};

	struct plan_sources_t {
		// the rows a step can set (custom_actions::step_rows): which rows
		// exist, their labels, kinds and values now.
		const std::vector< custom_actions::step_row_t >* m_rows{ };

		// the game's bind of an engine key code; null for none.
		const char* ( *m_binding )(void* context, std::int32_t code){ };

		// whether a Settings row takes "Only in" (FeatureSettings::offers);
		// null: none does.
		bool ( *m_conditional )( void* context, const char* setting ){ };

		void* m_context{ };
	};

	plan_t make_plan( const script_t& script, const reader_t& reader, const plan_sources_t& sources );

	// "extra.cfg, line 12".
	std::string origin_text( const origin_t& origin );
}
