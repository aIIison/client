#pragma once

#include "config.h"
#include "game_options_model.h"

#include <cstddef>
#include <cstdint>

// the client's own key settings from before every key became a game bind: a key a player picked (or
// a default they kept) becomes that bind once, in place of the game's own on that key, then the old
// setting goes for good. once moved, only a mark in state.ini is kept.
namespace p2sr::game_options {
	struct old_key_t {
		const char*  m_setting;  // its name in config.ini
		std::int32_t m_default;  // the engine's code it had by default; 0 for none
		const char*  m_command;  // what the Keys & mouse page binds for it
	};

	inline constexpr old_key_t old_keys[]{
	    { "restart_key", 28, "p2sr_restart" },  // R
	    { "bookmark_save_key", 0, "p2sr_practice save_bookmark" },
	    { "bookmark_load_key", 0, "p2sr_practice load_bookmark" },
	    { "savestate_save_key", 0, "p2sr_practice save_savestate" },
	    { "savestate_load_key", 0, "p2sr_practice load_savestate" },
	    { "noclip_key", 0, "p2sr_practice noclip" },
	    { "timescale_key", 0, "p2sr_practice timescale" },
	    { "segment_key", 0, "p2sr_practice restart_segment" },
	    { "segment_loop_key", 0, "p2sr_practice loop_bookmarks" },
	    { "split_loop_key", 0, "p2sr_practice loop_splits" },
	    { "trigger_editor_key", 98, "p2sr_trigger edit" },  // F7
	    { "trigger_zone_key", 99, "p2sr_trigger zone" },    // F8
	    { "console_key", 0, "toggleconsole" },
	};

	// a bind the client made before, and what does the same now.
	struct old_command_t {
		const char* m_old;
		const char* m_command;
	};

	inline constexpr old_command_t old_commands[]{
	    // the Keys & mouse page's old ones: the game's own commands now.
	    { "save_quick", "save quick" },
	    { "load_quick", "load quick" },

	    // Slow walk's switch, before it became a held key.
	    { "p2sr_setting_toggle slow_walk", "+p2sr_setting_on slow_walk" },
	};

	// gives every key that holds an old command its new one in its place;
	// the key's other commands stay. returns how many keys it bound again.
	std::size_t move_old_commands( const sources_t& sources );

	// the mark that the move is done, a state value.
	inline constexpr const char* old_keys_moved_setting{ "game_options.old_keys_moved" };

	// moves every old key setting that still holds a key (its default too: a first start binds R, F7
	// and F8) into a game bind, then sets the mark and saves the config. only once the game has run its
	// config (which starts with unbindall). returns how many binds it made; none once the mark is set.
	std::size_t move_old_keys( Config& config, const sources_t& sources );
}
