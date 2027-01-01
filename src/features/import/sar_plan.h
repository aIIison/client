#pragma once

#include "custom_actions/custom_actions.h"
#include "custom_actions/step_rows.h"
#include "place_change.h"
#include "sar_script.h"
#include "triggers/triggers.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

// what importing a SAR setup changes, worked out from what the files set up (sar_script.h) and the game's
// binds, before anything changes; what can't come over is listed with why. game cvars a cfg sets itself keep
// working as they are and are only counted. portable and UI-free; never per frame.
namespace p2sr::sar_import {
	// one key's bind, before and after.
	struct bind_change_t {
		std::int32_t               m_code{ };
		std::string                m_before;
		std::vector< std::string > m_parts;         // the new bind's ';' parts; an action's part is empty until it has an id
		std::int32_t               m_action{ -1 };  // the plan's action whose bind takes the empty part
		bool                       m_own_key{ };    // that action works in a place only: it has the key, not the bind
		std::string                m_what;          // what the key does now, for the review: "Fullbright · Toggle"
		std::string                m_file;          // the cfg that binds the key; empty for the game's own bind
		std::size_t                m_line{ };       // the bind's line there
	};

	// the new bind, an action's id in its place.
	std::string bind_text( const bind_change_t& change, std::uint32_t action_id );

	// a Settings row or game option to a new value.
	struct setting_change_t {
		custom_actions::step_t m_step;  // setting or option, the row, the new value
		std::string            m_label;
		std::string            m_where;   // its page and section
		std::string            m_before;  // the value now, as the row takes it
		std::string            m_before_label;
		std::string            m_after_label;
		// a row that works with another (Fullbright's brightness): stored even while that one is off.
		bool        m_follows{ };
		std::string m_from;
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

	// what a file's lines come to: why a file, or a whole setup, changes nothing.
	struct line_counts_t {
		std::size_t m_changes{ };    // they change something
		std::size_t m_same{ };       // the client is set that way already
		std::size_t m_lost{ };       // they can't come over
		bool        m_srconfigs{ };  // srconfigs' own file, whose setup the client does itself
	};

	struct plan_t {
		std::vector< bind_change_t >           m_binds;
		std::vector< setting_change_t >        m_settings;
		std::vector< action_plan_t >           m_actions;
		std::vector< triggers::trigger_set_t > m_triggers;
		std::vector< place_change_t >          m_places;
		std::vector< skip_t >                  m_skipped;
		// for the review, about the keys: which one restarts only the level, and the files that bind imported keys again.
		std::vector< std::string > m_notes;
		std::vector< file_read_t > m_files;

		// what each file's lines come to, by its name in lowercase.
		std::map< std::string, line_counts_t > m_counts;

		std::size_t m_kept{ };  // game cvars the cfgs set themselves, which keep working
		bool        m_srconfigs{ };

		// nothing would change.
		bool empty( ) const noexcept {
			const bool same_settings = m_settings.empty( ) && m_places.empty( );
			const bool same_actions  = m_actions.empty( ) && m_triggers.empty( );

			return m_binds.empty( ) && same_settings && same_actions;
		}
	};

	struct plan_sources_t {
		// the rows a step can set (custom_actions::step_rows): which rows
		// exist, their labels, kinds and values now.
		const std::vector< custom_actions::step_row_t >* m_rows{ };

		// the game's bind of an engine key code; null for none.
		const char* ( *m_binding )(void* context, std::int32_t code){ };

		// whether a Settings row can have values by place
		// (FeatureSettings::placeable); null: none can.
		bool ( *m_placeable )( void* context, const char* setting ){ };

		void* m_context{ };

		// also the aliases and functions no key runs, as custom actions without a key.
		bool m_all_aliases{ };
	};

	plan_t make_plan( const script_t& script, const reader_t& reader, const plan_sources_t& sources );

	// "extra.cfg, line 12".
	std::string origin_text( const origin_t& origin );

	// origin_text's text taken apart again; a line of 0 when it names none.
	origin_t read_origin( const std::string& text );
}
