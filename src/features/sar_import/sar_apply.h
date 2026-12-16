#pragma once

#include "config.h"
#include "custom_actions/custom_actions.h"
#include "load_rules/load_rules.h"
#include "sar_plan.h"

#include <cstdint>
#include <set>
#include <vector>
#include <string>

// applying a SAR setup import (#1243) and taking it back. Apply writes the
// binds the way Controls does (an engine bind), sets the rows the way their
// controls do, adds the custom actions and writes the trigger sets to the
// player's own triggers/user files; before it changes anything it keeps
// what each of those was in <user data>/sar_import/undo.json, so Undo puts
// every bind, row, "Only in", action and trigger file back; the sar_on_load
// rules become load rules (#1245), which Undo takes out again. The snapshot
// also keeps the imported binds a cfg file would put back (kept_bind_t);
// Undo ends that. A second import
// adds to the same snapshot and keeps the oldest values, so one Undo goes
// back to before the first. Portable; runs on a button, never per frame.
namespace p2sr::sar_import {
	// where Apply goes: the calls the Controls page, the rows' controls and
	// "Only in" make. A test gives fakes.
	struct apply_targets_t {
		void* m_context{ };

		// the game's bind of a key now; null or "" for none.
		const char* ( *m_binding )(void* context, std::int32_t code){ };

		// binds a key; an empty command unbinds it. false when refused.
		bool ( *m_bind )( void* context, std::int32_t code, const char* command ){ };

		// a row's value now and setting it (custom_actions::read_step, write_step).
		bool ( *m_read )( void* context, const custom_actions::step_t& step, std::string& value ){ };
		bool ( *m_write )( void* context, const custom_actions::step_t& step, const char* value ){ };
		// stores a Settings row's value as it is, for a row whose control
		// waits for another (Fullbright's brightness while Fullbright is
		// off); null: such a row keeps its value.
		bool ( *m_store )( void* context, const custom_actions::step_t& step, const char* value ){ };

		// a Settings row's "Only in" (FeatureSettings::condition, set_condition).
		settings::condition_t ( *m_condition )( void* context, const char* setting ){ };
		void ( *m_set_condition )( void* context, const char* setting, settings::condition_t condition ){ };

		custom_actions::CustomActions* m_actions{ };
		load_rules::LoadRules*         m_rules{ };  // null: the load rules are left out
		std::string                    m_user_data;
	};

	// what Apply did.
	struct applied_t {
		std::size_t                m_binds{ };
		std::size_t                m_settings{ };
		std::size_t                m_actions{ };
		std::size_t                m_triggers{ };  // trigger files written
		std::size_t                m_rules{ };     // load rules added
		std::vector< std::string > m_failed;       // what was refused, one line each
	};

	// a key the import bound that a cfg binds again (autoexec's files at
	// every start, a file the player runs by hand): while the key still
	// holds the file's bind, the client binds it back to the import's.
	struct kept_bind_t {
		std::int32_t m_code{ };
		std::string  m_file_bind;  // what the file binds the key to
		std::string  m_bind;       // what the import bound it to
	};

	// what the snapshot says about the last import, read once at start and
	// after Apply or Undo; never per frame.
	struct import_state_t {
		bool                       m_undo{ };  // an import can be undone
		std::int64_t               m_time{ };  // when it was applied, unix time; 0 when unknown
		std::vector< kept_bind_t > m_keep;
	};
	import_state_t import_state( const std::string& user_data );

	// binds each kept key back to the import's bind while it holds its
	// file's; the number bound. A key the player has since bound to
	// something else is left alone. After the game ran its start configs,
	// and at each map load for files run by hand.
	std::size_t keep_binds( const std::vector< kept_bind_t >& keep, const apply_targets_t& targets );

	// a sar_on_load rule as a load rule: its srconfigs category as the
	// fullgame category that is clearly the same one, else only its place.
	load_rules::rule_t load_rule_of( const load_rule_t& rule );

	// m_store for the client's config: a Settings row's value set as it
	// is, kept in its range; false for an option or a value it refuses.
	bool store_row( Config& config, const custom_actions::step_t& step, const char* value );

	// the lines of a plan the player can leave out in the review (#1254),
	// each named so the choice holds when the plan is made again for other
	// files: a key by its code, an action and a trigger set by their names, a
	// setting and a load rule by their row and where the setup says them.
	std::string line_id( const bind_change_t& change );
	std::string line_id( const setting_change_t& change );
	std::string line_id( const action_plan_t& action );
	std::string line_id( const triggers::trigger_set_t& set );
	std::string line_id( const load_rule_t& rule );

	// the plan without the lines left out (line_id). A key whose custom
	// action is left out goes with it; the other keys find their actions in
	// the new order.
	plan_t chosen_plan( const plan_t& plan, const std::set< std::string >& left_out );

	std::string undo_path( const std::string& user_data );

	// whether an import can be undone: its snapshot is there.
	bool can_undo( const std::string& user_data );

	// false with why when the snapshot couldn't be written; then nothing
	// changed. Parts a target refuses are listed in m_failed and the rest
	// still goes in.
	bool apply_plan( const plan_t& plan, const apply_targets_t& targets, applied_t& result, std::string& error );

	// puts back everything the snapshot holds, then removes it; false with
	// why when there is none or it can't be read.
	bool undo_import( const apply_targets_t& targets, std::string& error );
}
