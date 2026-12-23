#pragma once

#include "feature_settings.h"

#include <algorithm>
#include <cstddef>
#include <iterator>

// which features have a row in the settings, and what it says.
namespace p2sr::settings {
	// a feature's section and label in the settings list, and what it says instead of the feature
	// table's help. each switch leads the section it belongs to. what isn't here has no row: fixes with
	// nothing to lose, and tools that a bind or a button starts (docs/decisions.md).
	struct row_label_t {
		feature_t   m_feature;
		const char* m_section;
		const char* m_label;
		const char* m_description{ };
	};

	inline constexpr row_label_t row_labels[]{
	    { feature_t::cm_timer, "Timer", "Challenge mode timer" },
	    { feature_t::stock_cm_timer, "Timer", "Game's challenge mode timer" },
	    { feature_t::auto_restart, "Challenge mode", "Restart behind PB pace" },
	    { feature_t::pb_ghost, "Challenge mode", "Ghost" },
	    { feature_t::coop_link, "Challenge mode", "Coop link" },
	    { feature_t::autosplitter, "Fullgame", "Fullgame autosplitter" },
	    { feature_t::load_removal, "Fullgame", "Load removal" },
	    { feature_t::ss_fullscreen_active, "Fullgame", "Solo Co-op: only your robot's view" },
	    { feature_t::triggers, "Triggers", "Split triggers",
	      "Split challenge mode chambers at custom points, from the trigger sets on the Triggers page." },
	    { feature_t::trigger_view, "Triggers", "Show triggers" },
	    { feature_t::route_line, "Practice", "Route line",
	      "A soft line shows where the run you compare against goes next, from where you are. Needs challenge mode." },
	    { feature_t::instant_restart, "Practice", "Instant restarts",
	      "The Restart key puts you back at the level's start at once, without a loading screen. A level's first "
	      "restart prepares it. Needs a game started with Instant savestates, and about 400 MB of memory." },
	    { feature_t::hud, "HUD", "HUD" },
	    { feature_t::custom_crosshair, "Crosshair", "Custom crosshair",
	      "Draw your own crosshair in place of the game's dots, as the rows below set it." },
	    { feature_t::custom_quickhud, "Crosshair", "Custom portal indicator",
	      "Draw your own portal indicator in place of the game's brackets: a side for each portal, filled while it "
	      "is placed, as the rows below set it." },
	    { feature_t::crosshair_pixels, "Crosshair", "Crosshair size",
	      "How many pixels across the game's crosshair and a crosshair picture are drawn; 21 is the game's stock "
	      "size. 0 leaves the game's crosshair as it is." },
	    { feature_t::funnel_into_portals, "Movement", "Funnel into portals",
	      "Eases you into a portal you walk toward, as the game does. Practice mode and challenge mode runs can "
	      "switch it off; a fullgame run keeps it on." },
	    { feature_t::dialogue_mute, "Volume", "Mute dialogue",
	      "Silences GLaDOS, Wheatley, the announcer, Cave Johnson, the cores and the potato, and keeps other "
	      "sounds from ducking under them. Their lines still play on in silence: switching it off mid-line brings "
	      "back the rest of the line." },
	    { feature_t::no_weapon_sway, "Portal gun", "No weapon sway" },
	    { feature_t::no_viewmodel_shadow, "Portal gun", "No shadows on the portal gun" },
	    { feature_t::viewsnaps, "Viewsnaps", "Viewsnaps",
	      "Arms a map's viewsnaps with the Arm next snap key: one count up and one right lands the view on the "
	      "shot. Reset mouse puts your sensitivity back." },
	    { feature_t::auto_demos, "Demos", "Auto demos" },
	    { feature_t::leaderboards, "Leaderboards", "Leaderboards" },
	    { feature_t::prevent_ehm, "Fixes", "Prevent EHM",
	      "Makes entity handle misinterpretation (EHM) impossible, so it can't happen by accident." },
	    { feature_t::no_focus_sleep, "Fixes", "Don't sleep when unfocused",
	      "Keeps the game at full speed while another window has the focus, instead of slowing it down to save "
	      "power." },
	    { feature_t::keep_steam_logon, "Fixes", "Keep partners when Steam logon fails",
	      "Keeps a coop partner connected when Steam fails to confirm their logon or answers too late, instead of "
	      "dropping them with No Steam logon." },
	    { feature_t::frametime_uncap, "Fixes", "Real frame time above 1000 fps",
	      "Above 1000 fps, counts each frame as the time that really passed, so game time and physics don't run "
	      "ahead of real time." },
	    { feature_t::no_minor_angle_decay, "Fixes", "No minor angle decay",
	      "Keeps the view from slowly drifting off the pitch limit while you look straight up or down, as SAR's "
	      "minor angle decay patch does." },
	    { feature_t::no_small_angle_decay, "Fixes", "No small angle decay",
	      "Keeps the view from drifting while the mouse is still, as SAR's small angle decay patch does." },

	    { feature_t::frame_limiter, "Frame rate & latency", "Steadier frame limiter",
	      "Runs the game at your frame cap, timing each frame from when the last one was due, and waits on a "
	      "precise timer instead of keeping a CPU core busy. No extra frames run to catch up." },
	    { feature_t::low_latency, "Frame rate & latency", "Low latency",
	      "Starts each frame just in time when it would wait for the graphics card or display (no cap, or vsync), "
	      "so input shows sooner. Game time is unchanged. Steps aside for Reflex or Anti-Lag 2." },
	    { feature_t::frame_queue_depth, "Frame rate & latency", "Render queue depth",
	      "How many frames the renderer may work behind the game. 1, the default, is the game's own; 2 can be "
	      "smoother." },
	    { feature_t::shadow_cache, "Rendering", "Shadow receiver cache",
	      "Skips redrawing light shadows on surfaces that haven't changed, for a higher frame rate in lit rooms." },
	    { feature_t::multicore, "Rendering", "Keep multicore rendering",
	      "Keeps multicore rendering on where the game would turn it off." },
	    { feature_t::flashlight_flush, "Rendering", "Faster flashlight flush",
	      "Speeds up drawing lit surfaces in rooms with many lights." },
	    { feature_t::occlusion_skip, "Rendering", "Skip empty occlusion pass",
	      "Skips a hidden-object check on maps that have nothing to hide behind." },
	    { feature_t::vgui_shadow_skip, "Rendering", "No shadows from in-world screens",
	      "Leaves in-world screens out of shadow drawing in the coop hub, the only map where it matters." },
	    { feature_t::shadow_depth_reuse, "Rendering", "Reuse shadow depth maps",
	      "Reuses shadow work the game already did this frame instead of doing it again." },
	    { feature_t::shadow_depth_fps, "Rendering", "Shadow depth refresh rate",
	      "Also reuses shadows across frames, refreshed this many times a second. Lower is faster; 0 turns it off. "
	      "Runs allow 0 or 30 and up." },
	    { feature_t::partner_view_fps, "Rendering", "Partner view rate",
	      "How often per second your coop partner's view (the picture-in-picture, or the other half in split "
	      "screen) is drawn. Lower is faster; 0 draws it every frame. Runs allow 0 or 30 and up." },
	    { feature_t::newer_dxvk, "Rendering", "Newer DXVK",
	      "Renders through DXVK 3.0.2, the tested build that comes with the client, instead of the game's older "
	      "one. Takes effect at the next start; the game's own file stays as it is." },
	    { feature_t::raw_mouse_thread, "Input", "Mouse on its own thread",
	      "Reads the mouse on a thread of its own, so a 4000 or 8000 Hz mouse no longer lowers the frame rate. "
	      "Aiming, clicks and the wheel stay the same, on the same frames." },
	    { feature_t::xinput_throttle, "Input", "Fewer controller probes",
	      "Looks for newly plugged-in controllers once a second instead of on every frame." },
	    { feature_t::load_screen_delays, "Loading", "Skip loading screen delays",
	      "Skips the loading screen's fade-in and minimum time, so map changes and restarts are quicker." },
	    { feature_t::load_uncap, "Loading", "Uncapped frame rate during loads",
	      "Lifts the frame cap while a level loads, so it loads quicker, and puts your cap back after." },
	    { feature_t::load_delay, "Coop", "Load delay",
	      "Waits this many milliseconds at the end of every coop load, as SAR's sar_load_delay does. Coop runners "
	      "use it to choose where Bridge Testing's ball cycle is when they start. 0: no wait." },
	};

	// switches that stand for several rows: fixes that do one job share a row, which leads their
	// section and is on while any of them is. the members keep their own settings (p2sr_feature, the
	// saved file), but the list doesn't show them.
	struct group_row_t {
		const char* m_setting;
		const char* m_label;
		const char* m_description;
		feature_t   m_members[ 6 ];
		std::size_t m_count;

		const feature_t* begin( ) const noexcept {
			return m_members;
		}

		const feature_t* end( ) const noexcept {
			return m_members + m_count;
		}
	};

	inline constexpr group_row_t group_rows[]{
	    { "performance_rendering",
	      "Faster rendering",
	      "Skips shadow and lighting work that wouldn't change the picture and keeps multicore rendering on, for a "
	      "higher frame rate in lit rooms.",
	      { feature_t::shadow_cache, feature_t::multicore, feature_t::flashlight_flush, feature_t::occlusion_skip,
	        feature_t::vgui_shadow_skip, feature_t::shadow_depth_reuse },
	      6 },
	    { "performance_loading",
	      "Faster loads",
	      "Skips the loading screen's fade-in and minimum time and lifts the frame cap while a level loads, so map "
	      "changes and restarts are quicker. Your cap comes back after.",
	      { feature_t::load_screen_delays, feature_t::load_uncap },
	      2 },
	};
	static_assert( std::size( group_rows ) <= FeatureSettings::max_groups, "raise max_groups" );

	// -- finding them --

	inline const group_row_t* group_of( feature_t which ) noexcept {
		for( const group_row_t& group : group_rows ) {
			if( std::find( group.begin( ), group.end( ), which ) != group.end( ) )
				return &group;
		}

		return nullptr;
	}

	inline const row_label_t* row_of( feature_t which ) noexcept {
		for( const row_label_t& row : row_labels ) {
			if( row.m_feature == which )
				return &row;
		}

		return nullptr;
	}

	inline bool performance_row( feature_t which ) noexcept {
		return feature_info( which ).m_group == feature_group_t::performance;
	}

	// a row that can have exceptions by place, and be held by a bind when it is on/off: every listed
	// row but those read at the start only, and the load delay, a coop session's own value that nothing
	// keeps.
	inline bool conditional_row( feature_t which ) noexcept {
		return !start_only( which ) && which != feature_t::load_delay;
	}
}
