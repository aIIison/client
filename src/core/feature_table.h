#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <vector>

// the switchable features: what each is called, its limits, and whether a run may use it.
namespace p2sr {

	// how legal a feature is for a run. the run-mode badge shows the strictest status among the features that are
	// active.
	enum class run_status_t : std::uint8_t {
		allowed,           // fine in a run
		pending_approval,  // timing-neutral, but not yet approved by verifiers
		practice_only,     // changes gameplay; always off in run mode
	};

	// the mode the player chose. run mode turns every practice_only feature off.
	enum class run_mode_t : std::uint8_t {
		run,
		practice,
	};

	// which part of the client a feature belongs to; p2sr_performance switches the whole performance group at once and
	// the settings screen groups by it.
	enum class feature_group_t : std::uint8_t {
		client,
		practice,
		performance,
		frontend,
	};

	// a feature's row, by its index in feature_rows( ). the ones named here have theirs in feature_table; a new feature
	// is a class instead (feature.h), whose row comes after these. the named ones move there area by area.
	enum class feature_t {
		// client
		cm_timer,
		autosplitter,
		load_removal,
		triggers,
		auto_demos,
		hud,
		auto_restart,
		coop_link,
		leaderboards,

		// practice
		savestates,
		teleports,
		noclip,
		timescale,
		trigger_view,
		trigger_editor,

		// performance, ported from p2boost
		frame_limiter,
		shadow_cache,
		multicore,
		flashlight_flush,
		xinput_throttle,
		occlusion_skip,
		vgui_shadow_skip,
		shadow_depth_reuse,
		partner_view_fps,
		shadow_depth_fps,
		frame_queue_depth,

		// frontend
		hide_stock_menu,

		// the client's own screens
		main_menu,
		settings_screen,
		pause_menu,

		// faster loads
		load_screen_delays,

		// the client's loading screen
		loading_screen,
		// the game's own challenge mode popups
		hide_cm_popup,
		// the coop lobby
		coop_lobby,
		// the game's cl_fov reset
		hold_fov,
		// the client's console in place of the game's
		console,
		// the game's cl_viewmodelfov reset
		hold_viewmodel_fov,
		// the game's coop score panel and SAR's chat sync lines
		hide_coop_score,
		hide_sar_chat,
		// fps_max lifted while a level loads
		load_uncap,
		// the game's workshop downloads, paused
		ugc_download_guard,
		// modpacks mounted and reloaded while the game runs
		modpacks,
		// the game's own challenge mode timer panel, shown on request
		stock_cm_timer,
		// the portal gun's shadows and its missing view model
		no_viewmodel_shadow,
		fix_viewmodel,
		// SourceAutoRecord's server fixes
		send_heavy_entities,
		keep_steam_logon,
		prevent_ehm,
		custom_ehm,
		// no CPU yield while the game window isn't focused
		no_focus_sleep,
		// game time follows real time above 1000 fps
		frametime_uncap,
		// coop's partner respawns and drops on the same ticks every attempt
		coop_spawn_fix,
		// split-screen coop shows the controlled robot on the whole screen
		ss_fullscreen_active,
		// the game's crosshair drawn a chosen number of pixels across
		crosshair_pixels,
		// a custom crosshair and portal indicator in place of the stock ones
		custom_crosshair,
		custom_quickhud,
		recorded_partner,
		// the client's own chat feed and chat box in place of the game's
		chat_takeover,
		// the game's player funnel into portals, which a run keeps on
		funnel_into_portals,
		// the voice lines silenced at the mixer, still playing
		dialogue_mute,
		// the mouse's raw input read on a client thread
		raw_mouse_thread,
		// frame starts paced to the GPU and display, raised thread priorities
		low_latency,
		// viewsnaps: a route's snaps armed through the raw mouse read's count divider
		viewsnaps,
		// the view's drift while the mouse is still, SAR's minor and small angle decay patches
		no_minor_angle_decay,
		no_small_angle_decay,
		// a wait at the end of every load, SAR's sar_load_delay
		load_delay,
		// a restart without the load
		instant_restart,
		// the WR plays up to a point, then the player has the controls
		takeover,
		// loads don't wait for the game's sleeping worker threads
		wake_workers,

		// subtitles: the game's subtitles on the HUD, each word filling as it is spoken
		karaoke_subtitles,

		count
	};

	struct feature_info_t {
		const char*     m_name;
		int             m_default;
		int             m_maximum;
		const char*     m_help;
		run_status_t    m_run_status;
		feature_group_t m_group;

		// the lowest non-zero value Run mode allows: a rate row set between 1 and this is off in Run mode, as if it
		// were 0. 0 for rows with no such limit.
		int m_run_minimum{ };

		// a class's row in Settings (FeatureBase::row); null for none, and for feature_table's, whose are in
		// settings/feature_rows.h.
		const char* m_section{ };
		const char* m_label{ };
		const char* m_description{ };

		// the lowest value, where the row counts as off: 0 for most.
		int m_minimum{ };

		// the switch that stands for this row and a few more in Settings (settings/feature_rows.h, group_rows); null for
		// none.
		const char* m_grouped_in{ };
	};

	inline constexpr feature_info_t feature_table[]{
	    { "cm_timer", 1, 1, "time challenge mode runs from game ticks, with splits and comparisons",
	      run_status_t::allowed, feature_group_t::client },
	    { "autosplitter", 1, 1, "split fullgame runs automatically on map changes", run_status_t::allowed,
	      feature_group_t::client },
	    { "load_removal", 1, 1, "pause the fullgame timer while the game loads", run_status_t::allowed,
	      feature_group_t::client },
	    { "triggers", 1, 1, "split chambers with mtriggers (custom split triggers)", run_status_t::allowed,
	      feature_group_t::client },
	    { "auto_demos", 1, 1, "record every attempt to a demo and keep PB demos forever", run_status_t::allowed,
	      feature_group_t::client },
	    { "hud", 1, 1, "draw the in-run HUD: timer, splits, speed, inputs and status", run_status_t::allowed,
	      feature_group_t::client },
	    { "auto_restart", 0, 1, "restart the chamber once you fall behind PB pace", run_status_t::allowed,
	      feature_group_t::client },
	    { "coop_link", 1, 1, "share the timer and splits with a coop partner who also uses the client",
	      run_status_t::allowed, feature_group_t::client },
	    { "leaderboards", 1, 1, "show the challenge mode boards and download runs to watch", run_status_t::allowed,
	      feature_group_t::client },

	    { "savestates", 1, 1, "save and load the player's position and state", run_status_t::practice_only,
	      feature_group_t::practice },
	    { "teleports", 1, 1, "bookmark positions and teleport back to them", run_status_t::practice_only,
	      feature_group_t::practice },
	    { "noclip", 1, 1, "fly through walls", run_status_t::practice_only, feature_group_t::practice },
	    { "timescale", 1, 1, "slow the game down or speed it up", run_status_t::practice_only,
	      feature_group_t::practice },
	    { "trigger_view", 0, 1, "draw triggers and split zones in the world", run_status_t::practice_only,
	      feature_group_t::practice },
	    { "trigger_editor", 1, 1, "make and edit split triggers in-game", run_status_t::practice_only,
	      feature_group_t::practice },

	    { "frame_limiter", 1, 1,
	      "carry fps_max deadline overshoot instead of dropping it, and wait for the next frame on a high-resolution "
	      "timer and a short spin instead of the engine's sleeps and spin",
	      run_status_t::allowed, feature_group_t::performance },
	    { "shadow_cache", 1, 1, "skip unchanged projected-light receiver rebuilds", run_status_t::allowed,
	      feature_group_t::performance },
	    { "multicore", 1, 1, "keep mat_queue_mode 2 (multicore rendering)", run_status_t::allowed,
	      feature_group_t::performance },
	    { "flashlight_flush", 1, 1, "flush flashlight surface buckets in O(used)", run_status_t::allowed,
	      feature_group_t::performance },
	    { "xinput_throttle", 1, 1, "re-probe empty controller slots once per second", run_status_t::allowed,
	      feature_group_t::performance },
	    { "occlusion_skip", 1, 1, "skip the occlusion pass on maps without occluders", run_status_t::allowed,
	      feature_group_t::performance },
	    { "vgui_shadow_skip", 1, 1, "keep in-world VGUI screens out of shadow-depth maps", run_status_t::allowed,
	      feature_group_t::performance },
	    { "shadow_depth_reuse", 1, 1, "reuse depth maps another view rendered this frame", run_status_t::allowed,
	      feature_group_t::performance },
	    { "partner_view_fps", 120, 1000,
	      "co-op partner's view (+remote_view, or the split-screen player not in control) renders per second (0 = "
	      "every frame; Run mode needs 0 or 30 and more)",
	      run_status_t::allowed, feature_group_t::performance, 30 },
	    { "shadow_depth_fps", 120, 1000,
	      "also reuse shadow-depth maps across frames, refreshed this often (0 = off; Run mode needs 30 or more)",
	      run_status_t::allowed, feature_group_t::performance, 30 },
	    { "frame_queue_depth", 1, 2, "frames the render thread may run behind the game (1 = the engine's one)",
	      run_status_t::allowed, feature_group_t::performance },

	    { "hide_stock_menu", 1, 1, "hide the game's own menus behind ours", run_status_t::allowed,
	      feature_group_t::frontend },

	    { "main_menu", 1, 1, "show the client's main menu whenever the game is at its menu", run_status_t::allowed,
	      feature_group_t::frontend },
	    { "settings_screen", 1, 1, "open the settings screen from the main menu", run_status_t::allowed,
	      feature_group_t::client },
	    { "pause_menu", 1, 1, "show the client's pause menu instead of the game's own when Esc pauses a level",
	      run_status_t::allowed, feature_group_t::frontend },
	    { "load_screen_delays", 1, 1, "skip the loading screen's fade-in and minimum time on map changes and restarts",
	      run_status_t::allowed, feature_group_t::performance },
	    { "loading_screen", 1, 1,
	      "cover every load with the client's loading screen: the map, its chapter and the load's progress",
	      run_status_t::allowed, feature_group_t::frontend },
	    { "hide_cm_popup", 1, 1,
	      "never show the game's own challenge mode stats and leaderboard popups; the score is still submitted",
	      run_status_t::allowed, feature_group_t::frontend },
	    { "coop_lobby", 1, 1,
	      "host, invite, join and start coop chambers from the client's coop lobby instead of the game's own",
	      run_status_t::allowed, feature_group_t::frontend },
	    { "hold_fov", 1, 1,
	      "keep the field of view you set (cl_fov) through every load instead of the game putting it back to 90",
	      run_status_t::allowed, feature_group_t::client },
	    { "console", 1, 1,
	      "show the client's own console instead of the game's: its output with a filter, a command history and "
	      "completion",
	      run_status_t::allowed, feature_group_t::frontend },
	    { "hold_viewmodel_fov", 1, 1,
	      "keep the portal gun field of view you set (cl_viewmodelfov) through every load instead of the game putting "
	      "it back to 50",
	      run_status_t::allowed, feature_group_t::client },
	    { "hide_coop_score", 1, 1,
	      "never draw the game's coop score panel (portals and steps) in coop maps and coop demos",
	      run_status_t::allowed, feature_group_t::client },
	    { "hide_sar_chat", 1, 1,
	      "keep the sync messages a partner's SourceAutoRecord sends over chat out of the chat and the console; they "
	      "still arrive",
	      run_status_t::allowed, feature_group_t::client },
	    { "load_uncap", 1, 1, "lift the frame cap (fps_max) while a level loads and put your value back when it's over",
	      run_status_t::allowed, feature_group_t::performance },
	    { "ugc_download_guard", 1, 1,
	      "the game doesn't download your subscribed workshop maps by itself while the client runs; the ones you pick "
	      "still download",
	      run_status_t::allowed, feature_group_t::client },
	    { "modpacks", 1, 1,
	      "mount the modpacks in your user data's modpacks folder over the game's files and reload what changed "
	      "without a restart; any in Practice mode, in Run mode only those the speedrun moderators approved",
	      run_status_t::allowed, feature_group_t::client },
	    { "stock_cm_timer", 0, 1,
	      "show the game's own challenge mode timer (its Portals and Time panel) in challenge mode chambers, next to "
	      "the client's",
	      run_status_t::allowed, feature_group_t::client },
	    { "no_viewmodel_shadow", 0, 1,
	      "the portal gun receives no shadows: projected lights and the shadows of things in front of it no longer "
	      "fall on it",
	      run_status_t::allowed, feature_group_t::client },
	    { "fix_viewmodel", 1, 1,
	      "bring the portal gun back when a single player level starts without it, as the player's spawn would",
	      run_status_t::allowed, feature_group_t::client },
	    { "send_heavy_entities", 1, 1,
	      "when hosting coop (as blue), always send large entities that seldom change (dynamic props, their bone "
	      "followers and portal bumpers) to the partner, not only while they can see them, so they don't all arrive at "
	      "once and stall the game",
	      run_status_t::allowed, feature_group_t::client },
	    { "keep_steam_logon", 1, 1,
	      "keep a coop partner connected when Steam fails to confirm their logon or answers too late, instead of "
	      "dropping them with No Steam logon",
	      run_status_t::allowed, feature_group_t::client },
	    { "prevent_ehm", 1, 1,
	      "never let an entity slot's serial number reach 16384, so entity handle misinterpretation (EHM) can't happen",
	      run_status_t::allowed, feature_group_t::client },
	    { "custom_ehm", 1, 1,
	      "set an entity slot's serial number the next time its entity is removed (the Set slot serial key), to set up "
	      "entity handle misinterpretation (EHM) on purpose",
	      run_status_t::practice_only, feature_group_t::practice },
	    { "no_focus_sleep", 0, 1,
	      "keep the game running at full speed while its window isn't focused, instead of pausing a little every frame "
	      "to save power",
	      run_status_t::allowed, feature_group_t::client },
	    { "frametime_uncap", 1, 1,
	      "above 1000 fps, count each frame as the time that really passed instead of at least 1 ms, so game time and "
	      "physics don't run ahead of real time",
	      run_status_t::allowed, feature_group_t::client },
	    { "coop_spawn_fix", 1, 1,
	      "when hosting online coop with a partner whose client follows (P2SR), the partner respawns 6 ticks before "
	      "you and drops in exactly 71 ticks every attempt; above 200 ms ping the game holds still a moment while the "
	      "partner's demo starts, with no pause screen",
	      run_status_t::allowed, feature_group_t::client },
	    { "ss_fullscreen_active", 1, 1,
	      "in split-screen coop (Solo Co-op), show only the robot you control, on the whole screen; the Switch robot "
	      "key switches the view with the controls",
	      run_status_t::allowed, feature_group_t::client },
	    // 21: the stock dots' extent, 10 pixels each way of the centre pixel (docs/re/crosshair.md).
	    { "crosshair_pixels", 21, 256,
	      "draw the game's crosshair, and a crosshair picture, this many pixels across, in 1080p pixels while the "
	      "crosshair scales with resolution; 21 is the stock size (0 = the game's own size, untouched)",
	      run_status_t::allowed, feature_group_t::client },
	    { "custom_crosshair", 0, 1,
	      "draw your own crosshair in place of the game's dots: its style, size, gap, thickness, outline, colour and "
	      "opacity are set in the Crosshair section",
	      run_status_t::allowed, feature_group_t::client },
	    { "custom_quickhud", 0, 1,
	      "draw your own portal indicator in place of the game's brackets: a side for each portal, filled while it is "
	      "placed, in a style and colours set in the Crosshair section",
	      run_status_t::allowed, feature_group_t::client },
	    { "recorded_partner", 1, 1,
	      "practise a coop map with a recorded partner from the Practice screen: in Solo Co-op the other robot replays "
	      "a board run's partner from its demo, adapting to you where its run needed its runner or repeating its run "
	      "exactly",
	      run_status_t::practice_only, feature_group_t::practice },
	    { "chat_takeover", 1, 1,
	      "show coop chat in the client's own chat feed and chat box, in place of the game's: lines fade in and out, "
	      "the box selects, copies and pastes, and lines the client causes (the recorded partner's name changes) or "
	      "that only mods read (SourceAutoRecord's sync lines) never show",
	      run_status_t::allowed, feature_group_t::frontend },
	    { "funnel_into_portals", 1, 1,
	      "the game's own help that eases the player into a portal they walk toward (sv_player_funnel_into_portals); "
	      "off, they must line up; switching it off changes gameplay, so runs keep it on",
	      run_status_t::practice_only, feature_group_t::client },
	    { "dialogue_mute", 0, 1,
	      "silence the voice lines (GLaDOS, Wheatley, the announcer, Cave Johnson, the cores and the potato) and keep "
	      "other sounds from ducking under them; the lines play on in silence, so scenes, captions and their timing "
	      "are unchanged and switching it off mid-line brings the rest of the line back",
	      run_status_t::allowed, feature_group_t::client },
	    { "raw_mouse_thread", 1, 1,
	      "read the mouse on a thread of its own, so a 4000 or 8000 Hz mouse no longer costs frame rate; the game gets "
	      "the same mouse movement on the same frames, and menus, clicks and the wheel work as before (with m_rawinput "
	      "1)",
	      run_status_t::allowed, feature_group_t::performance },
	    { "low_latency", 1, 1,
	      "start each frame just in time when frames would queue behind the GPU or the display, so less time passes "
	      "between reading your input and showing the frame, and raise the game's and the renderer's thread priority; "
	      "only when frames start changes, never game time; steps aside while NVIDIA Reflex or AMD Anti-Lag 2 (Video) "
	      "runs",
	      run_status_t::allowed, feature_group_t::performance },
	    { "viewsnaps", 1, 1,
	      "arm a map's viewsnaps from srconfigs' routes: a key sets sensitivity, m_yaw and the raw mouse read's count "
	      "divider so one count up and one right lands the view on the snap, and Reset mouse puts your values back; "
	      "the client never moves the view (Windows, with m_rawinput 1)",
	      run_status_t::allowed, feature_group_t::client },
	    { "no_minor_angle_decay", 1, 1,
	      "stop the view drifting from the pitch clamp: the game's pitch arc cosine is computed precisely in float, as "
	      "SAR's sar_patch_minor_angle_decay does (Windows)",
	      run_status_t::allowed, feature_group_t::client },
	    { "no_small_angle_decay", 1, 1,
	      "stop the view drifting after small turns: an axis the mouse didn't move this frame keeps its angle, as "
	      "SAR's sar_patch_small_angle_decay does",
	      run_status_t::allowed, feature_group_t::client },
	    { "load_delay", 0, 5000,
	      "wait this many milliseconds at the end of every load before the game goes on, as SAR's sar_load_delay does; "
	      "coop runners use it to set where Bridge Testing's ball cycle is when they start",
	      run_status_t::allowed, feature_group_t::client },
	    { "instant_restart", 1, 1,
	      "restart from a savestate of the level's start instead of loading the level, in a game with instant "
	      "savestates",
	      run_status_t::practice_only, feature_group_t::practice },
	    { "takeover", 1, 1, "play the WR in your own view up to a point of it, then hand you the controls",
	      run_status_t::practice_only, feature_group_t::practice },
	    { "wake_workers", 1, 1,
	      "wake the game's worker threads when a load pauses them, instead of waiting up to 100 ms each time until they "
	      "look (Linux; Windows has no such wait)",
	      run_status_t::allowed, feature_group_t::performance },
	    { "karaoke_subtitles", 0, 1,
	      "show who is speaking on the HUD, each word of the subtitle filling as it is spoken, in place of the game's own",
	      run_status_t::practice_only, feature_group_t::practice },
	};

	static_assert( std::size( feature_table ) == static_cast< std::size_t >( feature_t::count ),
	               "every feature needs a table entry" );

	// every row there is: feature_table's, then the classes' by name. the same for as long as the client runs.
	const std::vector< feature_info_t >& feature_rows( );

	// the row of a class that is a feature.
	struct component_entry_t;
	feature_t component_row( const component_entry_t& entry );

	inline std::size_t feature_count( ) {
		return feature_rows( ).size( );
	}

	// no row.
	inline constexpr feature_t no_feature{ static_cast< feature_t >( -1 ) };

	// room for a value of every row.
	inline constexpr std::size_t max_features{ 192 };

	// one value per feature: 0 is off, anything else is on (or a rate for the rows whose maximum is above 1).
	using feature_values_t = std::array< int, max_features >;
	using feature_flags_t  = std::array< bool, max_features >;

	inline const feature_info_t& feature_info( feature_t which ) {
		return feature_rows( )[ static_cast< std::size_t >( which ) ];
	}

	// the row of that name, no_feature for none: for what knows a class's row only by name.
	feature_t row_named( const char* name );

	// one of the rows p2sr_performance switches.
	inline bool performance_row( feature_t which ) {
		return feature_info( which ).m_group == feature_group_t::performance;
	}

	inline feature_values_t default_features( ) noexcept {
		feature_values_t values{ };

		for( std::size_t index = 0; index < feature_count( ); ++index )
			values[ index ] = feature_rows( )[ index ].m_default;

		return values;
	}

	// a feature acts only when it is switched on, installed, and allowed in the current mode: in Run mode not
	// practice_only, and not below the row's Run mode minimum.
	inline bool feature_active( feature_t which, int value, bool available, run_mode_t mode ) noexcept {
		if( !value || !available )
			return false;

		if( mode == run_mode_t::practice )
			return true;

		const feature_info_t& info = feature_info( which );
		return info.m_run_status != run_status_t::practice_only && value >= info.m_run_minimum;
	}

	// the strictest run status among the active features; what the run-mode badge shows ("legal" when allowed).
	inline run_status_t strictest_run_status( const feature_values_t& values, const feature_flags_t& available,
	                                          run_mode_t mode ) noexcept {
		run_status_t strictest = run_status_t::allowed;

		for( std::size_t index = 0; index < feature_count( ); ++index ) {
			const auto which = static_cast< feature_t >( index );
			if( feature_active( which, values[ index ], available[ index ], mode ) &&
			    feature_rows( )[ index ].m_run_status > strictest )
				strictest = feature_rows( )[ index ].m_run_status;
		}

		return strictest;
	}

	inline const char* run_status_name( run_status_t status ) noexcept {
		switch( status ) {
		case run_status_t::allowed:
			return "allowed";
		case run_status_t::pending_approval:
			return "pending_approval";
		case run_status_t::practice_only:
			return "practice_only";
		default:
			return "unknown";
		}
	}

	inline const char* run_mode_name( run_mode_t mode ) noexcept {
		return mode == run_mode_t::practice ? "practice" : "run";
	}

}
