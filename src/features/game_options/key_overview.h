#pragma once

#include "custom_actions/custom_actions.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// "Your keys" on Controls: every bound key in one list, whichever of
// the three places set it up: the game's binds on Controls (or the console,
// a cfg), a Settings row's bind (its Key & conditions, setting_binds.h) and
// custom actions, their keys and their "Key does..." remaps
// (custom_actions.h). One entry per key: what its jobs are in plain words,
// where each was set up, and a conflict when it does several things on one
// press. Built when the binds or the actions change, never per frame.
// Portable and UI-free.
namespace p2sr::game_options {
	struct bind_table_t;

	// where a key's job was set up.
	enum class key_source_t : std::int32_t {
		game,     // a game bind: Controls, the console or a cfg
		setting,  // a Settings row's bind
		action,   // a custom action's key
		remap,    // a custom action's "Key does..." step
	};

	// a custom action's "Key does..." step, as the list reads it.
	struct key_remap_t {
		std::int32_t  m_code{ };
		std::string   m_command;  // the game action the key does: "+jump"
		std::uint32_t m_action{ };
		std::size_t   m_step{ };  // its place among the action's steps
		std::string   m_name;     // the action's name
	};

	// the index'th "Key does..." step of the actions, in their order, for
	// sources_t::m_key_remap; false past the last.
	bool remap_at( const std::vector< custom_actions::action_t >& actions, std::size_t index, key_remap_t& remap );

	// one job of one key: a ';' part of its bind, or a remap.
	struct key_job_t {
		key_source_t m_source{ };
		std::string  m_command;  // the bind's part; a remap's game action
		std::string
		    m_target;  // what Go to opens: a game bind's row (its command; empty for none), a setting bind's setting
		std::uint32_t m_action{ };  // a custom action's key or remap: the action
		std::size_t   m_step{ };    // a remap: its step
		std::string   m_what;       // "Jump", "Split per chapter: toggle", "Crouch toggle", a remap's "Duck"
		std::string
		    m_where;  // "Controls", "Console or cfg", the setting's section ("Timer & splits"), "Custom action"; a remap: its action's name
	};

	// whether Go to has something to open for a job: a row or an action.
	bool owned( const key_job_t& job ) noexcept;

	// one bound key and its jobs.
	struct bound_key_t {
		std::int32_t             m_code{ };
		std::vector< key_job_t > m_jobs;  // the bind's parts in order, then the remaps
		// "Move forward, Remote view · Controls", "Jump · Controls; Scroll
		// jump makes it Duck while on"
		std::string m_what;
		std::string m_note;  // the conflict: several jobs on one press; empty for none
	};

	// how Controls names a command, as key_text fills it.
	struct key_text_t {
		std::string m_label;  // "Jump", "Fullbright: toggle", a custom action's name
		std::string m_where;  // a setting bind's section; empty for "Settings"
		bool
		    m_own{ };  // one of the page's own key rows has it (a setting bind with a row of its own, as Slow walk's, is set up there)
	};

	// false when no row of Controls has the command.
	using key_text_fn_t = bool ( * )( void* context, const std::string& command, key_text_t& text );

	// where a key goes in the list, as a player scans it: letters, digits,
	// the named keys (Space, Shift, F-keys, `, Pause...), then the mouse
	// and its wheel.
	std::int32_t key_rank( std::int32_t code ) noexcept;

	// every bound key, in key_rank's order, then by code. A key whose bind
	// does several things on one press is a conflict; a custom action's
	// remap of a key is listed with it but is meant, so it isn't one unless
	// several actions remap the key.
	std::vector< bound_key_t > bound_keys( const bind_table_t& binds, const std::vector< key_remap_t >& remaps,
	                                       key_text_fn_t text, void* context );
}
