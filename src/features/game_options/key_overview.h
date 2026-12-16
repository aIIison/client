#pragma once

#include "custom_actions/custom_actions.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// "Your keys" on Controls (#1270): every bound key in one list, whichever of
// the three places set it up: the game's binds on Controls (or the console,
// a cfg), a Settings row's bind (its Key & conditions, setting_binds.h) and
// custom actions, their keys and their "Key does..." remaps
// (custom_actions.h). Each job of a key is one entry: what it does in plain
// words, where it was set up, and what conflicts with it. Built when the
// binds or the actions change, never per frame. Portable and UI-free.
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
		std::int32_t  m_code{ };
		key_source_t  m_source{ };
		std::string   m_command;    // the bind's part; a remap's game action
		std::string   m_target;     // what Go to opens: a game bind's row (its command; empty for none), a setting bind's setting
		std::uint32_t m_action{ };  // a custom action's key or remap: the action
		std::size_t   m_step{ };    // a remap: its step
		std::string   m_what;       // "Jump", "Fullbright: toggle", "Custom action Crouch toggle", "Jump while Scroll jump is on"
		std::string   m_where;      // "Controls", "Console or cfg", "Settings row", "Custom actions"
		std::string   m_note;       // the conflict; empty for none
	};

	// a command as Controls names it ("Jump" for +jump, "Fullbright:
	// toggle" for its setting bind, a custom action's name for its bind);
	// false when no row of Controls has it. own: one of the page's own key
	// rows has it (a setting bind with a row of its own, as Slow walk's, is
	// set up there).
	using job_label_fn_t = bool ( * )( void* context, const std::string& command, std::string& label, bool& own );

	// every job of every bound key, by key code, then in the bind's order,
	// then the remaps. A key with several jobs flags each with the others
	// ("Also does Use"); a remap flags the key's own jobs and the other
	// remaps of the key, and is flagged by them.
	std::vector< key_job_t > key_jobs( const bind_table_t& binds, const std::vector< key_remap_t >& remaps, job_label_fn_t label, void* context );
}
