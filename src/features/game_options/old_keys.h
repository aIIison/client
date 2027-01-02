#pragma once

#include "component.h"
#include "config.h"
#include "events.h"

#include <cstddef>
#include <cstdint>
#include <string>

// the client's own key settings from before every key became a game bind: a key a player picked becomes that
// bind once, in place of what the key did, then the old setting goes for good. the same first start gives
// Restart its key. once that is done, only a mark in state.ini is kept.
namespace p2sr::game_options {
	struct old_key_t {
		const char*  m_setting;  // its name in config.ini
		std::int32_t m_default;  // the engine's code of the key a first start may give it; 0 for none
		const char*  m_command;  // what the Keys & mouse page binds for it
	};

	inline constexpr old_key_t old_keys[]{
	    { "restart_key", 28, "p2sr_restart" },  // R
	    { "bookmark_save_key", 0, "p2sr_mark" },
	    { "bookmark_load_key", 0, "p2sr_goto" },
	    { "savestate_save_key", 0, "p2sr_save" },
	    { "savestate_load_key", 0, "p2sr_load" },
	    { "noclip_key", 0, "noclip" },
	    { "timescale_key", 0, "p2sr_timescale" },
	    { "trigger_editor_key", 0, "p2sr_trigger edit" },
	    { "trigger_zone_key", 0, "p2sr_trigger zone" },
	    { "console_key", 0, "toggleconsole" },
	};

	// a command from before, and what does the same now. one that ends in a space stands for every command that
	// starts so, whose rest stays: "p2sr_savestate save 2" is "p2sr_save 2".
	struct old_command_t {
		const char* m_old;
		const char* m_command;
	};

	inline constexpr old_command_t old_commands[]{
	    // the Keys & mouse page's old ones: the game's own commands now.
	    { "save_quick", "save quick" },
	    { "load_quick", "load quick" },

	    // Slow walk's switch, before it became a held key.
	    { "p2sr_setting_toggle slow_walk", "+p2sr_hold slow_walk" },

	    // the crosshair's and the portal indicator's switches, by name for a custom action's step. holding one off isn't
	    // here: off was the game's own look, and is none at all now.
	    { "feature_custom_crosshair", "feature_crosshair" },
	    { "p2sr_toggle feature_custom_crosshair", "p2sr_toggle feature_crosshair" },
	    { "p2sr_setting_toggle feature_custom_crosshair", "p2sr_toggle feature_crosshair" },
	    { "+p2sr_hold feature_custom_crosshair", "+p2sr_hold feature_crosshair" },
	    { "+p2sr_setting_on feature_custom_crosshair", "+p2sr_hold feature_crosshair" },
	    { "feature_custom_quickhud", "feature_portal_indicator" },
	    { "p2sr_toggle feature_custom_quickhud", "p2sr_toggle feature_portal_indicator" },
	    { "p2sr_setting_toggle feature_custom_quickhud", "p2sr_toggle feature_portal_indicator" },
	    { "+p2sr_hold feature_custom_quickhud", "+p2sr_hold feature_portal_indicator" },
	    { "+p2sr_setting_on feature_custom_quickhud", "+p2sr_hold feature_portal_indicator" },

	    // the settings' switches.
	    { "p2sr_setting_toggle ", "p2sr_toggle " },
	    { "+p2sr_setting_on ", "+p2sr_hold " },

	    // savestates and bookmarks. without a number the old ones took slot 1, not the slot in use.
	    { "p2sr_practice save_savestate", "p2sr_save" },
	    { "p2sr_practice load_savestate", "p2sr_load" },
	    { "p2sr_practice save_bookmark", "p2sr_mark" },
	    { "p2sr_practice load_bookmark", "p2sr_goto" },
	    { "p2sr_savestate save", "p2sr_save 1" },
	    { "p2sr_savestate load", "p2sr_load 1" },
	    { "p2sr_bookmark save", "p2sr_mark 1" },
	    { "p2sr_bookmark load", "p2sr_goto 1" },
	    { "p2sr_savestate save ", "p2sr_save " },
	    { "p2sr_savestate load ", "p2sr_load " },
	    { "p2sr_bookmark save ", "p2sr_mark " },
	    { "p2sr_bookmark load ", "p2sr_goto " },

	    // the other practice tools.
	    { "p2sr_practice noclip", "noclip" },
	    { "p2sr_noclip", "noclip" },
	    { "p2sr_noclip ", "noclip " },
	    { "p2sr_practice timescale", "p2sr_timescale" },

	    // viewsnaps.
	    { "p2sr_viewsnap ", "p2sr_snap " },

	    // the Intensity row's.
	    { "r_intensity", "p2sr_intensity" },
	    { "r_intensity ", "p2sr_intensity " },
	};

	// what does the same as command now: itself, unless it is an old one.
	std::string current_command( const std::string& command );

	// gives every key that holds an old command its new one in its place;
	// the key's other commands stay. returns how many keys it bound again.
	std::size_t move_old_commands( EngineBridge& game );

	// the mark that the move is done, a state value.
	inline constexpr const char* old_keys_moved_setting{ "game_options.old_keys_moved" };

	// whether a key has the game's own restart_level, which a first start gives to Restart.
	bool game_restart_bound( EngineBridge& game );

	// what a player with such a key is told, at a first start and in the SAR import.
	inline constexpr const char* restart_moved_text{
	    "In a full game run your restart key starts the whole run again. To restart only the level in coop, set a key for "
	    "Reload level in Keys & mouse." };

	// at a first start: the keys of the old settings become game binds, and Restart takes the place of the game's
	// restart_level, or else R while the player has nothing on it. then sets the mark. only once the game has run
	// its config, which starts with unbindall. returns how many binds it made; none once the mark is set.
	std::size_t move_old_keys( Config& config, EngineBridge& game );

	// does all of it as the first level starts. at the first frame it would be too early: the game's config runs a
	// second time a little later and starts with unbindall.
	class OldKeys : public SelfAdding< OldKeys, Component > {
	public:
		OldKeys( );

		void install( ) override;

	private:
		void on_level_start( const level_start_event_t& );

		bool m_moved{ };  // once per session
	};
}
