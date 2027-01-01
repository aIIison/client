#pragma once

#include "coop/robot_switch.h"
#include "settings/row_conditions.h"

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string>

// the SAR setup import's tables: the client's row for a SAR cvar and its command for a bound one, and the aliases
// srconfigs gives runners to bind. Each SAR row names where SAR says what the cvar does (its docs/cvars.md); a cvar
// with no row here is skipped. Portable data.
namespace p2sr::sar_import {
	// how a SAR cvar's value becomes its row's.
	enum class value_map_t : std::uint8_t {
		toggle,     // any value but 0 is on
		positive,   // above 0 is on; 0 and below set nothing (SAR's off and "don't")
		fast_load,  // a preset (full, normal, sla) is on, none is off
		// above 0 the number as is, kept in the row's range; 0 and below set nothing (SAR's "not forced").
		positive_number,
		choice,  // value by value through m_values; a value not listed sets nothing
		skip,    // nothing to set: m_note says why
	};

	// one SAR value and the row's for it.
	struct sar_value_t {
		const char* m_sar;
		const char* m_row;
	};

	struct sar_cvar_t {
		const char* m_cvar;     // the name, or a prefix ending in '*'
		const char* m_setting;  // the client's row: a setting's name, else a game option's cvar; null for skip
		value_map_t m_map;
		const char* m_note;    // why it is skipped; null for a row
		const char* m_source;  // what SAR says it does

		// choice only.
		const sar_value_t* m_values{ };
		std::size_t        m_value_count{ };
	};

	// the range of the row a number goes to.
	struct row_range_t {
		double m_minimum{ };
		double m_maximum{ };
		bool   m_whole{ };
	};

	inline constexpr const char* sar_docs{ "SAR docs/cvars.md" };

	inline constexpr sar_value_t demo_block_all[]{ { "1", "all" } };  // 0 leaves sar_demo_blacklist to say

	// the HUD's elements are set up in the HUD editor, for each layout.
	inline constexpr const char* hud_editor{ "The client's HUD is set up in the HUD editor (HUD & crosshair > HUD)." };

	inline constexpr sar_cvar_t sar_cvars[]{
	    // -- rows --
	    { "sar_prevent_ehm", "feature_prevent_ehm", value_map_t::toggle, nullptr,
	      "Prevents Entity Handle Misinterpretation (EHM) from happening." },
	    { "sar_disable_no_focus_sleep", "feature_no_focus_sleep", value_map_t::toggle, nullptr,
	      "Does not yield the CPU when game is not focused." },
	    { "sar_prevent_steam_logon_disconnect", "feature_keep_steam_logon", value_map_t::toggle, nullptr,
	      "Prevents the engine from kicking clients due to No Steam logon." },
	    { "sar_disable_weapon_sway", "feature_no_weapon_sway", value_map_t::toggle, nullptr,
	      "Disables the viewmodel lagging behind." },
	    { "sar_disable_viewmodel_shadows", "feature_no_viewmodel_shadow", value_map_t::toggle, nullptr,
	      "Disables the shadows on the viewmodel." },
	    { "sar_frametime_uncap", "feature_frametime_uncap", value_map_t::toggle, nullptr,
	      "Removes the 10-1000 FPS cap on frametime." },
	    { "sar_patch_minor_angle_decay", "feature_no_minor_angle_decay", value_map_t::toggle, nullptr,
	      "Patches minor pitch angle decay present on Windows version of the game." },
	    { "sar_patch_small_angle_decay", "feature_no_small_angle_decay", value_map_t::toggle, nullptr,
	      "Patches small angle decay (not minor decay)." },
	    { "sar_fast_load_preset", "performance_loading", value_map_t::fast_load, nullptr,
	      "Sets all loading fixes to preset values." },
	    { "sar_loads_uncap", "performance_loading", value_map_t::toggle, nullptr,
	      "Temporarily set fps_max to 0 during loads." },
	    { "sar_autorecord", "feature_auto_demos", value_map_t::positive, nullptr,
	      "Enables or disables automatic demo recording." },
	    { "sar_force_fov", "cl_fov", value_map_t::positive_number, nullptr, "Forces player FOV." },
	    { "sar_force_viewmodel_fov", "cl_viewmodelfov", value_map_t::positive_number, nullptr,
	      "Forces viewmodel FOV." },
	    { "sar_demo_blacklist_all", "demo_commands_block", value_map_t::choice, nullptr,
	      "Stop all commands from being run by demo playback.", demo_block_all, std::size( demo_block_all ) },

	    // -- nothing to set: the client does it, or has a place for it --
	    { "sar_load_delay", nullptr, value_map_t::skip,
	      "Set it for each coop session in Session settings > Coop: the client never saves the load delay.",
	      "Delay for this number of milliseconds at the end of a load." },
	    { "sar_disable_coop_score_hud", nullptr, value_map_t::skip,
	      "Nothing to set: the client never draws the coop score panel.",
	      "Disables the coop score HUD which appears in demo playback." },
	    { "sar_disable_challenge_stats_hud", nullptr, value_map_t::skip,
	      "Nothing to set: the client never shows the game's challenge mode popup.",
	      "Disables opening the challenge mode stats HUD." },
	    { "sar_disable_challenge_stats_hud_partner", nullptr, value_map_t::skip,
	      "The client never shows the game's challenge mode stats popup.",
	      "Closes the challenge mode stats HUD after your coop partner does." },
	    { "sar_always_transmit_heavy_ents", nullptr, value_map_t::skip, "Nothing to set: the client always sends them.",
	      "Always transmit large but seldom changing edicts to clients to prevent lag spikes." },
	    { "sar_fix_viewmodel_bug", nullptr, value_map_t::skip, "The client always brings the portal gun back.",
	      "Fixes the viewmodel seemingly randomly disappearing." },
	    { "sar_demo_blacklist", nullptr, value_map_t::skip,
	      "Set Block demo commands in Demos & boards > Demos; it blocks all of a demo's commands unless you pick the "
	      "list. SAR's list doesn't come over.",
	      "Stop a set of commands from being run by demo playback." },
	    { "sar_demo_blacklist*", nullptr, value_map_t::skip,
	      "Set Blocked demo commands in Demos & boards > Demos; SAR's list doesn't come over.",
	      "Add a command to the demo blacklist." },
	    { "sar_record_*", nullptr, value_map_t::skip, "The client records every attempt and names its demos itself.",
	      "Start recording a demo at the tick specified." },
	    { "sar_demo_*", nullptr, value_map_t::skip, "The client records every attempt and names its demos itself.",
	      "Demo recording options." },
	    { "sar_challenge_autostop", nullptr, value_map_t::skip,
	      "The client records every attempt and names its demos itself.",
	      "Stops demo recording at the end of a challenge mode run." },
	    { "sar_speedrun_*", nullptr, value_map_t::skip,
	      "The client times runs by the speedrun rules itself (Challenge mode, Full game).",
	      "The speedrun timer's options." },
	    { "sar_mtrigger_*", nullptr, value_map_t::skip,
	      "The client times runs by the speedrun rules itself (Challenge mode, Full game).",
	      "The speedrun timer's options." },
	    { "sar_timer_*", nullptr, value_map_t::skip,
	      "The client times runs by the speedrun rules itself (Challenge mode, Full game).", "SAR's timer." },
	    { "sar_cm_rightwarp", nullptr, value_map_t::skip, "Not needed: the client starts the chamber you pick.",
	      "Fix CM wrongwarp." },
	    { "sar_loads_norender", nullptr, value_map_t::skip, "The client's loading screen covers every load itself.",
	      "Temporarily set mat_norendering to 1 during loads." },
	    { "sar_disable_progress_bar_update", nullptr, value_map_t::skip,
	      "The client's loading screen covers every load itself.", "Disables excessive usage of progress bar." },
	    { "sar_prevent_mat_snapshot_recompute", nullptr, value_map_t::skip,
	      "The client has no such fix; Faster loads (Performance > Speed) speeds loads up its own way.",
	      "Shortens loading times by preventing state snapshot recomputation." },
	    { "sar_con_filter*", nullptr, value_map_t::skip, "The client's console hides the same lines. Yours go into General > Console > Your own filters.",
	      "SAR's console filter." },
	    { "sar_toast_*", nullptr, value_map_t::skip, "Toasts are SAR's; the client shows its own notices.",
	      "SAR's toasts." },
	    { "sar_ghost_*", nullptr, value_map_t::skip, "Ghost servers are SAR's; the client's Ghost races the run you compare against.",
	      "SAR's ghost servers." },
	    { "sar_dpi_scale", "viewsnap_divider", value_map_t::positive_number, nullptr,
	      "Fraction to scale mouse DPI down by." },

	    // -- the crosshair: the client's own, set in its section --
	    { "sar_crosshair_mode", nullptr, value_map_t::skip, "Set your own crosshair in HUD & crosshair > Crosshair.",
	      "Set the crosshair mode: 0 default, 1 customizable, 2 from a .png." },
	    { "sar_quickhud_mode", nullptr, value_map_t::skip,
	      "Set your own portal indicator in HUD & crosshair > Portal indicator.",
	      "Set the quickhud mode: 0 default, 1 customizable, 2 from a .png." },
	    { "cl_crosshair_t", nullptr, value_map_t::skip, "Set Style in HUD & crosshair > Crosshair.",
	      "Removes the top line from the crosshair." },
	    { "cl_crosshairdot", nullptr, value_map_t::skip,
	      "Pick a style with a centre dot in HUD & crosshair > Crosshair.",
	      "Decides if there is a dot in the middle of the crosshair." },
	    { "cl_crosshairalpha", nullptr, value_map_t::skip,
	      "Pick a shape as Style, then set Colour with its opacity, as #RRGGBBAA, in HUD & crosshair > Crosshair.",
	      "Change the amount of transparency." },
	    { "sar_crosshair*", nullptr, value_map_t::skip, "Set your own crosshair in HUD & crosshair > Crosshair.",
	      "Set the crosshair mode." },
	    { "sar_quickhud*", nullptr, value_map_t::skip, "Set your own portal indicator in HUD & crosshair > Portal indicator.",
	      "Set the quickhud mode." },
	    { "cl_crosshairsize", nullptr, value_map_t::skip,
	      "Pick a shape as Style, then set Arm length in HUD & crosshair > Crosshair; SAR's numbers aren't the "
	      "client's pixels.",
	      "Changes the size of the crosshair." },
	    { "cl_crosshairgap", nullptr, value_map_t::skip,
	      "Pick a shape as Style, then set Gap in HUD & crosshair > Crosshair; SAR's numbers aren't the client's "
	      "pixels.",
	      "Changes the distance of the crosshair lines from the center of screen." },
	    { "cl_crosshairthickness", nullptr, value_map_t::skip,
	      "Pick a shape as Style, then set Thickness in HUD & crosshair > Crosshair; SAR's numbers aren't the "
	      "client's pixels.",
	      "Changes the thickness of the crosshair lines." },
	    { "cl_crosshaircolor_r", nullptr, value_map_t::skip,
	      "Pick a shape as Style, then set Colour in HUD & crosshair > Crosshair.",
	      "Changes the color of the crosshair." },
	    { "cl_crosshaircolor_g", nullptr, value_map_t::skip,
	      "Pick a shape as Style, then set Colour in HUD & crosshair > Crosshair.",
	      "Changes the color of the crosshair." },
	    { "cl_crosshaircolor_b", nullptr, value_map_t::skip,
	      "Pick a shape as Style, then set Colour in HUD & crosshair > Crosshair.",
	      "Changes the color of the crosshair." },
	    { "cl_quickhud_alpha", nullptr, value_map_t::skip,
	      "Pick a shape as Style, then set the portal colours with their opacity, as #RRGGBBAA, in HUD & "
	      "crosshair > Portal indicator.",
	      "Change the amount of transparency." },
	    { "cl_quickhudleftcolor_r", nullptr, value_map_t::skip,
	      "Pick a shape as Style, then set Blue portal colour in HUD & crosshair > Portal indicator.",
	      "Changes the color of the left quickhud." },
	    { "cl_quickhudleftcolor_g", nullptr, value_map_t::skip,
	      "Pick a shape as Style, then set Blue portal colour in HUD & crosshair > Portal indicator.",
	      "Changes the color of the left quickhud." },
	    { "cl_quickhudleftcolor_b", nullptr, value_map_t::skip,
	      "Pick a shape as Style, then set Blue portal colour in HUD & crosshair > Portal indicator.",
	      "Changes the color of the left quickhud." },
	    { "cl_quickhudrightcolor_r", nullptr, value_map_t::skip,
	      "Pick a shape as Style, then set Orange portal colour in HUD & crosshair > Portal indicator.",
	      "Changes the color of the right quickhud." },
	    { "cl_quickhudrightcolor_g", nullptr, value_map_t::skip,
	      "Pick a shape as Style, then set Orange portal colour in HUD & crosshair > Portal indicator.",
	      "Changes the color of the right quickhud." },
	    { "cl_quickhudrightcolor_b", nullptr, value_map_t::skip,
	      "Pick a shape as Style, then set Orange portal colour in HUD & crosshair > Portal indicator.",
	      "Changes the color of the right quickhud." },

	    // -- the HUD: an element of the client's, shown in the HUD editor --
	    { "sar_hud_position", nullptr, value_map_t::skip,
	      "Show the Position element in the HUD editor (HUD & crosshair > HUD).",
	      "Draws absolute position of the client." },
	    { "sar_hud_angles", nullptr, value_map_t::skip,
	      "Show the Angles element in the HUD editor (HUD & crosshair > HUD).",
	      "Draws absolute view angles of the client." },
	    { "sar_hud_velocity", nullptr, value_map_t::skip,
	      "Show the Velocity or Speed element in the HUD editor (HUD & crosshair > HUD).",
	      "Draws velocity of the client." },
	    { "sar_hud_precision", nullptr, value_map_t::skip,
	      "Set Decimals in the Position, Angles and Velocity elements' options in the HUD editor.",
	      "Precision of HUD numbers." },
	    { "sar_hud_velocity_precision", nullptr, value_map_t::skip,
	      "Set Decimals in the Velocity element's options in the HUD editor.", "Precision of velocity HUD numbers." },
	    { "sar_hud_fps", nullptr, value_map_t::skip,
	      "Show the Performance element in the HUD editor (HUD & crosshair > HUD).",
	      "Show fps (frames per second) on the SAR hud." },
	    { "sar_hud_jump", nullptr, value_map_t::skip,
	      "Show the Jump stats element in the HUD editor (HUD & crosshair > HUD).", "Draws current jump distance." },
	    { "sar_hud_groundspeed", nullptr, value_map_t::skip,
	      "Show the Jump stats element (its Takeoff speed) in the HUD editor (HUD & crosshair > HUD).",
	      "Draw the speed of the player upon leaving the ground." },
	    { "sar_hud_*", nullptr, value_map_t::skip, hud_editor, "SAR's text HUD." },
	    { "sar_sr_hud*", nullptr, value_map_t::skip,
	      "Show the Timer element in the HUD editor (HUD & crosshair > HUD).", "Draws speedrun timer." },
	    { "sar_ihud*", nullptr, value_map_t::skip, "Show the Inputs element in the HUD editor (HUD & crosshair > HUD).",
	      "SAR's input HUD." },
	    { "sar_strafesync*", nullptr, value_map_t::skip,
	      "Show the Strafe sync element in the HUD editor (HUD & crosshair > HUD).", "Shows strafe sync stats." },
	    { "sar_performance_hud*", nullptr, value_map_t::skip,
	      "Show the Performance element in the HUD editor (HUD & crosshair > HUD).", "Enables the performance HUD." },
	    { "sar_portalgun_hud*", nullptr, value_map_t::skip, hud_editor, "SAR's portal gun HUD." },
	    { "sar_lphud*", nullptr, value_map_t::skip, "The client's HUD has no portal counter.",
	      "Enables or disables the portals display on screen." },
	    { "sar_strafehud*", nullptr, value_map_t::skip,
	      "The client's HUD has no strafe graph; the Strafe sync element is the nearest (HUD editor).",
	      "Enables or disables strafe hud." },
	    { "sar_strafe_quality*", nullptr, value_map_t::skip,
	      "The client's HUD has no strafe quality bar; the Strafe sync element is the nearest (HUD editor).",
	      "Enables or disables the strafe quality HUD." },
	    { "sar_velocitygraph*", nullptr, value_map_t::skip,
	      "The client's HUD has no velocity graph; the Speed element shows your speed (HUD editor).",
	      "Shows velocity graph." },
	    { "sar_cheat_hud*", nullptr, value_map_t::skip,
	      "The client's HUD has no cheat warning; its Status chips show the run's status (HUD editor).",
	      "Display a warning in the HUD when cheats are active." },
	    { "sar_scrollspeed*", nullptr, value_map_t::skip, "The client's HUD has no scroll speed meter.",
	      "Show a HUD indicating your scroll speed for coop." },
	    { "sar_rhythmgame*", nullptr, value_map_t::skip, "The client's HUD has no ground frame popups.",
	      "Show a HUD indicating your groundframes as rhythm game like popups." },
	    { "sar_pp_*", nullptr, value_map_t::skip, "The client has no portal placement preview.",
	      "Enables or disables the portals placement HUD." },
	    { "sar_aim_point*", nullptr, value_map_t::skip, "The client has no aim point marker.",
	      "Overlays a marker with coordinates at the point you're aiming at." },
	    { "sar_minimap_*", nullptr, value_map_t::skip, "The client has no minimap.", "SAR's minimap." },

	    // -- SAR's own tools, which the client has nothing like --
	    { "sar_tas_*", nullptr, value_map_t::skip, "TAS playback is SAR's; the client doesn't play TAS scripts.",
	      "SAR's TAS player." },
	    { "sar_cam_*", nullptr, value_map_t::skip, "The client has no free camera or camera paths.",
	      "SAR's camera tools." },
	    { "sar_trace_*", nullptr, value_map_t::skip, "The client has no player trace.", "SAR's player trace." },
	    { "sar_render_*", nullptr, value_map_t::skip, "The client doesn't render demos to video.",
	      "SAR's demo renderer." },
	    { "sar_ruler_*", nullptr, value_map_t::skip, "The client has no ruler.", "SAR's ruler." },
	    { "sar_vphys_*", nullptr, value_map_t::skip, "The client has no physics debug HUD.",
	      "Enables or disables the vphys HUD." },
	    { "sar_ehm_hud*", nullptr, value_map_t::skip, "The client has no EHM debug HUD.", "Enables EHM debug HUD." },
	    { "sar_ei_hud*", nullptr, value_map_t::skip, "The client has no entity inspection.",
	      "Draws entity inspection data." },
	    { "sar_inspection_*", nullptr, value_map_t::skip, "The client has no entity inspection.",
	      "Saves inspection data even when session tick does not increment." },
	    { "sar_stats_*", nullptr, value_map_t::skip, "The client keeps no such stats.",
	      "SAR's jump, step and velocity stats." },
	    { "sar_patch_*", nullptr, value_map_t::skip, "The client has no such patch.",
	      "Patches to the game's movement and view." },
	    { "sar_portalcolor_*", nullptr, value_map_t::skip, "The client doesn't change portal colours.",
	      "Enable custom portal colors." },
	    { "sar_metronome*", nullptr, value_map_t::skip, "The client has no metronome.", "Enable metronome." },
	    { "sar_discord_*", nullptr, value_map_t::skip, "The client has no Discord presence.",
	      "Enables Discord Rich Presence integration." },
	    { "sar_twitch_*", nullptr, value_map_t::skip, "The client has no Twitch chat.",
	      "Enables Twitch chat integration." },
	    { "sar_achievement_*", nullptr, value_map_t::skip, "The client has no achievement tracker.",
	      "Enables achievement tracker toasts." },
	    { "sar_timeline_*", nullptr, value_map_t::skip, "The client adds no Steam Timeline markers.",
	      "Add split markers to the Steam Timeline." },
	    { "sar_stitcher*", nullptr, value_map_t::skip, "The client has no image stitcher.",
	      "Enable the image stitcher." },
	    { "sar_fcps_*", nullptr, value_map_t::skip, "The client has no FCPS tools.", "SAR's FCPS animation." },
	    { "sar_autojump", nullptr, value_map_t::skip, "The client has no auto jump.",
	      "Enables automatic jumping on the server." },
	    { "sar_autostrafe", nullptr, value_map_t::skip, "The client has no auto strafe.",
	      "Automatically strafes in your current wishdir." },
	    { "sar_aircontrol", nullptr, value_map_t::skip, "The client doesn't change the game's movement.",
	      "Enables more air-control on the server." },
	    { "sar_jumpboost", nullptr, value_map_t::skip, "The client doesn't change the game's movement.",
	      "Enables special game movement on the server." },
	    { "sar_duckjump", nullptr, value_map_t::skip, "The client doesn't change the game's movement.",
	      "Allows duck-jumping even when fully crouched." },
	    { "sar_ensure_slope_boost", nullptr, value_map_t::skip, "The client doesn't change the game's movement.",
	      "Ensures a successful slope boost." },
	    { "sar_force_qc", nullptr, value_map_t::skip, "The client doesn't change the game's movement.",
	      "When ducking, forces view offset to always be at standing height." },
	    { "sar_floor_reportals", nullptr, value_map_t::skip, "The client doesn't change how portals are placed.",
	      "Toggles floor reportals." },
	    { "sar_portals_thru_portals", nullptr, value_map_t::skip, "The client doesn't change how portals are placed.",
	      "Allow firing portals through portals." },
	    { "sar_disable_autograb", nullptr, value_map_t::skip, "The client doesn't change coop's auto-grab.",
	      "Disables the auto-grab in coop." },
	    { "sar_disable_save_status_hud", nullptr, value_map_t::skip,
	      "The client has no setting for the game's saving notice.",
	      "Disables the saving/saved HUD which appears when you make a save." },
	    { "sar_disable_steam_pause", nullptr, value_map_t::skip, "The client doesn't change the Steam overlay's pause.",
	      "Prevents pauses from steam overlay." },
	    { "sar_unlocked_chapters", nullptr, value_map_t::skip, "The client's Full game screen starts any chapter.",
	      "Max unlocked chapter." },
	    { "sar_loads_coop_dots", nullptr, value_map_t::skip, "The client's loading screen covers every load itself.",
	      "Toggles the loading screen dots during map transitions in coop." },
	    { "sar_pause_*", nullptr, value_map_t::skip, "The client has no pause at a tick.",
	      "Pause at the specified tick." },
	};

	// the row for a SAR cvar; null for one the table doesn't name.
	const sar_cvar_t* find_sar_cvar( const std::string& name ) noexcept;

	// a SAR value as its row takes it ("1", "0", "110", "all"): a number kept in range, the row's when it goes to a
	// number row; false when the value sets nothing (a skip row, sar_autorecord -1, sar_force_fov 0,
	// sar_demo_blacklist_all 0).
	bool sar_cvar_value( const sar_cvar_t& row, const std::string& value, const row_range_t& range, std::string& out );

	// -- commands --

	inline constexpr const char* restart_command{ "p2sr_restart" };
	inline constexpr const char* bookmark_save_command{ "p2sr_mark" };
	inline constexpr const char* bookmark_load_command{ "p2sr_goto" };
	inline constexpr const char* timescale_command{ "p2sr_timescale" };
	inline constexpr const char* chat_command{ "say" };

	// srconfigs' word for resetting the run, which each of its categories defines anew.
	inline constexpr const char* reset_word{ "do_reset" };

	// a command the Keys & mouse page has a row for, and what that row is called.
	struct client_key_t {
		const char* m_command;
		const char* m_label;
	};

	inline constexpr client_key_t client_keys[]{
	    { restart_command, "Restart" },
	    { coop::switch_command, "Switch robot" },
	    { bookmark_save_command, "Save bookmark" },
	    { bookmark_load_command, "Load bookmark" },
	    { "noclip", "Noclip" },
	    { timescale_command, "Timescale" },
	    { "p2sr_snap next", "Arm next snap" },
	    { "p2sr_snap prev", "Previous snap" },
	    { "p2sr_snap reset", "Reset mouse" },
	    { chat_command, "Chat" },
	    { "save quick", "Quick save" },
	    { "load quick", "Quick load" },
	};

	// the row's name for a command; null for one without a row here.
	const char* client_key_label( const std::string& command ) noexcept;

	// a command of the game, SAR or srconfigs, and the client's for the same. it is the whole line: with more words
	// ("restart_level 1") it is another command.
	struct client_command_t {
		const char* m_command;
		const char* m_client;
	};

	inline constexpr client_command_t client_commands[]{
	    { reset_word, restart_command },
	    { "restart_level", restart_command },
	    { "mp_restart_level", restart_command },
	    { "restart", restart_command },
	    { "sar_teleport_setpos", bookmark_save_command },
	    { "sar_teleport", bookmark_load_command },
	    { "sar_chat", chat_command },
	    { "incrementvar in_forceuser 0 1 1", coop::switch_command },
	};

	// the client's command for a whole line; null for none.
	const char* find_client_command( const std::string& command ) noexcept;

	// whether the client's Restart does this by itself: a stop left beside it would cut the client's own demo short.
	bool part_of_restart( const std::string& command ) noexcept;

	// -- srconfigs --

	// what a word srconfigs gives runners to bind does (its README and
	// srconfigs/aliases.cfg).
	enum class srconfigs_word_t : std::uint8_t {
		scroll_up,          // +scrollup: jump, or use / a portal while their toggle is on
		scroll_down,        // +scrolldown
		dialogue_toggle,    // dialogue on and off
		dialogue_hold,      // +dialogue: dialogue on while held
		funnel_toggle,      // funneling_toggle
		funnel_hold,        // +funneling
		fullbright_toggle,  // fullbright_toggle
		fullbright_hold,    // +fullbright
		sens_toggle,        // customsens_toggle <sensitivity>
		sens_hold,          // +customsens <sensitivity>
		lowsens_toggle,     // lowsens_toggle: customsens at 0.01
		lowsens_hold,       // +lowsens
		useswap_toggle,     // the scroll wheel uses instead of jumping
		useswap_hold,       // +useswap
		supershoot_toggle,  // the scroll wheel shoots a portal
		supershoot_hold,    // +supershoot
		fps30_toggle,       // 30fps_toggle: fps_max 30
		fps30_hold,         // +30fps
		contimes_toggle,    // console lines at the top left
		contimes_hold,      // +contimes
		slowwalk_toggle,    // slowwalk_toggle [speed]: comes over as Slow walk's held key
		slowwalk_hold,      // +slowwalk [speed]
		toggleduck,         // crouch on and off
		swapsplit,          // the other robot in Solo Co-op
		chat,               // the chat box
		do_load,            // load a save, not in challenge mode
		saveload,           // saveload <name>: save and load at once
		cm_only,            // cm_only <command>: only in challenge mode
		non_cm_only,        // non_cm_only <command>
		cat_only,           // cat_only <category> <command>
		non_cat_only,       // non_cat_only <category> <command>
		viewsnap_next,      // viewsnap_next: arm the route's next snap
		viewsnap_prev,      // viewsnap_prev
		viewsnap_reset,     // reset_sens: put the mouse back
		unsupported,        // a word srconfigs has that the client can't do: m_note
	};

	struct srconfigs_alias_t {
		const char*      m_word;
		srconfigs_word_t m_kind;
		const char*      m_note;  // for unsupported: why
	};

	// a snap typed into a bind: the client arms a map's route, one snap at a time.
	inline constexpr const char* bare_snap{ "A bind that sets one snap by itself has no client row; the route for the "
	                                        "map arms its snaps with Arm next snap." };

	inline constexpr srconfigs_alias_t srconfigs_aliases[]{
	    { "+scrollup", srconfigs_word_t::scroll_up, nullptr },
	    { "+scrolldown", srconfigs_word_t::scroll_down, nullptr },
	    { "dialogue_toggle", srconfigs_word_t::dialogue_toggle, nullptr },
	    { "+dialogue", srconfigs_word_t::dialogue_hold, nullptr },
	    { "funneling_toggle", srconfigs_word_t::funnel_toggle, nullptr },
	    { "+funneling", srconfigs_word_t::funnel_hold, nullptr },
	    { "fullbright_toggle", srconfigs_word_t::fullbright_toggle, nullptr },
	    { "+fullbright", srconfigs_word_t::fullbright_hold, nullptr },
	    { "customsens_toggle", srconfigs_word_t::sens_toggle, nullptr },
	    { "+customsens", srconfigs_word_t::sens_hold, nullptr },
	    { "lowsens_toggle", srconfigs_word_t::lowsens_toggle, nullptr },
	    { "+lowsens", srconfigs_word_t::lowsens_hold, nullptr },
	    { "useswap_toggle", srconfigs_word_t::useswap_toggle, nullptr },
	    { "+useswap", srconfigs_word_t::useswap_hold, nullptr },
	    { "supershoot_toggle", srconfigs_word_t::supershoot_toggle, nullptr },
	    { "+supershoot", srconfigs_word_t::supershoot_hold, nullptr },
	    { "30fps_toggle", srconfigs_word_t::fps30_toggle, nullptr },
	    { "+30fps", srconfigs_word_t::fps30_hold, nullptr },
	    { "contimes_toggle", srconfigs_word_t::contimes_toggle, nullptr },
	    { "+contimes", srconfigs_word_t::contimes_hold, nullptr },
	    { "slowwalk_toggle", srconfigs_word_t::slowwalk_toggle, nullptr },
	    { "+slowwalk", srconfigs_word_t::slowwalk_hold, nullptr },
	    { "toggleduck", srconfigs_word_t::toggleduck, nullptr },
	    { "swapsplit", srconfigs_word_t::swapsplit, nullptr },
	    { "chat", srconfigs_word_t::chat, nullptr },
	    { "do_load", srconfigs_word_t::do_load, nullptr },
	    { "saveload", srconfigs_word_t::saveload, nullptr },
	    { "cm_only", srconfigs_word_t::cm_only, nullptr },
	    { "+cm_only", srconfigs_word_t::cm_only, nullptr },
	    { "non_cm_only", srconfigs_word_t::non_cm_only, nullptr },
	    { "+non_cm_only", srconfigs_word_t::non_cm_only, nullptr },
	    { "cat_only", srconfigs_word_t::cat_only, nullptr },
	    { "+cat_only", srconfigs_word_t::cat_only, nullptr },
	    { "non_cat_only", srconfigs_word_t::non_cat_only, nullptr },
	    { "+non_cat_only", srconfigs_word_t::non_cat_only, nullptr },
	    { "togglesprint", srconfigs_word_t::unsupported, "Sprinting is INFRA's; Portal 2 has none." },
	    { "viewsnap_next", srconfigs_word_t::viewsnap_next, nullptr },
	    { "viewsnap_prev", srconfigs_word_t::viewsnap_prev, nullptr },
	    { "reset_sens", srconfigs_word_t::viewsnap_reset, nullptr },
	    { "viewsnap_reset", srconfigs_word_t::viewsnap_reset, nullptr },
	    { "viewsnap", srconfigs_word_t::unsupported, bare_snap },
	    { "viewsnap_delta", srconfigs_word_t::unsupported, bare_snap },
	    { "minisnap", srconfigs_word_t::unsupported, bare_snap },
	    { "sens_horiz_only", srconfigs_word_t::unsupported, bare_snap },
	    { "sens_horiz_only_snap", srconfigs_word_t::unsupported, bare_snap },
	    { "set_sens", srconfigs_word_t::unsupported, bare_snap },
	    { "auto", srconfigs_word_t::unsupported, "The client picks the category itself." },
	    { "run_chapter", srconfigs_word_t::unsupported, "Start chapter runs from the Full game screen." },
	    { "run_cur_chapter", srconfigs_word_t::unsupported, "Start chapter runs from the Full game screen." },
	    { "map_list", srconfigs_word_t::unsupported, "Pick maps from the Practice screen." },
	};

	// the srconfigs word, or null for one it doesn't have.
	const srconfigs_alias_t* find_srconfigs_alias( const std::string& word ) noexcept;

	// srconfigs' svars a player sets and their defaults (its README).
	inline constexpr const char* fullbright_amount_svar{ "fullbright_amount" };
	inline constexpr const char* solocoop_fullscreen_svar{ "solocoop_fullscreen" };

	// srconfigs' viewsnap svars and the viewsnaps rows they set (features/viewsnaps/viewsnaps.h).
	// a choice svar picks a route: it sets the map's route row whose choice
	// is "<svar>=<value>" (viewsnaps::route_choice_id), whichever map that is.
	struct viewsnap_svar_t {
		const char* m_svar;
		const char* m_row;
		bool        m_number;  // a number, kept in the row's range; else a switch (0 or 1) or a choice
		bool        m_choice;
	};

	inline constexpr viewsnap_svar_t viewsnap_svars[]{
	    { "viewsnap_dpi_scale", "viewsnap_divider", true, false },
	    { "viewsnap_enable_on_load", "viewsnap_auto_arm", false, false },
	    { "viewsnap_show_info", "viewsnap_hint", false, false },
	    { "viewsnap_crazy_box", nullptr, false, true },
	    { "viewsnap_secret_panel", nullptr, false, true },
	};

	// srconfigs' slow walk speed when none is given, and the client's row's
	// nearest whole number.
	inline constexpr double srconfigs_slow_walk{ 83.967 };
}
