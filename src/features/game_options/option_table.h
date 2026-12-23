#pragma once

#include "game_options_model.h"
#include "settings/menu_sounds.h"
#include "settings/settings_keys.h"
#include "text.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>

// the options the pages list, with their defaults: the table behind GameOptionsModel, for its own
// files only.
namespace p2sr::game_options {
	// what an option does beyond setting its variable.
	enum class special_t {
		none,
		resolution,  // mat_setvideomode with the display mode
		display,     // mat_setvideomode with the resolution
		invert,      // the sign of m_pitch
	};

	struct choice_t {
		const char* m_label;
		float       m_value;
	};

	// one option: a cvar of the game (or, for a key row, the command its keys are bound to), with what
	// the stock menu offers for it.
	struct option_t {
		// where it shows.
		page_t        m_page;
		option_kind_t m_kind;
		special_t     m_special;
		const char*   m_section;  // its sub-section on the page; the options of one sit together
		const char*   m_label;
		const char*   m_description;

		// what it sets, and how its value shows.
		const char* m_variable;  // the cvar, or the bind command
		float       m_minimum;
		float       m_maximum;
		bool        m_percent;       // shown as 0-100 %
		int         m_decimals;      // shown with this many decimals
		bool        m_video_config;  // the stock video dialog saves it with mat_savechanges

		const choice_t* m_choices;
		std::size_t     m_choice_count;
	};

	inline constexpr choice_t antialias_choices[]{
	    { "Off", 1.0f }, { "2x MSAA", 2.0f }, { "4x MSAA", 4.0f }, { "8x MSAA", 8.0f } };
	inline constexpr choice_t aniso_choices[]{
	    { "Off", 1.0f }, { "2x", 2.0f }, { "4x", 4.0f }, { "8x", 8.0f }, { "16x", 16.0f } };
	inline constexpr choice_t four_levels[]{
	    { "Low", 0.0f }, { "Medium", 1.0f }, { "High", 2.0f }, { "Very high", 3.0f } };
	inline constexpr choice_t three_levels[]{ { "Low", 0.0f }, { "Medium", 1.0f }, { "High", 2.0f } };
	inline constexpr choice_t display_choices[]{
	    { "Exclusive fullscreen", 0.0f }, { "Windowed", 1.0f }, { "Borderless fullscreen", 2.0f } };

	// the stock options menus' options a runner needs, in their order, grouped into the sub-sections
	// the navigation lists under each page. the cvar names were read from the shipped engine.dll's
	// strings; one the game doesn't have is left out.
	inline const option_t options[]{
	    // video
	    { page_t::video, option_kind_t::choice, special_t::resolution, "Display", "Resolution",
	      "The game's size in pixels.", "", 0, 0, false, 0, true, nullptr, 0 },
	    { page_t::video, option_kind_t::choice, special_t::display, "Display", "Display mode",
	      "Exclusive fullscreen sets the display to the game's resolution; borderless keeps the desktop's and "
	      "alt-tabs at once. Both run equally fast.",
	      "", 0, 0, false, 0, true, display_choices, std::size( display_choices ) },
	    // the client draws Render scale's upscale and, in a window, Brightness and Intensity itself
	    // (platform/display_adjustments.h).
	    { page_t::video, option_kind_t::number, special_t::none, "Display", "Render scale",
	      "Draws the 3D view at this share of the resolution and stretches it to fill the screen: lower is faster "
	      "and blurrier.",
	      "mat_viewportscale", 0.25f, 1.0f, true, 0, false, nullptr, 0 },
	    { page_t::video, option_kind_t::number, special_t::none, "Display", "Brightness",
	      "The display gamma: lower is brighter.", "mat_monitorgamma", 1.6f, 2.6f, false, 1, false, nullptr, 0 },
	    { page_t::video, option_kind_t::number, special_t::none, "Display", "Intensity",
	      "Multiplies every colour on the screen: 1.0 leaves the picture as it is, higher is brighter.", "r_intensity",
	      0.2f, 2.0f, false, 1, false, nullptr, 0 },
	    { page_t::video, option_kind_t::number, special_t::none, "Display", "FPS cap",
	      "The highest frame rate the game draws at; the client keeps it across restarts.", "fps_max", 30.0f, 999.0f,
	      false, 0, false, nullptr, 0 },
	    { page_t::video, option_kind_t::toggle, special_t::none, "Display", "Vertical sync",
	      "Waits for the display before each frame: no tearing, more input delay.", "mat_vsync", 0, 1, false, 0, true,
	      nullptr, 0 },
	    { page_t::video, option_kind_t::number, special_t::none, "Display", "Field of view",
	      "How wide the view is, in degrees; the client keeps it through every load.", "cl_fov", 45.0f, 140.0f, false,
	      0, false, nullptr, 0 },
	    { page_t::video, option_kind_t::choice, special_t::none, "Quality", "Anti-aliasing",
	      "Smooths the edges of geometry.", "mat_antialias", 0, 0, false, 0, true, antialias_choices,
	      std::size( antialias_choices ) },
	    { page_t::video, option_kind_t::choice, special_t::none, "Quality", "Anisotropic filtering",
	      "Keeps textures sharp at steep angles.", "mat_forceaniso", 0, 0, false, 0, true, aniso_choices,
	      std::size( aniso_choices ) },
	    { page_t::video, option_kind_t::choice, special_t::none, "Quality", "Shader detail",
	      "The quality of lighting and surface shaders.", "gpu_level", 0, 0, false, 0, true, four_levels,
	      std::size( four_levels ) },
	    { page_t::video, option_kind_t::choice, special_t::none, "Quality", "Effect detail",
	      "Particles, decals and other effects.", "cpu_level", 0, 0, false, 0, true, three_levels,
	      std::size( three_levels ) },
	    { page_t::video, option_kind_t::choice, special_t::none, "Quality", "Model and texture detail",
	      "The resolution of textures and models.", "gpu_mem_level", 0, 0, false, 0, true, three_levels,
	      std::size( three_levels ) },
	    { page_t::video, option_kind_t::toggle, special_t::none, "Quality", "Motion blur",
	      "Blurs the view while it turns fast.", "mat_motion_blur_enabled", 0, 1, false, 0, true, nullptr, 0 },
	    { page_t::video, option_kind_t::toggle, special_t::none, "Quality", "Portal visibility optimization",
	      "Draws through portals only what their visibility sets say can be seen. Off by default; the client keeps "
	      "it through every load.",
	      "r_portal_use_pvs_optimization", 0, 1, false, 0, false, nullptr, 0 },
	    { page_t::video, option_kind_t::toggle, special_t::none, "Quality", "Screenshots with saves",
	      "Takes a screenshot with every save. Off by default, which makes saving faster; the client keeps it "
	      "through every load.",
	      "save_screenshot", 0, 1, false, 0, false, nullptr, 0 },
	    { page_t::video, option_kind_t::number, special_t::none, "Portal gun", "Portal gun field of view",
	      "How wide the portal gun is drawn, in degrees; the client keeps it through every load.", "cl_viewmodelfov",
	      40.0f, 90.0f, false, 0, false, nullptr, 0 },
	    // audio
	    { page_t::audio, option_kind_t::number, special_t::none, "Volume", "Master volume",
	      "Every sound the game makes.", "volume", 0.0f, 1.0f, true, 0, false, nullptr, 0 },
	    { page_t::audio, option_kind_t::number, special_t::none, "Volume", "Music volume",
	      "The soundtrack, on top of the master volume.", "snd_musicvolume", 0.0f, 1.0f, true, 0, false, nullptr, 0 },
	    { page_t::audio, option_kind_t::toggle, special_t::none, "Volume", "Mute in the background",
	      "No sound while the game window isn't focused.", "snd_mute_losefocus", 0, 1, false, 0, false, nullptr, 0 },
	    { page_t::audio, option_kind_t::number, special_t::none, "Voice", "Voice volume",
	      "Your coop partner's voice chat.", "voice_scale", 0.0f, 1.0f, true, 0, false, nullptr, 0 },
	    // the client's menu sounds: its own settings, which the client serves under these names like the
	    // game's cvars (settings/menu_sounds.h).
	    { page_t::audio, option_kind_t::toggle, special_t::none, "Menus", "Menu sounds",
	      "The client's menus play the game's own UI sounds when you point at, click and switch things.",
	      "p2sr_menu_sounds", 0, 1, false, 0, false, nullptr, 0 },
	    { page_t::audio, option_kind_t::number, special_t::none, "Menus", "Menu sound volume",
	      "How loud the menu sounds are, on top of the master volume.", "p2sr_menu_sounds_volume", 0.0f, 1.0f, true, 0,
	      false, nullptr, 0 },
	    // controls: the mouse, then every key a player binds.
	    { page_t::controls, option_kind_t::number, special_t::none, "Mouse", "Mouse sensitivity",
	      "How far the view turns for each count of the mouse.", "sensitivity", 0.01f, 20.0f, false, 2, false, nullptr,
	      0 },
	    { page_t::controls, option_kind_t::toggle, special_t::invert, "Mouse", "Invert mouse",
	      "Moving the mouse forward looks down.", "m_pitch", 0, 1, false, 0, false, nullptr, 0 },
	    { page_t::controls, option_kind_t::toggle, special_t::none, "Mouse", "Raw input",
	      "Reads the mouse directly, without the system's acceleration.", "m_rawinput", 0, 1, false, 0, false, nullptr,
	      0 },
	    // the keys: the game's actions and the client's.
	    { page_t::controls, option_kind_t::key, special_t::none, "Movement", "Move forward", "", "+forward", 0, 0,
	      false, 0, false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Movement", "Move back", "", "+back", 0, 0, false, 0,
	      false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Movement", "Move left", "", "+moveleft", 0, 0, false,
	      0, false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Movement", "Move right", "", "+moveright", 0, 0,
	      false, 0, false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Movement", "Jump", "", "+jump", 0, 0, false, 0, false,
	      nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Movement", "Duck", "", "+duck", 0, 0, false, 0, false,
	      nullptr, 0 },
	    // the client's Slow walk: a hold of its row (cvar_rows.h) through the Settings rows' bind, with the
	    // speed row after it.
	    { page_t::controls, option_kind_t::key, special_t::none, "Movement", "Slow walk",
	      "Hold it to walk at the Slow walk speed below: slower than the game's, never faster.",
	      "+p2sr_setting_on slow_walk", 0, 0, false, 0, false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Portal gun", "Fire blue portal", "", "+attack", 0, 0,
	      false, 0, false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Portal gun", "Fire orange portal", "", "+attack2", 0,
	      0, false, 0, false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Interaction", "Use", "Pick up and use things.",
	      "+use", 0, 0, false, 0, false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Interaction", "Zoom", "", "+zoom", 0, 0, false, 0,
	      false, nullptr, 0 },
	    // the client's own actions: console commands bound like any other, so the game's input runs them
	    // and its config keeps them.
	    { page_t::controls, option_kind_t::key, special_t::none, "Run", "Restart",
	      "Restart the challenge mode chamber the way the game's own Restart does. Out of challenge mode, reset "
	      "the fullgame or chapter run and start the category again.",
	      "p2sr_restart", 0, 0, false, 0, false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Run", "Switch robot",
	      "Solo Co-op: hand the keyboard and mouse to the other robot, letting go of held keys first.",
	      "p2sr_switch_robot", 0, 0, false, 0, false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Practice", "Reload level",
	      "Load the level again from its start, where the Restart key would only go back to it (Instant restarts).",
	      "p2sr_restart full", 0, 0, false, 0, false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Practice", "Save bookmark",
	      "Practice mode: save your position to the bookmark slot set in Settings.", "p2sr_practice save_bookmark", 0,
	      0, false, 0, false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Practice", "Load bookmark",
	      "Practice mode: go back to the bookmark slot set in Settings.", "p2sr_practice load_bookmark", 0, 0, false, 0,
	      false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Practice", "Save savestate",
	      "Practice mode, in a game started with Instant savestates: save to the savestate slot set in Settings.",
	      "p2sr_practice save_savestate", 0, 0, false, 0, false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Practice", "Load savestate",
	      "Practice mode, in a game started with Instant savestates: load the savestate slot set in Settings, on "
	      "the map it was saved on.",
	      "p2sr_practice load_savestate", 0, 0, false, 0, false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Practice", "Noclip",
	      "Practice mode: fly through walls, or stop.", "p2sr_practice noclip", 0, 0, false, 0, false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Practice", "Timescale",
	      "Practice mode: switch between normal speed and the practice timescale set in Settings.",
	      "p2sr_practice timescale", 0, 0, false, 0, false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Practice", "Restart segment",
	      "Practice mode: go back to the start of the segment that loops.", "p2sr_practice restart_segment", 0, 0,
	      false, 0, false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Practice", "Take over",
	      "Practice mode: play the run you compare with up to the point picked in Session settings, then you play on. "
	      "While the run plays, take the controls at once.",
	      "p2sr_takeover", 0, 0, false, 0, false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Practice", "Loop between bookmarks",
	      "Practice mode: loop the segment from bookmark 1 to bookmark 2 on this map, or stop the loop.",
	      "p2sr_practice loop_bookmarks", 0, 0, false, 0, false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Practice", "Loop between splits",
	      "Practice mode: loop the segment between the two split zones set in Settings, or stop the loop.",
	      "p2sr_practice loop_splits", 0, 0, false, 0, false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Practice", "Set slot serial",
	      "Practice mode: give the entity slot set in Settings the EHM serial set there, the next time its entity "
	      "is removed (custom EHM).",
	      "p2sr_practice slot_serial", 0, 0, false, 0, false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Viewsnaps", "Arm next snap",
	      "Sets your mouse for this map's next viewsnap: then one count up and one right lands the shot. Past the "
	      "last snap, puts your mouse back.",
	      "p2sr_viewsnap next", 0, 0, false, 0, false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Viewsnaps", "Previous snap",
	      "Arms the snap before the one armed.", "p2sr_viewsnap prev", 0, 0, false, 0, false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Viewsnaps", "Reset mouse",
	      "Puts back your sensitivity and the rest of your mouse settings from before the first snap.",
	      "p2sr_viewsnap reset", 0, 0, false, 0, false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Viewsnaps", "Record snap from this view",
	      "The first press keeps your view as a snap's start, the second adds the snap from there to your view now "
	      "to the route open in the route editor, else to your route for this map.",
	      "p2sr_viewsnap record", 0, 0, false, 0, false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Viewsnaps", "Route editor",
	      "Opens the viewsnap route editor over the game, or hides it.", "p2sr_viewsnap edit", 0, 0, false, 0, false,
	      nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Demos", "Hide UI",
	      "While a demo plays: hide the playback bar, the HUD and notices, or show them again.", "p2sr_playback hide",
	      0, 0, false, 0, false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Demos", "Hide playback bar",
	      "While a demo plays: hide only the playback bar and keep the HUD, or show the bar again.",
	      "p2sr_playback bar", 0, 0, false, 0, false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Demos", "Previous demo",
	      "While a fullgame run's demos play: go back to the run's demo before this one.", "p2sr_playback previous", 0,
	      0, false, 0, false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Demos", "Next demo",
	      "While a fullgame run's demos play: skip to the run's next demo.", "p2sr_playback next", 0, 0, false, 0,
	      false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Triggers", "Trigger editor",
	      "Practice mode: open the split trigger editor on this map.", "p2sr_trigger edit", 0, 0, false, 0, false,
	      nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Triggers", "Drop a split zone",
	      "Practice mode: drop a split zone where you stand, for the trigger editor.", "p2sr_trigger zone", 0, 0, false,
	      0, false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Coop", "Ping", "", "+mouse_menu", 0, 0, false, 0,
	      false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Coop", "Gestures", "", "+mouse_menu_taunt", 0, 0,
	      false, 0, false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Coop", "Remote view", "Your partner's view.",
	      "+remote_view", 0, 0, false, 0, false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Coop", "Voice chat", "", "+voicerecord", 0, 0, false,
	      0, false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Coop", "Chat", "", "say", 0, 0, false, 0, false,
	      nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Coop", "Team chat", "", "say_team", 0, 0, false, 0,
	      false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Game", "Quick save", "", "save quick", 0, 0, false, 0,
	      false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Game", "Quick load", "", "load quick", 0, 0, false, 0,
	      false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Game", "Pause", "", "pause", 0, 0, false, 0, false,
	      nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Game", "Screenshot", "", "jpeg", 0, 0, false, 0,
	      false, nullptr, 0 },
	    { page_t::controls, option_kind_t::key, special_t::none, "Game", "Console",
	      "Opens and closes the console: the client's own while its console is on.", "toggleconsole", 0, 0, false, 0,
	      false, nullptr, 0 },
	};

	inline constexpr std::size_t options_size = std::size( options );
	static_assert( options_size <= GameOptionsModel::max_options, "raise max_options" );

	// -- the defaults --

	// the values Reset and Restore defaults set: the game's own, or the client's where it keeps another
	// (remembered_cvar.h). an option missing here has none: the detail levels and the display. Invert
	// mouse's default is not inverted, whatever the sensitivity of its m_pitch.
	struct value_default_t {
		const char* m_variable;
		float       m_value;
	};

	inline constexpr value_default_t value_defaults[]{
	    { "mat_viewportscale", 1.0f },
	    { "mat_monitorgamma", 2.2f },
	    { "r_intensity", 1.0f },
	    { "fps_max", 300.0f },
	    { "r_portal_use_pvs_optimization", 0.0f },
	    { "save_screenshot", 0.0f },
	    { "cl_fov", 90.0f },
	    { "cl_viewmodelfov", 50.0f },
	    { "volume", 1.0f },
	    { "snd_musicvolume", 1.0f },
	    { "snd_mute_losefocus", 1.0f },
	    { "voice_scale", 1.0f },
	    { "p2sr_menu_sounds", 1.0f },
	    { "p2sr_menu_sounds_volume", settings::MenuSounds::default_volume },
	    { "sensitivity", 3.0f },
	    { "m_pitch", 0.022f },
	    { "m_rawinput", 1.0f },
	};

	// the game's default keys for the Controls page's actions, from its cfg/config_default.cfg. an
	// action missing here (the client's own, Team chat) is unbound by default and has no Reset: Clear
	// does that.
	struct default_bind_t {
		const char* m_key;
		const char* m_command;
	};

	inline constexpr default_bind_t default_binds[]{
	    { "w", "+forward" },       { "s", "+back" },        { "a", "+moveleft" },    { "d", "+moveright" },
	    { "SPACE", "+jump" },      { "CTRL", "+duck" },     { "MOUSE1", "+attack" }, { "MOUSE2", "+attack2" },
	    { "e", "+use" },           { "MOUSE3", "+zoom" },   { "f", "+mouse_menu" },  { "q", "+mouse_menu_taunt" },
	    { "TAB", "+remote_view" }, { "c", "+voicerecord" }, { "t", "say" },          { "F6", "save quick" },
	    { "F7", "load quick" },    { "PAUSE", "pause" },    { "F5", "jpeg" },        { "`", "toggleconsole" },
	};

	inline bool bound_by_default( const char* command ) noexcept {
		for( const default_bind_t& bind : default_binds ) {
			if( std::strcmp( bind.m_command, command ) == 0 )
				return true;
		}

		return false;
	}

	// -- small questions --

	inline bool same( float left, float right ) noexcept {
		return std::fabs( left - right ) < 0.0005f;
	}

	// the choice holding value; count when none does.
	inline std::size_t choice_of( const option_t& option, float value ) noexcept {
		for( std::size_t index = 0; index < option.m_choice_count; ++index ) {
			if( same( option.m_choices[ index ].m_value, value ) )
				return index;
		}

		return option.m_choice_count;
	}

	// the people's name of a key ("Space", "Mouse 1").
	inline const char* key_label( std::int32_t code ) noexcept {
		const char* name = settings::key_display_name( code );
		return name ? name : "?";
	}
	// the key codes a bind can be on go from 1 to here.
	inline constexpr std::int32_t key_end{ static_cast< std::int32_t >( bind_code_count ) };

	inline bool bindable( std::int32_t code ) noexcept {
		return code > settings::key_none && code < key_end;
	}

	// whether a switch is on at value: Invert mouse by its sign.
	inline bool switched_on( const option_t& option, float value ) noexcept {
		return option.m_special == special_t::invert ? value < 0.0f : !same( value, 0.0f );
	}

	inline bool valid( std::size_t option ) noexcept {
		return option < options_size;
	}

	// a number option's value as its row shows it: "35%", "2.2", "90".
	inline void number_text( char* buffer, std::size_t size, const option_t& option, float value ) {
		if( option.m_percent )
			std::snprintf( buffer, size, "%d%%", static_cast< int >( std::lround( value * 100.0f ) ) );
		else
			format_fixed( buffer, size, value, option.m_decimals );
	}
}
