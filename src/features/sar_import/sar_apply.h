#pragma once

#include "config.h"
#include "custom_actions/custom_actions.h"
#include "sar_plan.h"

#include <cstdint>
#include <string>

// applying a SAR setup import (#1243) and taking it back. Apply writes the
// binds the way Controls does (an engine bind), sets the rows the way their
// controls do, adds the custom actions and writes the trigger sets to the
// player's own triggers/user files; before it changes anything it keeps
// what each of those was in <user data>/sar_import/undo.json, so Undo puts
// every bind, row, "Only in", action and trigger file back. A second import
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
		std::string                    m_user_data;
	};

	// what Apply did.
	struct applied_t {
		std::size_t                m_binds{ };
		std::size_t                m_settings{ };
		std::size_t                m_actions{ };
		std::size_t                m_triggers{ };  // trigger files written
		std::vector< std::string > m_failed;       // what was refused, one line each
	};

	// m_store for the client's config: a Settings row's value set as it
	// is, kept in its range; false for an option or a value it refuses.
	bool store_row( Config& config, const custom_actions::step_t& step, const char* value );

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
