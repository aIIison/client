#pragma once

#include "custom_actions/custom_actions.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// "Your keys" on Keys & mouse: every bound key in one list, whichever place set it up (a game bind, a Settings row's
// bind or a custom action). one entry per key: its jobs in plain words, where each was set up, and a conflict when
// it does several things on one press. built when the binds or the actions change, never per frame.
namespace p2sr::game_options {
	struct bind_table_t;

	// where a key's job was set up.
	enum class key_source_t : std::int32_t {
		game,     // a game bind: Keys & mouse, the console or a cfg
		setting,  // a Settings row's bind
		action,   // a custom action's key
		remap,    // a custom action's "Key does..." step
	};

	// one job of one key: a ';' part of its bind, an action that has the key for itself, or a remap.
	struct key_job_t {
		key_source_t m_source{ };
		std::string  m_command;  // the bind's part; a remap's game action

		// what Go to opens: a game bind's row (its command; empty for none), a setting bind's setting.
		std::string   m_target;
		std::uint32_t m_action{ };  // a custom action's key or remap: the action
		std::size_t   m_step{ };    // a remap: its step
		std::string   m_what;       // "Jump", "Split per chapter: toggle", "Crouch toggle", a remap's "Duck"
		// "Keys & mouse", "Console or cfg", the setting's section, "Custom action"; a remap: its action's name.
		std::string m_where;

		// an action's place, and whether the key's normal job runs there too; an empty place is everywhere.
		settings::place_t m_place;
		bool              m_own_key{ };  // the action has the key itself, not through the game's bind
		bool              m_runs_too{ };
	};

	// the job a custom action is to a key that runs it.
	key_job_t action_job( const custom_actions::action_t& action );

	// whether Go to has something to open for a job: a row or an action.
	bool owned( const key_job_t& job ) noexcept;

	// one bound key and its jobs.
	struct bound_key_t {
		std::int32_t             m_code{ };
		std::vector< key_job_t > m_jobs;  // the bind's parts in order, the actions with the key, then the remaps
		// "Move forward, Remote view · Keys & mouse", "Jump · Keys & mouse; Scroll jump makes it Duck while on".
		std::string m_what;
		std::string m_note;  // the conflict: several jobs on one press; empty for none
	};

	// how Keys & mouse names a command, as key_text fills it.
	struct key_text_t {
		std::string m_label;  // "Jump", "Fullbright: toggle", a custom action's name
		std::string m_where;  // a setting bind's section; empty for "Settings"
		// one of the page's own key rows has it (a setting bind with a row of its own, as Slow walk's, is set up there).
		bool m_own{ };
	};

	// false when no row of Keys & mouse has the command.
	using key_text_fn_t = bool ( * )( void* context, const std::string& command, key_text_t& text );

	// where a key goes in the list, as a player scans it: letters, digits, the named keys (Space,
	// Shift, F-keys), then the mouse and its wheel.
	std::int32_t key_rank( std::int32_t code ) noexcept;

	// every bound key, in key_rank's order, then by code. a key whose bind does several things on one
	// press is a conflict; a custom action's remap of a key is meant, so it isn't one unless several
	// actions remap the key.
	std::vector< bound_key_t > bound_keys( const bind_table_t&                            binds,
	                                       const std::vector< custom_actions::action_t >& actions, key_text_fn_t text,
	                                       void* context );
}
