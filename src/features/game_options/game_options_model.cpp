#include "game_options_model.h"

#include "elements/number_steps.h"
#include "settings/menu_sounds.h"
#include "settings/row_steps.h"
#include "settings/setting_binds.h"
#include "settings/settings_keys.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <memory>

namespace p2sr::game_options {
	namespace {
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

		// one option: a cvar of the game (or, for a key row, the command its
		// keys are bound to), with what the stock menu offers for it.
		struct option_t {
			page_t          m_page;
			option_kind_t   m_kind;
			special_t       m_special;
			const char*     m_section;  // its sub-section on the page; the options of one sit together
			const char*     m_label;
			const char*     m_description;
			const char*     m_variable;  // the cvar, or the bind command
			float           m_minimum;
			float           m_maximum;
			bool            m_percent;       // shown as 0-100 %
			int             m_decimals;      // shown with this many decimals
			bool            m_video_config;  // the stock video dialog saves it with mat_savechanges
			const choice_t* m_choices;
			std::size_t     m_choice_count;
		};

		constexpr choice_t antialias_choices[]{
		    { "Off", 1.0f }, { "2x MSAA", 2.0f }, { "4x MSAA", 4.0f }, { "8x MSAA", 8.0f } };
		constexpr choice_t aniso_choices[]{
		    { "Off", 1.0f }, { "2x", 2.0f }, { "4x", 4.0f }, { "8x", 8.0f }, { "16x", 16.0f } };
		constexpr choice_t four_levels[]{
		    { "Low", 0.0f }, { "Medium", 1.0f }, { "High", 2.0f }, { "Very high", 3.0f } };
		constexpr choice_t three_levels[]{ { "Low", 0.0f }, { "Medium", 1.0f }, { "High", 2.0f } };
		constexpr choice_t display_choices[]{
		    { "Exclusive fullscreen", 0.0f }, { "Windowed", 1.0f }, { "Borderless fullscreen", 2.0f } };

		// the resolutions offered when the display's can't be read; the
		// current one always joins them.
		constexpr os::display_size_t fallback_resolutions[]{
		    { 1280, 720 },  { 1280, 800 },  { 1366, 768 },  { 1440, 900 },  { 1600, 900 },
		    { 1680, 1050 }, { 1920, 1080 }, { 1920, 1200 }, { 2560, 1080 }, { 2560, 1440 },
		    { 2560, 1600 }, { 3440, 1440 }, { 3840, 2160 },
		};

		// the stock options menus' options a runner needs, in their order,
		// grouped into the sub-sections the navigation lists under each page.
		// the cvar names were read from the shipped engine.dll's strings
		// (mat_setvideomode takes width, height, windowed and an optional
		// no-border flag); one the game doesn't have is left out.
		const option_t options[]{
		    // video
		    { page_t::video, option_kind_t::choice, special_t::resolution, "Display", "Resolution",
		      "The game's size in pixels.", "", 0, 0, false, 0, true, nullptr, 0 },
		    { page_t::video, option_kind_t::choice, special_t::display, "Display", "Display mode",
		      "Exclusive fullscreen sets the display to the game's resolution; borderless keeps the desktop's and "
		      "alt-tabs at once. Both run equally fast.",
		      "", 0, 0, false, 0, true, display_choices, std::size( display_choices ) },
		    // the client draws Render scale's upscale and, in a window, Brightness
		    // and Intensity itself (platform/display_adjustments.h).
		    { page_t::video, option_kind_t::number, special_t::none, "Display", "Render scale",
		      "Draws the 3D view at this share of the resolution and stretches it to fill the screen: lower is faster "
		      "and blurrier.",
		      "mat_viewportscale", 0.25f, 1.0f, true, 0, false, nullptr, 0 },
		    { page_t::video, option_kind_t::number, special_t::none, "Display", "Brightness",
		      "The display gamma: lower is brighter.", "mat_monitorgamma", 1.6f, 2.6f, false, 1, false, nullptr, 0 },
		    { page_t::video, option_kind_t::number, special_t::none, "Display", "Intensity",
		      "Multiplies every colour on the screen: 1.0 leaves the picture as it is, higher is brighter.",
		      "r_intensity", 0.2f, 2.0f, false, 1, false, nullptr, 0 },
		    { page_t::video, option_kind_t::number, special_t::none, "Display", "FPS cap",
		      "The highest frame rate the game draws at; the client keeps it across restarts.", "fps_max", 30.0f,
		      999.0f, false, 0, false, nullptr, 0 },
		    { page_t::video, option_kind_t::toggle, special_t::none, "Display", "Vertical sync",
		      "Waits for the display before each frame: no tearing, more input delay.", "mat_vsync", 0, 1, false, 0,
		      true, nullptr, 0 },
		    { page_t::video, option_kind_t::number, special_t::none, "Display", "Field of view",
		      "How wide the view is, in degrees; the client keeps it through every load.", "cl_fov", 45.0f, 140.0f,
		      false, 0, false, nullptr, 0 },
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
		      "How wide the portal gun is drawn, in degrees; the client keeps it through every load.",
		      "cl_viewmodelfov", 40.0f, 90.0f, false, 0, false, nullptr, 0 },
		    // audio
		    { page_t::audio, option_kind_t::number, special_t::none, "Volume", "Master volume",
		      "Every sound the game makes.", "volume", 0.0f, 1.0f, true, 0, false, nullptr, 0 },
		    { page_t::audio, option_kind_t::number, special_t::none, "Volume", "Music volume",
		      "The soundtrack, on top of the master volume.", "snd_musicvolume", 0.0f, 1.0f, true, 0, false, nullptr,
		      0 },
		    { page_t::audio, option_kind_t::toggle, special_t::none, "Volume", "Mute in the background",
		      "No sound while the game window isn't focused.", "snd_mute_losefocus", 0, 1, false, 0, false, nullptr,
		      0 },
		    { page_t::audio, option_kind_t::number, special_t::none, "Voice", "Voice volume",
		      "Your coop partner's voice chat.", "voice_scale", 0.0f, 1.0f, true, 0, false, nullptr, 0 },
		    // the client's menu sounds: its own settings, which the
		    // client serves under these names like the game's cvars
		    // (settings/menu_sounds.h).
		    { page_t::audio, option_kind_t::toggle, special_t::none, "Menus", "Menu sounds",
		      "The client's menus play the game's own UI sounds when you point at, click and switch things.",
		      "p2sr_menu_sounds", 0, 1, false, 0, false, nullptr, 0 },
		    { page_t::audio, option_kind_t::number, special_t::none, "Menus", "Menu sound volume",
		      "How loud the menu sounds are, on top of the master volume.", "p2sr_menu_sounds_volume", 0.0f, 1.0f, true,
		      0, false, nullptr, 0 },
		    // controls: the mouse, then every key a player binds.
		    { page_t::controls, option_kind_t::number, special_t::none, "Mouse", "Mouse sensitivity",
		      "How far the view turns for each count of the mouse.", "sensitivity", 0.01f, 20.0f, false, 2, false,
		      nullptr, 0 },
		    { page_t::controls, option_kind_t::toggle, special_t::invert, "Mouse", "Invert mouse",
		      "Moving the mouse forward looks down.", "m_pitch", 0, 1, false, 0, false, nullptr, 0 },
		    { page_t::controls, option_kind_t::toggle, special_t::none, "Mouse", "Raw input",
		      "Reads the mouse directly, without the system's acceleration.", "m_rawinput", 0, 1, false, 0, false,
		      nullptr, 0 },
		    // the keys: the game's actions and the client's.
		    { page_t::controls, option_kind_t::key, special_t::none, "Movement", "Move forward", "", "+forward", 0, 0,
		      false, 0, false, nullptr, 0 },
		    { page_t::controls, option_kind_t::key, special_t::none, "Movement", "Move back", "", "+back", 0, 0, false,
		      0, false, nullptr, 0 },
		    { page_t::controls, option_kind_t::key, special_t::none, "Movement", "Move left", "", "+moveleft", 0, 0,
		      false, 0, false, nullptr, 0 },
		    { page_t::controls, option_kind_t::key, special_t::none, "Movement", "Move right", "", "+moveright", 0, 0,
		      false, 0, false, nullptr, 0 },
		    { page_t::controls, option_kind_t::key, special_t::none, "Movement", "Jump", "", "+jump", 0, 0, false, 0,
		      false, nullptr, 0 },
		    { page_t::controls, option_kind_t::key, special_t::none, "Movement", "Duck", "", "+duck", 0, 0, false, 0,
		      false, nullptr, 0 },
		    // the client's Slow walk: a hold of its row (cvar_rows.h)
		    // through the Settings rows' bind, with the speed row after it.
		    { page_t::controls, option_kind_t::key, special_t::none, "Movement", "Slow walk",
		      "Hold it to walk at the Slow walk speed below: slower than the game's, never faster.",
		      "+p2sr_setting_on slow_walk", 0, 0, false, 0, false, nullptr, 0 },
		    { page_t::controls, option_kind_t::key, special_t::none, "Portal gun", "Fire blue portal", "", "+attack", 0,
		      0, false, 0, false, nullptr, 0 },
		    { page_t::controls, option_kind_t::key, special_t::none, "Portal gun", "Fire orange portal", "", "+attack2",
		      0, 0, false, 0, false, nullptr, 0 },
		    { page_t::controls, option_kind_t::key, special_t::none, "Interaction", "Use", "Pick up and use things.",
		      "+use", 0, 0, false, 0, false, nullptr, 0 },
		    { page_t::controls, option_kind_t::key, special_t::none, "Interaction", "Zoom", "", "+zoom", 0, 0, false, 0,
		      false, nullptr, 0 },
		    // the client's own actions: console commands bound like any
		    // other, so the game's input runs them and its config keeps them.
		    { page_t::controls, option_kind_t::key, special_t::none, "Run", "Restart",
		      "Restart the challenge mode chamber the way the game's own Restart does. Out of challenge mode, reset "
		      "the fullgame or chapter run and start the category again.",
		      "p2sr_restart", 0, 0, false, 0, false, nullptr, 0 },
		    { page_t::controls, option_kind_t::key, special_t::none, "Run", "Switch robot",
		      "Solo Co-op: hand the keyboard and mouse to the other robot, letting go of held keys first.",
		      "p2sr_switch_robot", 0, 0, false, 0, false, nullptr, 0 },
		    { page_t::controls, option_kind_t::key, special_t::none, "Practice", "Save bookmark",
		      "Practice mode: save your position to the bookmark slot set in Settings.", "p2sr_practice save_bookmark",
		      0, 0, false, 0, false, nullptr, 0 },
		    { page_t::controls, option_kind_t::key, special_t::none, "Practice", "Load bookmark",
		      "Practice mode: go back to the bookmark slot set in Settings.", "p2sr_practice load_bookmark", 0, 0,
		      false, 0, false, nullptr, 0 },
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
		      "Opens the viewsnap route editor over the game, or hides it.", "p2sr_viewsnap edit", 0, 0, false, 0,
		      false, nullptr, 0 },
		    { page_t::controls, option_kind_t::key, special_t::none, "Demos", "Hide UI",
		      "While a demo plays: hide the playback bar, the HUD and notices, or show them again.",
		      "p2sr_playback hide", 0, 0, false, 0, false, nullptr, 0 },
		    { page_t::controls, option_kind_t::key, special_t::none, "Demos", "Hide playback bar",
		      "While a demo plays: hide only the playback bar and keep the HUD, or show the bar again.",
		      "p2sr_playback bar", 0, 0, false, 0, false, nullptr, 0 },
		    { page_t::controls, option_kind_t::key, special_t::none, "Demos", "Previous demo",
		      "While a fullgame run's demos play: go back to the run's demo before this one.", "p2sr_playback previous",
		      0, 0, false, 0, false, nullptr, 0 },
		    { page_t::controls, option_kind_t::key, special_t::none, "Demos", "Next demo",
		      "While a fullgame run's demos play: skip to the run's next demo.", "p2sr_playback next", 0, 0, false, 0,
		      false, nullptr, 0 },
		    { page_t::controls, option_kind_t::key, special_t::none, "Triggers", "Trigger editor",
		      "Practice mode: open the split trigger editor on this map.", "p2sr_trigger edit", 0, 0, false, 0, false,
		      nullptr, 0 },
		    { page_t::controls, option_kind_t::key, special_t::none, "Triggers", "Drop a split zone",
		      "Practice mode: drop a split zone where you stand, for the trigger editor.", "p2sr_trigger zone", 0, 0,
		      false, 0, false, nullptr, 0 },
		    { page_t::controls, option_kind_t::key, special_t::none, "Coop", "Ping", "", "+mouse_menu", 0, 0, false, 0,
		      false, nullptr, 0 },
		    { page_t::controls, option_kind_t::key, special_t::none, "Coop", "Gestures", "", "+mouse_menu_taunt", 0, 0,
		      false, 0, false, nullptr, 0 },
		    { page_t::controls, option_kind_t::key, special_t::none, "Coop", "Remote view", "Your partner's view.",
		      "+remote_view", 0, 0, false, 0, false, nullptr, 0 },
		    { page_t::controls, option_kind_t::key, special_t::none, "Coop", "Voice chat", "", "+voicerecord", 0, 0,
		      false, 0, false, nullptr, 0 },
		    { page_t::controls, option_kind_t::key, special_t::none, "Coop", "Chat", "", "say", 0, 0, false, 0, false,
		      nullptr, 0 },
		    { page_t::controls, option_kind_t::key, special_t::none, "Coop", "Team chat", "", "say_team", 0, 0, false,
		      0, false, nullptr, 0 },
		    { page_t::controls, option_kind_t::key, special_t::none, "Game", "Quick save", "", "save quick", 0, 0,
		      false, 0, false, nullptr, 0 },
		    { page_t::controls, option_kind_t::key, special_t::none, "Game", "Quick load", "", "load quick", 0, 0,
		      false, 0, false, nullptr, 0 },
		    { page_t::controls, option_kind_t::key, special_t::none, "Game", "Pause", "", "pause", 0, 0, false, 0,
		      false, nullptr, 0 },
		    { page_t::controls, option_kind_t::key, special_t::none, "Game", "Screenshot", "", "jpeg", 0, 0, false, 0,
		      false, nullptr, 0 },
		    { page_t::controls, option_kind_t::key, special_t::none, "Game", "Console",
		      "Opens and closes the console: the client's own while its console is on.", "toggleconsole", 0, 0, false,
		      0, false, nullptr, 0 },
		};

		constexpr std::size_t options_size = std::size( options );
		static_assert( options_size <= GameOptionsModel::max_options, "raise max_options" );

		// the values Reset and Restore defaults set: the game's own, as
		// its console reports them, or the client's where it keeps another
		// (remembered_cvar.h). an
		// option missing here has none: the detail levels and the display,
		// which the game picks for the hardware. Invert mouse's default is
		// not inverted, whatever the sensitivity of its m_pitch.
		struct value_default_t {
			const char* m_variable;
			float       m_value;
		};
		constexpr value_default_t value_defaults[]{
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

		// the game's default keys for the Controls page's actions, from its
		// cfg/config_default.cfg. an action missing here (the client's
		// own, Team chat) is unbound by default and has no Reset: Clear
		// does that.
		struct default_bind_t {
			const char* m_key;
			const char* m_command;
		};
		constexpr default_bind_t default_binds[]{
		    { "w", "+forward" },       { "s", "+back" },        { "a", "+moveleft" },    { "d", "+moveright" },
		    { "SPACE", "+jump" },      { "CTRL", "+duck" },     { "MOUSE1", "+attack" }, { "MOUSE2", "+attack2" },
		    { "e", "+use" },           { "MOUSE3", "+zoom" },   { "f", "+mouse_menu" },  { "q", "+mouse_menu_taunt" },
		    { "TAB", "+remote_view" }, { "c", "+voicerecord" }, { "t", "say" },          { "F6", "save quick" },
		    { "F7", "load quick" },    { "PAUSE", "pause" },    { "F5", "jpeg" },        { "`", "toggleconsole" },
		};

		bool has_default_keys( const char* command ) noexcept {
			for( const default_bind_t& bind : default_binds ) {
				if( std::strcmp( bind.m_command, command ) == 0 )
					return true;
			}

			return false;
		}

		// what a key does with command added: after the rest, but a held
		// command ("+jump") goes last: the game runs a bind that starts with
		// one again when the key goes up, so the rest of it would run twice.
		std::string with_command( const std::string& previous, const char* command ) {
			if( previous.empty( ) )
				return command;
			if( previous[ 0 ] == '+' && command[ 0 ] != '+' )
				return std::string{ command } + "; " + previous;
			return previous + "; " + command;
		}

		bool same( float left, float right ) noexcept {
			return std::fabs( left - right ) < 0.0005f;
		}

		// the choice holding value; count when none does.
		std::size_t choice_of( const option_t& option, float value ) noexcept {
			for( std::size_t index = 0; index < option.m_choice_count; ++index ) {
				if( same( option.m_choices[ index ].m_value, value ) )
					return index;
			}

			return option.m_choice_count;
		}

		// the usual aspect ratios, and how far a size may be from one (1366 x
		// 768 is 16:9, 3440 x 1440 and 2560 x 1080 are 21:9).
		struct aspect_t {
			const char* m_name;
			double      m_ratio;
		};
		constexpr aspect_t aspects[]{ { "4:3", 4.0 / 3.0 },     { "5:4", 5.0 / 4.0 },   { "3:2", 3.0 / 2.0 },
		                              { "16:10", 16.0 / 10.0 }, { "16:9", 16.0 / 9.0 }, { "21:9", 21.0 / 9.0 },
		                              { "32:9", 32.0 / 9.0 } };
		constexpr double   aspect_tolerance = 0.03;

		std::int32_t greatest_divisor( std::int32_t left, std::int32_t right ) noexcept {
			while( right != 0 ) {
				const std::int32_t rest = left % right;
				left                    = right;
				right                   = rest;
			}

			return left;
		}

		void set_bind( bind_table_t& binds, std::int32_t code, const char* command ) noexcept {
			auto& slot = binds.m_commands[ static_cast< std::size_t >( code ) ];
			copy_text( slot.data( ), slot.size( ), command );
		}

		// the people's name of a key ("Space", "Mouse 1").
		const char* key_label( std::int32_t code ) noexcept {
			const char* name = settings::key_display_name( code );
			return name ? name : "?";
		}

		bool valid( std::size_t option ) noexcept {
			return option < options_size;
		}

		// a number option's value as its row shows it: "35%", "2.2", "90".
		void number_text( char* buffer, std::size_t size, const option_t& option, float value ) {
			if( option.m_percent )
				std::snprintf( buffer, size, "%d%%", static_cast< int >( std::lround( value * 100.0f ) ) );
			else
				format_fixed( buffer, size, value, option.m_decimals );
		}
	}

	std::int32_t next_focus( const option_row_t* rows, std::size_t count, std::int32_t page, std::int32_t section,
	                         std::int32_t focus, std::int32_t move ) noexcept {
		// the shown rows' places: the first, the last, and the focused one's.
		std::size_t first = count;
		std::size_t last  = count;
		std::size_t at    = count;
		for( std::size_t index = 0; rows && index < count; ++index ) {
			const option_row_t& row = rows[ index ];
			if( row.m_heading || row.m_page != page || ( section >= 0 && row.m_section != section ) )
				continue;

			first = first == count ? index : first;
			last  = index;
			at    = row.m_id == focus ? index : at;
		}
		if( first == count )
			return -1;

		if( move == focus_first || move == focus_last )
			return rows[ move == focus_first ? first : last ].m_id;
		if( at == count )
			return rows[ move > 0 ? first : last ].m_id;

		// the next shown row that way; the focused one at an end.
		const std::size_t end  = move > 0 ? last : first;
		std::size_t       next = at;
		while( next != end ) {
			next                    = move > 0 ? next + 1 : next - 1;
			const option_row_t& row = rows[ next ];
			if( !row.m_heading && row.m_page == page && ( section < 0 || row.m_section == section ) )
				return row.m_id;
		}

		return focus;
	}

	const char* aspect_name( std::int32_t width, std::int32_t height ) noexcept {
		if( width <= 0 || height <= 0 )
			return nullptr;

		const double ratio = static_cast< double >( width ) / height;
		for( const aspect_t& aspect : aspects ) {
			if( std::fabs( ratio / aspect.m_ratio - 1.0 ) <= aspect_tolerance )
				return aspect.m_name;
		}

		return nullptr;
	}

	void resolution_label( char* buffer, std::size_t size, std::int32_t width, std::int32_t height ) noexcept {
		if( !buffer || size == 0 )
			return;

		// U+00D7, the multiplication sign, in UTF-8. a ratio that isn't a
		// usual one says something when its terms are small ("5:3");
		// 683:384 doesn't.
		const char*        aspect  = aspect_name( width, height );
		const std::int32_t divisor = width > 0 && height > 0 ? greatest_divisor( width, height ) : 1;
		if( aspect )
			std::snprintf( buffer, size, "%d \xC3\x97 %d (%s)", width, height, aspect );
		else if( width / divisor <= 32 && height / divisor <= 32 )
			std::snprintf( buffer, size, "%d \xC3\x97 %d (%d:%d)", width, height, width / divisor, height / divisor );
		else
			std::snprintf( buffer, size, "%d \xC3\x97 %d", width, height );
	}

	GameOptionsModel::GameOptionsModel( const sources_t& sources ) : m_sources( sources ) {
	}

	std::size_t GameOptionsModel::option_count( ) noexcept {
		return options_size;
	}

	std::size_t GameOptionsModel::option_at( std::size_t position ) const noexcept {
		if( position < options_size )
			return position;

		position -= options_size;
		if( position < m_setting_bind_count )
			return setting_bind_base + position;

		position -= m_setting_bind_count;
		return position < m_custom_action_count ? custom_action_base + position : no_option;
	}

	bool GameOptionsModel::key_option( std::size_t option ) const noexcept {
		return key_command( option ) != nullptr;
	}

	const char* GameOptionsModel::key_command( std::size_t option ) const noexcept {
		if( valid( option ) )
			return options[ option ].m_kind == option_kind_t::key ? options[ option ].m_variable : nullptr;

		if( option >= custom_action_base )
			return option - custom_action_base < m_custom_action_count
			           ? m_custom_actions[ option - custom_action_base ].m_command
			           : nullptr;

		return option >= setting_bind_base && option - setting_bind_base < m_setting_bind_count
		           ? m_setting_binds[ option - setting_bind_base ].m_command
		           : nullptr;
	}

	const char* GameOptionsModel::key_label_of( std::size_t option ) const noexcept {
		if( valid( option ) )
			return options[ option ].m_label;

		if( option >= custom_action_base )
			return option - custom_action_base < m_custom_action_count
			           ? m_custom_actions[ option - custom_action_base ].m_label
			           : "";

		return option >= setting_bind_base && option - setting_bind_base < m_setting_bind_count
		           ? m_setting_binds[ option - setting_bind_base ].m_label
		           : "";
	}

	std::size_t GameOptionsModel::add_setting_bind( const char* command ) {
		settings::bind_kind_t kind{ };
		std::string           setting;
		if( !settings::parse_setting_bind( command, kind, setting ) )
			return no_option;

		// the row as the game's binds would list it, then kept.
		const std::string text = settings::setting_bind( kind, setting.c_str( ) );
		const std::size_t own  = find( text.c_str( ) );
		if( valid( own ) )
			return own;

		std::size_t found{ };
		while( found < m_setting_bind_count && text != m_setting_binds[ found ].m_command )
			++found;
		if( found == m_setting_bind_count ) {
			if( m_setting_bind_count >= max_setting_binds )
				return no_option;

			m_setting_binds[ m_setting_bind_count++ ] = { };
			copy_text( m_setting_binds[ found ].m_command, text );
		}
		m_setting_binds[ found ].m_kept = true;
		read_setting_binds( );
		build( );

		return find( text.c_str( ) );
	}

	bool GameOptionsModel::value_row( std::size_t index, settings::value_row_t& row ) const {
		if( !valid( index ) || options[ index ].m_kind != option_kind_t::number || !m_values[ index ].m_present )
			return false;

		const option_t& option = options[ index ];
		const double    scale  = option.m_percent ? 100.0 : 1.0;
		row                    = { option.m_variable,
		                           option.m_label,
		                           option.m_minimum * scale,
		                           option.m_maximum * scale,
		                           m_values[ index ].m_value * scale,
		                           option.m_percent || option.m_decimals == 0,
		                           option.m_percent };
		return true;
	}

	bool GameOptionsModel::current_text( std::size_t index, std::string& text ) {
		read( );
		if( !valid( index ) || !m_values[ index ].m_present )
			return false;

		const option_t& option = options[ index ];
		const float     value  = m_values[ index ].m_value;
		switch( option.m_kind ) {
		case option_kind_t::number:
			// a percent as its row shows it, without the float's last digits.
			text = format_decimal( option.m_percent ? std::round( value * 10000.0f ) / 100.0f : value );
			return true;

		case option_kind_t::toggle:
			text = ( option.m_special == special_t::invert ? value < 0.0f : !same( value, 0.0f ) ) ? "1" : "0";
			return true;

		case option_kind_t::choice:
			if( option.m_special != special_t::none )
				return false;
			text = format_decimal( value );
			return true;

		case option_kind_t::key:
		case option_kind_t::bound:
			break;
		}

		return false;
	}

	bool GameOptionsModel::press_value( settings::bind_kind_t kind, const settings::value_pair_t& pair, bool pressed ) {
		// the value now: the page may never have been open.
		read( );
		settings::value_row_t row{ };
		double                value{ };
		const std::size_t     index = find( pair.m_name.c_str( ) );
		if( !value_row( index, row ) )
			return false;

		return !settings::press_value( kind, pair, row.m_value, pressed, value ) ||
		       set_value( index, settings::value_text( value ).c_str( ) );
	}

	void GameOptionsModel::relist( ) {
		// the setting binds' ids follow their order, which can change here.
		const auto list_again = [ this ]( std::size_t& option, const std::string& command ) {
			if( option == no_option || option < setting_bind_base )
				return;
			const std::size_t found = find( command.c_str( ) );
			option                  = found < setting_bind_base ? no_option : found;
		};
		const auto command_of = [ this ]( std::size_t option ) {
			const char* command = key_command( option );
			return std::string{ command ? command : "" };
		};
		const std::string capturing = command_of( m_capturing );
		const std::string last      = command_of( m_last_option );
		read_setting_binds( );
		read_bound_keys( );
		list_again( m_capturing, capturing );
		list_again( m_last_option, last );
		build( );
	}

	void GameOptionsModel::drop_kept( const char* command ) noexcept {
		for( std::size_t index = 0; index < m_setting_bind_count; ++index ) {
			if( std::strcmp( m_setting_binds[ index ].m_command, command ) == 0 )
				m_setting_binds[ index ].m_kept = false;
		}
	}

	void GameOptionsModel::read_setting_binds( ) {
		// the kept rows, then every setting bind on a key, once each.
		std::size_t count{ };
		for( std::size_t index = 0; index < m_setting_bind_count; ++index ) {
			if( m_setting_binds[ index ].m_kept )
				m_setting_binds[ count++ ] = m_setting_binds[ index ];
		}
		m_setting_bind_count = count;
		for( std::int32_t code = 1; code < static_cast< std::int32_t >( bind_code_count ); ++code ) {
			for( const std::string& part :
			     settings::bind_parts( m_binds.m_commands[ static_cast< std::size_t >( code ) ].data( ) ) ) {
				settings::bind_kind_t kind{ };
				std::string           setting;
				if( m_setting_bind_count >= max_setting_binds ||
				    !settings::parse_setting_bind( part.c_str( ), kind, setting ) )
					continue;

				// a bind a key row of the page's own stands for (Slow walk) is
				// listed there.
				const std::string text  = settings::setting_bind( kind, setting.c_str( ) );
				bool              known = valid( find( text.c_str( ) ) );
				for( std::size_t index = 0; index < m_setting_bind_count && !known; ++index )
					known = text == m_setting_binds[ index ].m_command;
				if( known )
					continue;

				m_setting_binds[ m_setting_bind_count ] = { };
				copy_text( m_setting_binds[ m_setting_bind_count++ ].m_command, text );
			}
		}

		// each row named after its Settings row and what the key does.
		for( std::size_t index = 0; index < m_setting_bind_count; ++index ) {
			setting_bind_row_t&   row = m_setting_binds[ index ];
			settings::bind_kind_t kind{ };
			std::string           setting;
			settings::parse_setting_bind( row.m_command, kind, setting );
			settings::value_pair_t pair;
			const bool values = settings::number_bind( kind ) && settings::parse_value_pair( setting, pair );
			if( values )
				setting = pair.m_name;
			const std::size_t option      = find( setting.c_str( ) );
			const char*       label       = nullptr;
			const char*       description = nullptr;
			if( valid( option ) )
				label = options[ option ].m_label;
			else if( !m_sources.m_setting_text ||
			         !m_sources.m_setting_text( m_sources.m_context, setting.c_str( ), label, description ) || !label )
				label = setting.c_str( );
			std::string kind_label = values ? settings::values_label( kind, pair ) : settings::bind_kind_label( kind );
			kind_label[ 0 ]        = lowercase( kind_label[ 0 ] );
			std::snprintf( row.m_label, sizeof( row.m_label ), "%s: %s", label, kind_label.c_str( ) );
		}

		// by name, so the list doesn't move with the keys.
		std::sort( m_setting_binds.begin( ),
		           m_setting_binds.begin( ) + static_cast< std::ptrdiff_t >( m_setting_bind_count ),
		           []( const setting_bind_row_t& left, const setting_bind_row_t& right ) {
			           return std::strcmp( left.m_label, right.m_label ) < 0;
		           } );
	}

	void GameOptionsModel::read_custom_actions( ) {
		m_custom_action_count = 0;
		while( m_sources.m_custom_action && m_custom_action_count < max_custom_actions ) {
			custom_action_row_t& row = m_custom_actions[ m_custom_action_count ];
			row                      = { };
			if( !m_sources.m_custom_action( m_sources.m_context, m_custom_action_count, row.m_command,
			                                sizeof( row.m_command ), row.m_label, sizeof( row.m_label ) ) )
				break;
			++m_custom_action_count;
		}
	}

	void GameOptionsModel::read( ) {
		for( std::size_t index = 0; index < options_size; ++index ) {
			const option_t& option = options[ index ];
			value_t&        value  = m_values[ index ];
			value                  = { };
			if( option.m_kind == option_kind_t::key )
				value.m_present = true;
			else if( option.m_special == special_t::resolution || option.m_special == special_t::display )
				value.m_present = m_video_known;
			else if( m_sources.m_variable )
				value.m_present = m_sources.m_variable( m_sources.m_context, option.m_variable, value.m_value );
		}
	}

	void GameOptionsModel::read_binds( ) {
		m_binds = { };
		if( !m_sources.m_binding )
			return;

		for( std::int32_t code = 1; code < static_cast< std::int32_t >( bind_code_count ); ++code )
			set_bind( m_binds, code, m_sources.m_binding( m_sources.m_context, code ) );
		read_setting_binds( );
		read_custom_actions( );
		read_bound_keys( );
	}

	void GameOptionsModel::read_bound_keys( ) {
		std::vector< key_remap_t > remaps;
		for( key_remap_t remap;
		     m_sources.m_key_remap && m_sources.m_key_remap( m_sources.m_context, remaps.size( ), remap ); remap = { } )
			remaps.push_back( std::move( remap ) );

		// each command by its row's name on Controls, a setting bind with its section.
		const auto text = []( void* context, const std::string& command, key_text_t& named ) {
			const auto& model = *static_cast< const GameOptionsModel* >( context );
			for( std::size_t position = 0; model.option_at( position ) != no_option; ++position ) {
				const std::size_t option = model.option_at( position );
				if( model.key_option( option ) && command == model.key_command( option ) ) {
					named.m_label = model.key_label_of( option );
					named.m_own   = option < options_size;
					named.m_where = model.setting_section( command.c_str( ) );
					return true;
				}
			}

			return false;
		};
		m_bound_keys = bound_keys( m_binds, remaps, text, this );
		if( m_bound_keys.size( ) > max_bound_keys )
			m_bound_keys.resize( max_bound_keys );
	}

	std::string GameOptionsModel::setting_section( const char* command ) const {
		settings::bind_kind_t  kind{ };
		std::string            setting;
		settings::value_pair_t pair;
		if( !settings::parse_setting_bind( command, kind, setting ) )
			return { };
		if( settings::number_bind( kind ) && settings::parse_value_pair( setting, pair ) )
			setting = pair.m_name;

		// a game option's section on its page, else the Settings row's.
		const std::size_t option  = find( setting.c_str( ) );
		const char*       section = valid( option ) ? options[ option ].m_section
		                            : m_sources.m_setting_section
		                                ? m_sources.m_setting_section( m_sources.m_context, setting.c_str( ) )
		                                : nullptr;
		return section && section[ 0 ] ? section : "Settings";
	}

	const bound_key_t* GameOptionsModel::bound_key( std::size_t option ) const noexcept {
		return option >= key_base && option - key_base < m_bound_keys.size( ) ? &m_bound_keys[ option - key_base ]
		                                                                      : nullptr;
	}

	void GameOptionsModel::set_display_sizes( const os::display_size_t* sizes, std::size_t count ) noexcept {
		m_display_size_count = 0;
		for( std::size_t index = 0; sizes && index < count && m_display_size_count < m_display_sizes.size( ); ++index )
			m_display_sizes[ m_display_size_count++ ] = sizes[ index ];
	}

	void GameOptionsModel::refresh( ) {
		video_mode_t mode{ 0, 0, display_mode_t::unknown };
		m_video_known = m_sources.m_video_mode && m_sources.m_video_mode( m_sources.m_context, mode ) &&
		                mode.m_width > 0 && mode.m_height > 0;
		m_video = mode;
		if( mode.m_display != display_mode_t::unknown )
			m_display = mode.m_display;

		// the display's sizes, or the common ones, and the current size.
		const bool                display = m_display_size_count > 0;
		const os::display_size_t* sizes   = display ? m_display_sizes.data( ) : fallback_resolutions;
		const std::size_t         count   = display ? m_display_size_count : std::size( fallback_resolutions );
		m_resolution_count                = 0;
		for( std::size_t index = 0; index < count; ++index )
			os::add_display_size( m_resolutions.data( ), m_resolutions.size( ), m_resolution_count,
			                      sizes[ index ].m_width, sizes[ index ].m_height );
		if( m_video_known )
			os::add_display_size( m_resolutions.data( ), m_resolutions.size( ), m_resolution_count, m_video.m_width,
			                      m_video.m_height );
		read( );
		read_binds( );
		read_client_rows( );
		build( );
	}

	// what add_client_row fills: the model and the page being read.
	namespace {
		struct client_sink_t {
			void*  m_model;
			page_t m_page;
		};
	}

	void GameOptionsModel::read_client_rows( ) {
		m_client_row_count = 0;
		for( std::size_t page = 0; m_client_rows_source && page < page_count; ++page ) {
			client_sink_t sink{ this, static_cast< page_t >( page ) };
			m_client_rows_source( m_client_rows_context, sink.m_page, &add_client_row, &sink );
		}
	}

	void GameOptionsModel::add_client_row( void* sink, const settings::search_entry_t& entry ) {
		const auto&       to    = *static_cast< client_sink_t* >( sink );
		GameOptionsModel& model = *static_cast< GameOptionsModel* >( to.m_model );
		if( model.m_client_row_count >= max_client_rows || entry.m_item < 0 )
			return;

		client_row_t& row = model.m_client_rows[ model.m_client_row_count++ ];
		row               = { };
		row.m_page        = to.m_page;
		row.m_setting     = entry.m_item;
		row.m_section     = entry.m_section_index;
		copy_text( row.m_section_label, entry.m_section ? entry.m_section : "" );
		copy_text( row.m_label, entry.m_label ? entry.m_label : "" );
		copy_text( row.m_description, entry.m_description ? entry.m_description : "" );
		copy_text( row.m_name, entry.m_keywords ? entry.m_keywords : "" );
	}

	std::int32_t GameOptionsModel::client_setting( std::int32_t option ) const noexcept {
		const auto index = static_cast< std::size_t >( option ) - client_row_base;
		return option >= 0 && static_cast< std::size_t >( option ) >= client_row_base && index < m_client_row_count
		           ? m_client_rows[ index ].m_setting
		           : -1;
	}

	std::int32_t GameOptionsModel::client_option( std::int32_t setting ) const noexcept {
		for( std::size_t index = 0; setting >= 0 && index < m_client_row_count; ++index ) {
			if( m_client_rows[ index ].m_setting == setting )
				return static_cast< std::int32_t >( client_row_base + index );
		}

		return -1;
	}

	void GameOptionsModel::build_client_rows( std::int32_t ( &page_sections )[ page_count ] ) {
		for( std::size_t page = 0; page < page_count; ++page ) {
			m_own_sections[ page ] = page_sections[ page ];
			m_slot_count[ page ]   = 0;
		}

		// each client section: the own sub-section of the same name it joins
		// (-1 for none), and the sub-section after which a page's first such
		// join shows the client's rows. The rest keep a place of their own.
		std::int32_t join[ page_count ][ max_client_sections ];
		std::int32_t split[ page_count ];
		for( std::size_t page = 0; page < page_count; ++page ) {
			split[ page ] = -1;
			for( std::int32_t& section : join[ page ] )
				section = -1;
		}
		for( std::size_t index = 0; index < m_client_row_count; ++index ) {
			const client_row_t& client = m_client_rows[ index ];
			const auto          page   = static_cast< std::size_t >( client.m_page );
			const auto          k      = static_cast< std::size_t >( client.m_section );
			if( k >= max_client_sections )
				continue;

			m_slot_count[ page ] = std::max( m_slot_count[ page ], k + 1 );
			for( std::size_t section = 0; section < m_section_count; ++section ) {
				const option_section_t& own = m_sections[ section ];
				if( own.m_page == static_cast< std::int32_t >( page ) &&
				    std::strcmp( own.m_label, client.m_section_label ) == 0 )
					join[ page ][ k ] = own.m_index;
			}
		}

		// a join to the page's last own sub-section is the end of the page;
		// the first other one is where the page's rows split.
		for( std::size_t page = 0; page < page_count; ++page ) {
			std::int32_t unjoined{ };
			for( std::size_t k = 0; k < m_slot_count[ page ]; ++k ) {
				std::int32_t& at = join[ page ][ k ];
				if( at >= 0 && at < m_own_sections[ page ] - 1 && split[ page ] < 0 )
					split[ page ] = at;
				if( at >= 0 && at != split[ page ] )
					at = m_own_sections[ page ] - 1;

				// seg: 0 before the split; the end of the page is seg 1 past one.
				const std::int32_t end_seg = split[ page ] >= 0 ? 1 : 0;
				m_slots[ page ][ k ]       = { at == split[ page ] && at >= 0 ? 0 : end_seg,
                                         at >= 0 ? -1 : m_own_sections[ page ] + unjoined++ };
			}
		}

		// each row under its section's heading; the page shows the rows,
		// these keep their places (option_row_t::m_client).
		std::int32_t last_section{ -1 };
		page_t       last_page{ };
		for( std::size_t index = 0; index < m_client_row_count && m_count < max_rows; ++index ) {
			const client_row_t& client = m_client_rows[ index ];
			const auto          page   = static_cast< std::size_t >( client.m_page );
			const auto          k =
			    static_cast< std::size_t >( std::min< std::int32_t >( client.m_section, max_client_sections - 1 ) );
			const std::int32_t seg     = m_slots[ page ][ k ].m_seg;
			const std::int32_t place   = m_slots[ page ][ k ].m_place;
			const std::int32_t section = place >= 0 ? place : join[ page ][ k ];
			// a new section, unless it is joined to one of the page's own
			// (its section and heading are the page's).
			const bool new_section = client.m_page != last_page || static_cast< std::int32_t >( k ) != last_section;
			last_page              = client.m_page;
			last_section           = static_cast< std::int32_t >( k );
			if( new_section && place >= 0 ) {
				page_sections[ page ]++;
				if( m_section_count < max_sections ) {
					option_section_t& entry = m_sections[ m_section_count++ ];
					entry                   = { };
					entry.m_index           = section;
					entry.m_page            = static_cast< std::int32_t >( client.m_page );
					copy_text( entry.m_label, client.m_section_label );
				}
				if( m_count >= max_rows - 1 )
					break;
				option_row_t& heading = m_rows[ m_count++ ];
				heading               = { };
				heading.m_id          = -1;
				heading.m_page        = static_cast< std::int32_t >( client.m_page );
				heading.m_section     = section;
				heading.m_seg         = seg;
				heading.m_client      = true;
				heading.m_heading     = true;
				copy_text( heading.m_label, client.m_section_label );
			}

			option_row_t& row = m_rows[ m_count++ ];
			row               = { };
			row.m_id          = static_cast< std::int32_t >( client_row_base + index );
			row.m_page        = static_cast< std::int32_t >( client.m_page );
			row.m_section     = section;
			row.m_seg         = seg;
			row.m_client      = true;
			copy_text( row.m_label, client.m_label );
			copy_text( row.m_description, client.m_description );
		}

		// the page's own rows after the split are the page's second part, and
		// every page's rows go in order: its first part, the client's rows
		// that join it, the second part, the rest of the client's.
		for( std::size_t index = 0; index < m_count; ++index ) {
			option_row_t& row = m_rows[ index ];
			if( !row.m_client && split[ row.m_page ] >= 0 && row.m_section > split[ row.m_page ] )
				row.m_seg = 1;
		}
		std::stable_sort( m_rows.begin( ), m_rows.begin( ) + static_cast< std::ptrdiff_t >( m_count ),
		                  []( const option_row_t& left, const option_row_t& right ) {
			                  return left.m_page != right.m_page ? left.m_page < right.m_page
			                                                     : left.m_seg * 2 + ( left.m_client ? 1 : 0 ) <
			                                                           right.m_seg * 2 + ( right.m_client ? 1 : 0 );
		                  } );
	}

	std::int32_t GameOptionsModel::find_section( page_t page, const char* label ) const noexcept {
		for( std::size_t index = 0; label && index < m_section_count; ++index ) {
			if( m_sections[ index ].m_page == static_cast< std::int32_t >( page ) &&
			    std::strcmp( m_sections[ index ].m_label, label ) == 0 )
				return m_sections[ index ].m_index;
		}

		return -1;
	}

	void GameOptionsModel::build( ) {
		m_count         = 0;
		m_section_count = 0;
		const option_t* section_start{ };  // the first shown option of the section being listed
		std::int32_t    page_sections[ page_count ]{ };
		for( std::size_t index = 0; index < options_size && m_count < max_rows; ++index ) {
			const option_t& option = options[ index ];
			const value_t&  value  = m_values[ index ];
			if( !value.m_present )
				continue;

			// a sub-section starts with its first shown option.
			const auto page        = static_cast< std::size_t >( option.m_page );
			const bool new_section = !section_start || section_start->m_page != option.m_page ||
			                         std::strcmp( section_start->m_section, option.m_section ) != 0;
			if( new_section ) {
				section_start = &option;
				if( m_section_count < max_sections ) {
					option_section_t& section = m_sections[ m_section_count++ ];
					section                   = { };
					section.m_index           = page_sections[ page ]++;
					section.m_page            = static_cast< std::int32_t >( option.m_page );
					copy_text( section.m_label, option.m_section );
				}
			}

			// a heading goes before the first listed option of its sub-section.
			const std::int32_t section = page_sections[ page ] - 1;
			if( new_section && m_count < max_rows - 1 ) {
				option_row_t& heading = m_rows[ m_count++ ];
				heading               = { };
				heading.m_id          = -1;
				heading.m_page        = static_cast< std::int32_t >( option.m_page );
				heading.m_section     = section;
				heading.m_heading     = true;
				copy_text( heading.m_label, option.m_section );
			}

			option_row_t& row = m_rows[ m_count++ ];
			row               = { };
			row.m_id          = static_cast< std::int32_t >( index );
			row.m_page        = static_cast< std::int32_t >( option.m_page );
			row.m_section     = section;
			row.m_kind        = static_cast< std::int32_t >( option.m_kind );
			row.m_number      = value.m_value;
			row.m_minimum     = option.m_minimum;
			row.m_maximum     = option.m_maximum;
			copy_text( row.m_label, option.m_label );
			copy_text( row.m_description, option.m_description );
			float default_number{ };
			row.m_resettable = option.m_kind != option_kind_t::key && default_value( index, default_number );
			row.m_at_default = !row.m_resettable || at_default( index );

			switch( option.m_kind ) {
			case option_kind_t::toggle:
				row.m_on = option.m_special == special_t::invert ? value.m_value < 0.0f : !same( value.m_value, 0.0f );
				break;

			case option_kind_t::number: {
				// the value, and its range as on Settings' rows.
				char minimum[ 16 ];
				char maximum[ 16 ];
				number_text( row.m_value, sizeof( row.m_value ), option, value.m_value );
				number_text( minimum, sizeof( minimum ), option, option.m_minimum );
				number_text( maximum, sizeof( maximum ), option, option.m_maximum );
				std::snprintf( row.m_range, sizeof( row.m_range ), "%s to %s", minimum, maximum );
				break;
			}

			case option_kind_t::choice:
				if( option.m_special == special_t::resolution ) {
					resolution_label( row.m_value, sizeof( row.m_value ), m_video.m_width, m_video.m_height );
					if( m_display == display_mode_t::unknown ) {
						row.m_disabled = true;
						copy_text( row.m_note,
						           "Pick a display mode first: the game doesn't say which one it runs in." );
					}
				} else if( option.m_special == special_t::display ) {
					if( m_display == display_mode_t::unknown ) {
						copy_text( row.m_value, "Unknown" );
						copy_text( row.m_note, "Pick one to apply it." );
					} else {
						copy_text( row.m_value, display_choices[ static_cast< std::size_t >( m_display ) ].m_label );
					}
				} else {
					const std::size_t choice = choice_of( option, value.m_value );
					if( choice < option.m_choice_count ) {
						copy_text( row.m_value, option.m_choices[ choice ].m_label );
					} else {
						const std::string number = format_decimal( value.m_value );
						std::snprintf( row.m_value, sizeof( row.m_value ), "Custom (%s)", number.c_str( ) );
					}
				}
				break;

			case option_kind_t::key:
				build_key_row( row, index );
				break;

			case option_kind_t::bound:
				break;
			}
		}

		// every bound key's jobs, wherever they were set up: the
		// game's binds, the Settings rows' and the custom actions',
		// one list after the page's other keys.
		const auto controls = static_cast< std::size_t >( page_t::controls );
		const auto page     = static_cast< std::int32_t >( page_t::controls );
		const auto keys     = page_sections[ controls ]++;
		if( m_section_count < max_sections ) {
			option_section_t& entry = m_sections[ m_section_count++ ];
			entry                   = { };
			entry.m_index           = keys;
			entry.m_page            = page;
			copy_text( entry.m_label, keys_section );
		}
		if( m_count < max_rows ) {
			option_row_t& title = m_rows[ m_count++ ];
			title               = { };
			title.m_id          = -1;
			title.m_page        = page;
			title.m_section     = keys;
			title.m_heading     = true;
			copy_text( title.m_label, keys_section );
		}

		// a Settings row's bind waiting for its first key (add_setting_bind),
		// or one or a custom action waiting for a key (capture_setting_bind),
		// goes first.
		std::size_t pending{ };
		for( std::size_t option = setting_bind_base; option < client_row_base && m_count < max_rows; ++option ) {
			const bool setting = option < custom_action_base;
			const bool kept    = setting && option - setting_bind_base < m_setting_bind_count &&
			                  m_setting_binds[ option - setting_bind_base ].m_kept;
			const bool unbound = key_option( option ) && keys_of( key_command( option ) ).empty( );
			if( !key_option( option ) || ( m_capturing != option && !( kept && unbound ) ) )
				continue;

			option_row_t& row = m_rows[ m_count++ ];
			row               = { };
			row.m_id          = static_cast< std::int32_t >( option );
			row.m_page        = page;
			row.m_section     = keys;
			row.m_kind        = static_cast< std::int32_t >( option_kind_t::bound );
			row.m_capturing   = m_capturing == option;
			copy_text( row.m_label, unbound ? "Not bound" : "Another key" );
			const std::string where = setting ? setting_section( key_command( option ) ) : "Custom action";
			std::snprintf( row.m_description, sizeof( row.m_description ), "%s \xC2\xB7 %s", key_label_of( option ),
			               where.c_str( ) );
			if( m_last_option == option && m_last_note[ 0 ] ) {
				row.m_conflict = true;
				copy_text( row.m_note, m_last_note.data( ) );
			}
			++pending;
		}
		if( m_bound_keys.empty( ) && pending == 0 && m_count > 0 && m_rows[ m_count - 1 ].m_heading )
			copy_text( m_rows[ m_count - 1 ].m_note, no_keys );
		for( std::size_t index = 0; index < m_bound_keys.size( ) && m_count < max_rows; ++index ) {
			const bound_key_t& key    = m_bound_keys[ index ];
			const std::size_t  option = key_base + index;

			option_row_t& row = m_rows[ m_count++ ];
			row               = { };
			row.m_id          = static_cast< std::int32_t >( option );
			row.m_page        = page;
			row.m_section     = keys;
			row.m_kind        = static_cast< std::int32_t >( option_kind_t::bound );
			row.m_capturing   = m_capturing == option;
			row.m_owned       = std::any_of( key.m_jobs.begin( ), key.m_jobs.end( ), owned );
			row.m_conflict    = !key.m_note.empty( );
			copy_text( row.m_label, key_label( key.m_code ) );
			copy_text( row.m_description, key.m_what );
			copy_text( row.m_note, key.m_note );
			if( m_last_option == option && m_last_note[ 0 ] ) {
				row.m_conflict = true;
				copy_text( row.m_note, m_last_note.data( ) );
			}
		}

		build_client_rows( page_sections );
	}

	void GameOptionsModel::build_key_row( option_row_t& row, std::size_t option ) {
		const char* command = key_command( option );
		row.m_capturing     = m_capturing == option;
		std::string keys;
		for( std::int32_t code = 1; code < static_cast< std::int32_t >( bind_code_count ); ++code ) {
			const char* current = m_binds.m_commands[ static_cast< std::size_t >( code ) ].data( );
			if( !settings::bind_has( current, command ) )
				continue;

			if( !keys.empty( ) )
				keys += ", ";
			keys += key_label( code );
			if( row.m_key_count < static_cast< std::int32_t >( row_keys ) ) {
				row.m_key_codes[ row.m_key_count ] = code;
				copy_text( row.m_key_names[ row.m_key_count ], key_label( code ) );
			}
			++row.m_key_count;
		}
		// whatever else its keys do: the game runs all of it.
		for( const other_command_t& other : others_of( option ) ) {
			if( row.m_other_count < static_cast< std::int32_t >( row_others ) )
				std::snprintf( row.m_others[ row.m_other_count ], sizeof( row.m_others[ 0 ] ), "%s also does %s",
				               key_label( other.m_code ), label_of_command( other.m_command ).c_str( ) );
			++row.m_other_count;
		}
		row.m_resettable = valid( option ) && has_default_keys( command );
		row.m_at_default = !row.m_resettable || at_default( option );
		copy_text( row.m_value, row.m_capturing ? "Press a key" : keys.empty( ) ? "Not bound" : keys.c_str( ) );
		if( m_last_option == option && m_last_note[ 0 ] ) {
			row.m_conflict = true;
			copy_text( row.m_note, m_last_note.data( ) );
		}
	}

	std::vector< GameOptionsModel::other_command_t > GameOptionsModel::others_of( std::size_t option ) const {
		std::vector< other_command_t > others;
		const char*                    command = key_command( option );
		for( std::int32_t code = 1; command && code < static_cast< std::int32_t >( bind_code_count ); ++code ) {
			const char* current = m_binds.m_commands[ static_cast< std::size_t >( code ) ].data( );
			if( !settings::bind_has( current, command ) )
				continue;

			for( const std::string& part : settings::bind_parts( current ) ) {
				if( part != command )
					others.push_back( { code, part } );
			}
		}

		return others;
	}

	// a command the page has a row for by the row's name, any other as it is.
	std::string GameOptionsModel::label_of_command( const std::string& command ) const {
		for( std::size_t position = 0; option_at( position ) != no_option; ++position ) {
			const std::size_t option = option_at( position );
			if( key_option( option ) && command == key_command( option ) )
				return key_label_of( option );
		}

		return command;
	}

	bool GameOptionsModel::remove_other( std::size_t option, std::size_t index ) {
		const std::vector< other_command_t > others = others_of( option );
		if( index >= others.size( ) )
			return false;

		const other_command_t& other   = others[ index ];
		const char*            current = m_binds.m_commands[ static_cast< std::size_t >( other.m_code ) ].data( );
		const bool done = bind( other.m_code, settings::bind_without( current, other.m_command.c_str( ) ).c_str( ) );
		relist( );
		return done;
	}

	const char* GameOptionsModel::name_of( std::size_t option ) const noexcept {
		if( const bound_key_t* key = bound_key( option ) )
			return settings::engine_key_name( key->m_code );
		if( option >= client_row_base && option - client_row_base < m_client_row_count )
			return m_client_rows[ option - client_row_base ].m_name;

		return valid( option ) ? options[ option ].m_variable : key_command( option );
	}

	std::size_t GameOptionsModel::find( const char* name ) const noexcept {
		for( std::size_t index = 0; name && index < options_size; ++index ) {
			if( options[ index ].m_variable[ 0 ] && std::strcmp( options[ index ].m_variable, name ) == 0 )
				return index;
		}
		for( std::size_t index = 0; name && index < m_setting_bind_count; ++index ) {
			if( std::strcmp( m_setting_binds[ index ].m_command, name ) == 0 )
				return setting_bind_base + index;
		}
		for( std::size_t index = 0; name && index < m_custom_action_count; ++index ) {
			if( std::strcmp( m_custom_actions[ index ].m_command, name ) == 0 )
				return custom_action_base + index;
		}

		return options_size;
	}

	bool GameOptionsModel::run( const char* command ) {
		return m_sources.m_command && m_sources.m_command( m_sources.m_context, command );
	}

	bool GameOptionsModel::apply( std::size_t index, float value ) {
		const option_t&   option = options[ index ];
		const std::string number = format_decimal( value );
		char              command[ 96 ];
		std::snprintf( command, sizeof( command ), "%s %s", option.m_variable, number.c_str( ) );
		if( !run( command ) )
			return false;

		// the stock video dialog writes its options to the game's video config.
		if( option.m_video_config )
			run( "mat_savechanges" );

		// the command runs later in the frame, so the row shows what was sent.
		m_values[ index ].m_value = value;
		if( m_sources.m_changed )
			m_sources.m_changed( m_sources.m_context, option.m_variable, value );
		build( );
		return true;
	}

	bool GameOptionsModel::set_video_mode( std::int32_t width, std::int32_t height, display_mode_t display ) {
		if( !m_video_known || display == display_mode_t::unknown || width <= 0 || height <= 0 )
			return false;

		char command[ 96 ];
		std::snprintf( command, sizeof( command ), "mat_setvideomode %d %d %d %d", width, height,
		               display == display_mode_t::fullscreen ? 0 : 1, display == display_mode_t::borderless ? 1 : 0 );
		if( !run( command ) )
			return false;

		run( "mat_savechanges" );
		m_video.m_width  = width;
		m_video.m_height = height;
		m_display        = display;
		build( );
		return true;
	}

	bool GameOptionsModel::toggle( std::size_t index ) {
		if( !valid( index ) || !m_values[ index ].m_present || options[ index ].m_kind != option_kind_t::toggle )
			return false;

		const float value = m_values[ index ].m_value;
		if( options[ index ].m_special == special_t::invert )
			return apply( index, -value );

		return apply( index, same( value, 0.0f ) ? 1.0f : 0.0f );
	}

	bool GameOptionsModel::step( std::size_t index, double steps ) {
		if( !valid( index ) || !m_values[ index ].m_present || steps == 0.0 )
			return false;

		const option_t& option = options[ index ];
		const float     value  = m_values[ index ].m_value;
		if( option.m_kind == option_kind_t::number ) {
			// stepped as the row shows it: a percent in whole percents.
			const double scale  = option.m_percent ? 100.0 : 1.0;
			const double finest = option.m_percent ? 1.0 : std::pow( 10.0, -option.m_decimals );
			const auto   next =
			    static_cast< float >( step_number( value * scale, steps, settings::row_steps( option.m_variable ),
			                                       option.m_minimum * scale, option.m_maximum * scale, finest ) /
			                          scale );
			// a step that rounds to the same float stays.
			return !same( next, value ) && apply( index, next );
		}
		if( option.m_kind != option_kind_t::choice )
			return false;

		// the previous or next entry, wrapping; from a value off the list
		// the first or the last.
		const std::size_t count = choice_count( index );
		if( count == 0 )
			return false;

		const std::size_t current = current_choice( index );
		const std::size_t next    = current >= count ? ( steps > 0.0 ? 0 : count - 1 )
		                            : steps > 0.0    ? ( current + 1 ) % count
		                                             : ( current + count - 1 ) % count;
		return choose( index, next );
	}

	std::size_t GameOptionsModel::choice_count( std::size_t index ) const noexcept {
		if( !valid( index ) || !m_values[ index ].m_present || options[ index ].m_kind != option_kind_t::choice )
			return 0;

		switch( options[ index ].m_special ) {
		case special_t::resolution:
			return m_display == display_mode_t::unknown ? 0 : m_resolution_count;
		case special_t::display:
			return std::size( display_choices );
		default:
			return options[ index ].m_choice_count;
		}
	}

	bool GameOptionsModel::choice_label( std::size_t index, std::size_t choice, char* buffer,
	                                     std::size_t size ) const noexcept {
		if( !buffer || size == 0 || choice >= choice_count( index ) )
			return false;

		if( options[ index ].m_special == special_t::resolution )
			resolution_label( buffer, size, m_resolutions[ choice ].m_width, m_resolutions[ choice ].m_height );
		else if( options[ index ].m_special == special_t::display )
			copy_text( buffer, size, display_choices[ choice ].m_label );
		else
			copy_text( buffer, size, options[ index ].m_choices[ choice ].m_label );
		return true;
	}

	std::size_t GameOptionsModel::current_choice( std::size_t index ) const noexcept {
		const std::size_t count = choice_count( index );
		if( count == 0 )
			return count;

		switch( options[ index ].m_special ) {
		case special_t::resolution:
			for( std::size_t choice = 0; choice < count; ++choice ) {
				if( m_resolutions[ choice ].m_width == m_video.m_width &&
				    m_resolutions[ choice ].m_height == m_video.m_height )
					return choice;
			}
			return count;
		case special_t::display:
			return m_display == display_mode_t::unknown ? count : static_cast< std::size_t >( m_display );
		default:
			return choice_of( options[ index ], m_values[ index ].m_value );
		}
	}

	bool GameOptionsModel::choose( std::size_t index, std::size_t choice ) {
		if( choice >= choice_count( index ) )
			return false;

		// a new video mode is on trial, from the mode before its first
		// change; going back to that one by hand ends the trial.
		const video_mode_t before{ m_video.m_width, m_video.m_height, m_display };
		video_mode_t       after = before;
		switch( options[ index ].m_special ) {
		case special_t::resolution:
			after.m_width  = m_resolutions[ choice ].m_width;
			after.m_height = m_resolutions[ choice ].m_height;
			break;
		case special_t::display:
			after.m_display = static_cast< display_mode_t >( choice );
			break;
		default:
			return apply( index, options[ index ].m_choices[ choice ].m_value );
		}

		if( !set_video_mode( after.m_width, after.m_height, after.m_display ) )
			return false;

		// a mode the engine couldn't name can't come back: no trial from it.
		if( !m_trial )
			m_trial_from = before;
		m_trial = m_trial_from.m_display != display_mode_t::unknown &&
		          ( after.m_width != m_trial_from.m_width || after.m_height != m_trial_from.m_height ||
		            after.m_display != m_trial_from.m_display );
		m_trial_serial += m_trial ? 1 : 0;
		return true;
	}

	bool GameOptionsModel::keep_video( ) noexcept {
		const bool trial = m_trial;
		m_trial          = false;
		return trial;
	}

	bool GameOptionsModel::revert_video( ) {
		if( !m_trial )
			return false;

		m_trial = false;
		return set_video_mode( m_trial_from.m_width, m_trial_from.m_height, m_trial_from.m_display );
	}

	bool GameOptionsModel::set_value( std::size_t index, const char* text ) {
		if( !valid( index ) || !m_values[ index ].m_present || !text )
			return false;

		const option_t& option = options[ index ];
		double          parsed{ };
		// a percent row may keep the '%' it shows.
		if( !parse_decimal( trim( text, " \t%" ), parsed ) )
			return false;

		float value = static_cast< float >( parsed );
		switch( option.m_kind ) {
		case option_kind_t::number:
			// a percent row is typed as a percent; a value past an end is
			// moved to it, as the client's own settings do.
			if( option.m_percent )
				value /= 100.0f;
			return apply( index, std::clamp( value, option.m_minimum, option.m_maximum ) );

		case option_kind_t::toggle:
			if( option.m_special == special_t::invert )
				return ( value != 0.0f ) == ( m_values[ index ].m_value < 0.0f ) ||
				       apply( index, -m_values[ index ].m_value );
			if( value != 0.0f && value != 1.0f )
				return false;
			return apply( index, value );

		case option_kind_t::choice:
			if( option.m_special != special_t::none || choice_of( option, value ) == option.m_choice_count )
				return false;
			return apply( index, value );

		case option_kind_t::key:
		case option_kind_t::bound:
			break;
		}

		return false;
	}

	bool GameOptionsModel::bind( std::int32_t code, const char* command ) {
		const char* name = settings::engine_key_name( code );
		if( !name || !command || std::strchr( command, '"' ) )
			return false;

		// a longer line would lose its end.
		char line[ max_bind_length ];
		if( std::strlen( command ) + std::strlen( name ) + 16 > sizeof( line ) )
			return false;
		if( command[ 0 ] )
			std::snprintf( line, sizeof( line ), "bind \"%s\" \"%s\"", name, command );
		else
			std::snprintf( line, sizeof( line ), "unbind \"%s\"", name );
		if( !run( line ) )
			return false;

		set_bind( m_binds, code, command );
		return true;
	}

	bool GameOptionsModel::begin_capture( std::size_t index ) {
		if( !key_option( index ) && !bound_key( index ) )
			return false;

		m_capturing = index;
		build( );
		return true;
	}

	void GameOptionsModel::cancel_capture( ) {
		if( m_capturing == no_option )
			return;

		m_capturing = no_option;
		build( );
	}

	bool GameOptionsModel::capture_key( std::int32_t code ) {
		if( !capturing( ) )
			return false;

		if( code == settings::key_escape ) {
			cancel_capture( );
			return false;
		}
		// keys the engine can't bind keep the capture waiting.
		if( code <= settings::key_none || code >= static_cast< std::int32_t >( bind_code_count ) ||
		    !settings::engine_key_name( code ) )
			return false;

		return add_key( code );
	}

	bool GameOptionsModel::add_key( std::int32_t code ) {
		if( bound_key( m_capturing ) ) {
			const std::size_t option = m_capturing;
			m_capturing              = no_option;
			return move_key( option, code );
		}

		const std::size_t index   = m_capturing;
		const char*       command = key_command( index );
		m_capturing               = no_option;
		m_last_note[ 0 ]          = '\0';
		m_last_option             = index;

		// a key the action has already: nothing to send.
		const std::string previous = m_binds.m_commands[ static_cast< std::size_t >( code ) ].data( );
		if( settings::bind_has( previous.c_str( ), command ) ) {
			build( );
			return true;
		}

		// added to what the key does already.
		const bool done = also_bind( code, command );
		if( !done )
			std::snprintf( m_last_note.data( ), m_last_note.size( ), "%s can't do any more", key_label( code ) );
		if( done )
			drop_kept( command );
		relist( );
		return done;
	}

	bool GameOptionsModel::remove_key( std::size_t index, std::int32_t code ) {
		if( !key_option( index ) || code <= settings::key_none ||
		    code >= static_cast< std::int32_t >( bind_code_count ) )
			return false;

		const char* command = key_command( index );
		const char* current = m_binds.m_commands[ static_cast< std::size_t >( code ) ].data( );
		if( !settings::bind_has( current, command ) )
			return false;

		if( m_last_option == index )
			m_last_note[ 0 ] = '\0';
		const bool done = bind( code, settings::bind_without( current, command ).c_str( ) );
		drop_kept( command );
		relist( );
		return done;
	}

	template < typename edit_t >
	bool GameOptionsModel::undoable( const char* text, edit_t edit ) {
		// what the edit changes, read off copies from before it.
		const auto values = m_values;
		const auto binds  = std::make_unique< bind_table_t >( m_binds );
		const bool done   = edit( );

		forget_undo( );
		for( std::size_t index = 0; index < options_size; ++index ) {
			if( values[ index ].m_present && m_values[ index ].m_present &&
			    !same( values[ index ].m_value, m_values[ index ].m_value ) )
				m_undo_values.push_back( { index, values[ index ].m_value, m_values[ index ].m_value } );
		}
		for( std::size_t code = 1; code < bind_code_count; ++code ) {
			const char* before = binds->m_commands[ code ].data( );
			const char* after  = m_binds.m_commands[ code ].data( );
			if( std::strcmp( before, after ) != 0 )
				m_undo_binds.push_back( { static_cast< std::int32_t >( code ), before, after } );
		}
		if( !m_undo_values.empty( ) || !m_undo_binds.empty( ) ) {
			copy_text( m_undo_text.data( ), m_undo_text.size( ), text );
			++m_undo_serial;
		}
		return done;
	}

	bool GameOptionsModel::undo( ) {
		if( !can_undo( ) )
			return false;

		// each change back, unless something else changed it since.
		const std::vector< value_change_t > values = std::move( m_undo_values );
		const std::vector< bind_change_t >  binds  = std::move( m_undo_binds );
		forget_undo( );
		bool done = true;
		for( const value_change_t& change : values ) {
			if( m_values[ change.m_option ].m_present && same( m_values[ change.m_option ].m_value, change.m_after ) )
				done = apply( change.m_option, change.m_before ) && done;
		}
		for( const bind_change_t& change : binds ) {
			if( change.m_after == m_binds.m_commands[ static_cast< std::size_t >( change.m_code ) ].data( ) )
				done = bind( change.m_code, change.m_before.c_str( ) ) && done;
		}
		relist( );
		return done;
	}

	void GameOptionsModel::forget_undo( ) noexcept {
		m_undo_values.clear( );
		m_undo_binds.clear( );
		m_undo_text[ 0 ] = '\0';
	}

	bool GameOptionsModel::clear_key( std::size_t index ) {
		if( bound_key( index ) )
			return clear_bound( index );
		// a Settings row's bind or a custom action waiting in Your keys for
		// another key: Clear only stops the wait.
		if( m_capturing == index && index >= setting_bind_base && !keys_of( key_command( index ) ).empty( ) ) {
			cancel_capture( );
			return true;
		}
		if( !key_option( index ) )
			return false;

		if( m_capturing == index )
			m_capturing = no_option;
		if( m_last_option == index )
			m_last_note[ 0 ] = '\0';
		const std::string command = key_command( index );
		const std::string text    = std::string{ "Cleared the keys of " } + key_label_of( index );
		return undoable( text.c_str( ), [ this, &command ] {
			bool done = true;
			for( std::int32_t code = 1; code < static_cast< std::int32_t >( bind_code_count ); ++code ) {
				const char* current = m_binds.m_commands[ static_cast< std::size_t >( code ) ].data( );
				if( settings::bind_has( current, command.c_str( ) ) )
					done = bind( code, settings::bind_without( current, command.c_str( ) ).c_str( ) ) && done;
			}
			drop_kept( command.c_str( ) );
			relist( );
			return done;
		} );
	}

	bool GameOptionsModel::default_value( std::size_t index, float& value ) const noexcept {
		if( !valid( index ) || options[ index ].m_kind == option_kind_t::key )
			return false;

		for( const value_default_t& entry : value_defaults ) {
			if( std::strcmp( entry.m_variable, options[ index ].m_variable ) == 0 ) {
				value = entry.m_value;
				return true;
			}
		}

		return false;
	}

	bool GameOptionsModel::at_default( std::size_t index ) const noexcept {
		if( !valid( index ) )
			return false;

		const option_t& option = options[ index ];
		if( option.m_kind == option_kind_t::key ) {
			// exactly the game's keys: each key has the action when it is one of them.
			for( std::int32_t code = 1; code < static_cast< std::int32_t >( bind_code_count ); ++code ) {
				bool expected{ };
				for( const default_bind_t& bind : default_binds )
					expected = expected || ( std::strcmp( bind.m_command, option.m_variable ) == 0 &&
					                         settings::key_named( bind.m_key ) == code );
				if( expected != settings::bind_has( m_binds.m_commands[ static_cast< std::size_t >( code ) ].data( ),
				                                    option.m_variable ) )
					return false;
			}
			return true;
		}

		float value{ };
		if( !m_values[ index ].m_present || !default_value( index, value ) )
			return false;

		return option.m_special == special_t::invert ? m_values[ index ].m_value >= 0.0f
		                                             : same( m_values[ index ].m_value, value );
	}

	bool GameOptionsModel::reset_value( std::size_t index ) {
		float value{ };
		if( !m_values[ index ].m_present || !default_value( index, value ) )
			return false;
		if( at_default( index ) )
			return true;

		// not inverted, at the same sensitivity.
		if( options[ index ].m_special == special_t::invert )
			value = std::fabs( m_values[ index ].m_value );
		return apply( index, value );
	}

	bool GameOptionsModel::reset_keys( std::size_t index ) {
		const char* command = options[ index ].m_variable;
		if( m_capturing == index )
			m_capturing = no_option;
		if( m_last_option == index )
			m_last_note[ 0 ] = '\0';

		// off every key, then on the game's, after what those do already.
		bool done = true;
		for( std::int32_t code = 1; code < static_cast< std::int32_t >( bind_code_count ); ++code ) {
			const char* current = m_binds.m_commands[ static_cast< std::size_t >( code ) ].data( );
			if( settings::bind_has( current, command ) )
				done = bind( code, settings::bind_without( current, command ).c_str( ) ) && done;
		}
		for( const default_bind_t& bind : default_binds ) {
			if( std::strcmp( bind.m_command, command ) == 0 )
				done = also_bind( settings::key_named( bind.m_key ), command ) && done;
		}
		relist( );
		return done;
	}

	bool GameOptionsModel::move_key( std::size_t option, std::int32_t code ) {
		const bound_key_t* found = bound_key( option );
		if( !found )
			return false;

		const bound_key_t key = *found;
		m_last_note[ 0 ]      = '\0';
		m_last_option         = no_option;
		if( code == key.m_code ) {
			build( );
			return true;
		}

		// the bind's jobs join what the new key does, as one undoable edit;
		// a remap's key is its action's step.
		bool done = true;
		if( std::any_of( key.m_jobs.begin( ), key.m_jobs.end( ),
		                 []( const key_job_t& job ) { return job.m_source != key_source_t::remap; } ) ) {
			const std::string text = std::string{ key_label( key.m_code ) } + " moved to " + key_label( code );
			done                   = undoable( text.c_str( ), [ this, &key, code ] {
                bool moved = true;
                for( const key_job_t& job : key.m_jobs )
                    moved = moved &&
                            ( job.m_source == key_source_t::remap || also_bind( code, job.m_command.c_str( ) ) );
                moved = moved && bind( key.m_code, "" );
                relist( );
                return moved;
            } );
		}
		for( const key_job_t& job : key.m_jobs ) {
			if( job.m_source == key_source_t::remap )
				done = m_sources.m_remap_key &&
				       m_sources.m_remap_key( m_sources.m_context, job.m_action, job.m_step, code ) && done;
		}
		relist( );
		if( !done ) {
			std::snprintf( m_last_note.data( ), m_last_note.size( ), "%s can't do any more", key_label( code ) );
			m_last_option = option;
			build( );
		}
		return done;
	}

	bool GameOptionsModel::clear_bound( std::size_t option ) {
		const bound_key_t* found = bound_key( option );
		if( !found )
			return false;

		const bound_key_t key = *found;
		if( m_capturing == option )
			m_capturing = no_option;
		bool done = true;
		if( m_binds.m_commands[ static_cast< std::size_t >( key.m_code ) ][ 0 ] ) {
			const std::string text = std::string{ "Cleared " } + key_label( key.m_code );
			done                   = undoable( text.c_str( ), [ this, &key ] { return bind( key.m_code, "" ); } );
		}
		for( const key_job_t& job : key.m_jobs ) {
			if( job.m_source == key_source_t::remap )
				done = m_sources.m_remap_key &&
				       m_sources.m_remap_key( m_sources.m_context, job.m_action, job.m_step, settings::key_none ) &&
				       done;
		}
		relist( );
		return done;
	}

	bool GameOptionsModel::also_bind( std::int32_t code, const char* command ) {
		if( code <= settings::key_none || code >= static_cast< std::int32_t >( bind_code_count ) )
			return false;

		const std::string previous = m_binds.m_commands[ static_cast< std::size_t >( code ) ].data( );
		return settings::bind_has( previous.c_str( ), command ) ||
		       bind( code, with_command( previous, command ).c_str( ) );
	}

	bool GameOptionsModel::reset( std::size_t index ) {
		if( !valid( index ) )
			return false;

		if( options[ index ].m_kind != option_kind_t::key )
			return reset_value( index );

		if( !has_default_keys( options[ index ].m_variable ) )
			return false;

		const std::string text = std::string{ "Reset the keys of " } + options[ index ].m_label;
		return undoable( text.c_str( ), [ this, index ] { return reset_keys( index ); } );
	}

	bool GameOptionsModel::restore_defaults( page_t page ) {
		return undoable( "Restored the defaults", [ this, page ] {
			bool done = true;
			for( std::size_t index = 0; index < options_size; ++index ) {
				const option_t& option = options[ index ];
				if( option.m_page != page )
					continue;

				float value{ };
				if( option.m_kind == option_kind_t::key && has_default_keys( option.m_variable ) )
					done = reset_keys( index ) && done;
				else if( option.m_kind != option_kind_t::key && default_value( index, value ) &&
				         m_values[ index ].m_present )
					done = reset_value( index ) && done;
			}
			return done;
		} );
	}

	bool GameOptionsModel::clear_command( const char* command ) {
		if( !command || !command[ 0 ] )
			return false;

		bool found{ };
		for( std::int32_t code = 1; code < static_cast< std::int32_t >( bind_code_count ); ++code ) {
			// read the engine's bind when it is there: Controls may
			// never have opened, so m_binds can still be empty.
			const char* current = m_sources.m_binding
			                          ? m_sources.m_binding( m_sources.m_context, code )
			                          : m_binds.m_commands[ static_cast< std::size_t >( code ) ].data( );
			if( !settings::bind_has( current, command ) )
				continue;

			found = true;
			if( !bind( code, settings::bind_without( current, command ).c_str( ) ) )
				return false;
		}
		if( found ) {
			drop_kept( command );
			relist( );
		}
		return found;
	}

	std::size_t GameOptionsModel::mismatches( ) const {
		std::size_t count{ };
		for( std::size_t index = 0; index < options_size; ++index ) {
			const option_t& option = options[ index ];
			if( !m_values[ index ].m_present || option.m_kind == option_kind_t::key ||
			    option.m_special == special_t::resolution || option.m_special == special_t::display )
				continue;

			float now{ };
			if( !m_sources.m_variable || !m_sources.m_variable( m_sources.m_context, option.m_variable, now ) ||
			    !same( now, m_values[ index ].m_value ) )
				++count;
		}

		video_mode_t mode{ 0, 0, display_mode_t::unknown };
		if( m_video_known && m_sources.m_video_mode && m_sources.m_video_mode( m_sources.m_context, mode ) &&
		    ( mode.m_width != m_video.m_width || mode.m_height != m_video.m_height ) )
			++count;
		if( m_sources.m_binding ) {
			for( std::int32_t code = 1; code < static_cast< std::int32_t >( bind_code_count ); ++code ) {
				const char* now = m_sources.m_binding( m_sources.m_context, code );
				if( std::strcmp( now ? now : "", m_binds.m_commands[ static_cast< std::size_t >( code ) ].data( ) ) !=
				    0 )
					++count;
			}
		}

		return count;
	}

	std::string GameOptionsModel::keys_of( const char* command ) const {
		return key_names_of( command, settings::engine_key_name );
	}

	std::string GameOptionsModel::key_labels_of( const char* command ) const {
		return key_names_of( command, settings::key_display_name );
	}

	std::string GameOptionsModel::key_names_of( const char* command,
	                                            const char* ( *name )( std::int32_t ) noexcept ) const {
		std::string keys;
		for( std::int32_t code = 1; code < static_cast< std::int32_t >( bind_code_count ); ++code ) {
			const char* key = name( code );
			if( !key ||
			    !settings::bind_has( m_binds.m_commands[ static_cast< std::size_t >( code ) ].data( ), command ) )
				continue;

			if( !keys.empty( ) )
				keys += ", ";
			keys += key;
		}

		return keys;
	}
}
