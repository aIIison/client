#pragma once

#include "config.h"
#include "custom_actions.h"
#include "game_options/game_options_model.h"
#include "elements/number_steps.h"
#include "settings/settings_model.h"

#include <string>
#include <vector>

// what a custom action's step can set: the Settings rows and game options a player sets by hand,
// listed for the step picker, and the way a step reads and sets them: the calls the rows' own
// controls make. portable; called as the page opens or a key is pressed, never per frame.
namespace p2sr::custom_actions {
	// the control a step's value gets.
	enum class value_kind_t : std::int32_t {
		toggle,
		number,
		choice,
		game_action,  // no value: the action is held
		key_remap,    // "Key does...": a key and a game action, picked in two steps
	};

	struct row_choice_t {
		std::string m_id;  // as the row takes it
		std::string m_label;
	};

	// one row a step can set.
	struct step_row_t {
		step_kind_t                 m_kind{ };
		value_kind_t                m_value_kind{ };
		std::string                 m_row;    // the setting, variable or command
		std::string                 m_label;  // as its page names it
		std::string                 m_where;  // its page and section: "HUD & crosshair · Crosshair"
		std::string                 m_description;
		double                      m_minimum{ };
		double                      m_maximum{ };
		step_policy_t               m_steps;  // how - and + move it (settings/row_steps.h)
		bool                        m_whole{ };
		std::string                 m_unit;  // after a number as its row shows it: "%" for a volume
		std::vector< row_choice_t > m_choices;
		std::string                 m_value;  // the row's value now: a new step starts at it
	};

	// every row a step can set, in the pages' order: "Key does..." first (no m_row: the page asks for a
	// key and a game action), Settings' listed switches, numbers and choices, the game options'
	// switches and numbers, then the game's actions.
	std::vector< step_row_t > step_rows( const Config& config, const game_options::GameOptionsModel& options );

	// a step's row among them; null when it is gone (a mod's, unloaded).
	const step_row_t* find_row( const std::vector< step_row_t >& rows, step_kind_t kind,
	                            const std::string& row ) noexcept;

	// a step's value as its row shows it: "On", "60", "20%", a choice's label.
	std::string value_label( const step_row_t& row, const std::string& value );

	// the value a step's - or + gives: a number stepped in its range, a
	// choice the one before or after (wrapping), a toggle switched.
	std::string stepped_value( const step_row_t& row, const std::string& value, double steps );

	// the row's value now, as write_step takes it back; false for a row
	// that isn't there or a game action.
	bool read_step( const Config& config, game_options::GameOptionsModel& options, const step_t& step,
	                std::string& value );

	// what write_step just set, as the game or the setting has it: a volume's 0.35, not its row's 35.
	bool sent_text( const Config& config, game_options::GameOptionsModel& options, const step_t& step,
	                std::string& text );

	// sets the row as its own control does; false when it refused.
	bool write_step( const Config& config, settings::SettingsModel& settings, game_options::GameOptionsModel& options,
	                 const step_t& step, const char* value );

	// a Settings row's value set as it is, past any lock, kept in its range; false for an option or a value it
	// refuses.
	bool store_row( Config& config, const step_t& step, const char* value );
}
