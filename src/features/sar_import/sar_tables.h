#pragma once

#include "settings/row_conditions.h"

#include <cstdint>
#include <string>

// the SAR setup import's tables (#1243): which client row does what a SAR
// cvar did, and the aliases srconfigs gives runners to bind. Each SAR row
// names where SAR says what the cvar does (its docs/cvars.md); a cvar with
// no row here is skipped. Portable data.
namespace p2sr::sar_import {
	// how a SAR cvar's value becomes its row's.
	enum class value_map_t : std::uint8_t {
		toggle,     // any value but 0 is on
		positive,   // above 0 is on; 0 and below set nothing (SAR's off and "don't")
		fast_load,  // a preset (full, normal, sla) is on, none is off
		skip,       // nothing to set: m_note says why
	};

	struct sar_cvar_t {
		const char* m_cvar;     // the name, or a prefix ending in '*'
		const char* m_setting;  // the client's row (a setting's name); null for skip
		value_map_t m_map;
		const char* m_note;    // why it is skipped; null for a row
		const char* m_source;  // what SAR says it does
	};

	inline constexpr const char* sar_docs{ "SAR docs/cvars.md" };

	inline constexpr sar_cvar_t sar_cvars[]{
	    { "sar_prevent_ehm", "feature_prevent_ehm", value_map_t::toggle, nullptr, "Prevents Entity Handle Misinterpretation (EHM) from happening." },
	    { "sar_disable_no_focus_sleep", "feature_no_focus_sleep", value_map_t::toggle, nullptr, "Does not yield the CPU when game is not focused." },
	    { "sar_prevent_steam_logon_disconnect", "feature_keep_steam_logon", value_map_t::toggle, nullptr, "Prevents the engine from kicking clients due to No Steam logon." },
	    { "sar_disable_coop_score_hud", nullptr, value_map_t::skip, "Nothing to set: the client never draws the coop score panel.", "Disables the coop score HUD which appears in demo playback." },
	    { "sar_disable_challenge_stats_hud", nullptr, value_map_t::skip, "Nothing to set: the client never shows the game's challenge mode popup.", "Disables opening the challenge mode stats HUD." },
	    { "sar_disable_weapon_sway", "feature_no_weapon_sway", value_map_t::toggle, nullptr, "Disables the viewmodel lagging behind." },
	    { "sar_disable_viewmodel_shadows", "feature_no_viewmodel_shadow", value_map_t::toggle, nullptr, "Disables the shadows on the viewmodel." },
	    { "sar_always_transmit_heavy_ents", nullptr, value_map_t::skip, "Nothing to set: the client always sends them.", "Always transmit large but seldom changing edicts to clients to prevent lag spikes." },
	    { "sar_fast_load_preset", "performance_loading", value_map_t::fast_load, nullptr, "Sets all loading fixes to preset values." },
	    { "sar_loads_uncap", "performance_loading", value_map_t::toggle, nullptr, "Temporarily set fps_max to 0 during loads." },
	    { "sar_autorecord", "feature_auto_demos", value_map_t::positive, nullptr, "Enables or disables automatic demo recording." },
	    { "sar_fix_viewmodel_bug", nullptr, value_map_t::skip, "The client always brings the portal gun back.", "Fixes the viewmodel seemingly randomly disappearing." },
	    { "sar_disable_challenge_stats_hud_partner", nullptr, value_map_t::skip, "The client never shows the game's challenge mode stats popup.", "Closes the challenge mode stats HUD after your coop partner does." },
	    { "sar_demo_blacklist*", nullptr, value_map_t::skip, "The client keeps a demo from changing your setup itself (Demos & boards).", "Stop all commands from being run by demo playback." },
	    { "sar_record_*", nullptr, value_map_t::skip, "The client records every attempt and names its demos itself.", "Start recording a demo at the tick specified." },
	    { "sar_demo_*", nullptr, value_map_t::skip, "The client records every attempt and names its demos itself.", "Demo recording options." },
	    { "sar_challenge_autostop", nullptr, value_map_t::skip, "The client records every attempt and names its demos itself.", "Stops demo recording at the end of a challenge mode run." },
	    { "sar_speedrun_*", nullptr, value_map_t::skip, "The client times runs by the speedrun rules itself (Timer & splits).", "The speedrun timer's options." },
	    { "sar_mtrigger_*", nullptr, value_map_t::skip, "The client times runs by the speedrun rules itself (Timer & splits).", "The speedrun timer's options." },
	    { "sar_cm_rightwarp", nullptr, value_map_t::skip, "Not needed: the client starts the chamber you pick.", "Fix CM wrongwarp." },
	    { "sar_hud_*", nullptr, value_map_t::skip, "The client's HUD is set up in the HUD editor.", "SAR's text HUD." },
	    { "sar_ihud*", nullptr, value_map_t::skip, "The client's HUD is set up in the HUD editor.", "SAR's input HUD." },
	    { "sar_portalgun_hud*", nullptr, value_map_t::skip, "The client's HUD is set up in the HUD editor.", "SAR's portal gun HUD." },
	    { "sar_crosshair*", nullptr, value_map_t::skip, "Set your own crosshair in HUD & crosshair > Crosshair.", "Set the crosshair mode." },
	    { "sar_quickhud*", nullptr, value_map_t::skip, "Set your own portal indicator in HUD & crosshair > Crosshair.", "Set the quickhud mode." },
	    { "sar_ghost_*", nullptr, value_map_t::skip, "Ghost servers are SAR's; the client races your own runs instead.", "SAR's ghost servers." },
	    { "sar_con_filter*", nullptr, value_map_t::skip, "The client's console has its own filter (General > Console).", "SAR's console filter." },
	    { "sar_toast_*", nullptr, value_map_t::skip, "Toasts are SAR's; the client shows its own notices.", "SAR's toasts." },
	    { "sar_loads_norender", nullptr, value_map_t::skip, "The client's loading screen covers every load itself.", "Temporarily set mat_norendering to 1 during loads." },
	    { "sar_disable_progress_bar_update", nullptr, value_map_t::skip, "The client's loading screen covers every load itself.", "Disables excessive usage of progress bar." },
	    { "sar_dpi_scale", nullptr, value_map_t::skip, "Viewsnaps are SAR's.", "Fraction to scale mouse DPI down by." },
	};

	// the row for a SAR cvar; null for one the table doesn't name.
	const sar_cvar_t* find_sar_cvar( const std::string& name ) noexcept;

	// a SAR value as its row takes it ("1", "0"); false when the value sets
	// nothing (a skip row, sar_autorecord -1).
	bool sar_cvar_value( const sar_cvar_t& row, const std::string& value, std::string& out );

	// ---- srconfigs ----------------------------------------------------------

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
		slowwalk_toggle,    // slowwalk_toggle [speed]
		slowwalk_hold,      // +slowwalk [speed]
		toggleduck,         // crouch on and off
		swapsplit,          // the other robot in Solo Co-op
		do_reset,           // restart the run
		chat,               // the chat box
		do_load,            // load a save, not in challenge mode
		saveload,           // saveload <name>: save and load at once
		cm_only,            // cm_only <command>: only in challenge mode
		non_cm_only,        // non_cm_only <command>
		cat_only,           // cat_only <category> <command>
		non_cat_only,       // non_cat_only <category> <command>
		unsupported,        // a word srconfigs has that the client can't do: m_note
	};

	struct srconfigs_alias_t {
		const char*      m_word;
		srconfigs_word_t m_kind;
		const char*      m_note;  // for unsupported: why
	};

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
	    { "do_reset", srconfigs_word_t::do_reset, nullptr },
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
	    { "viewsnap_next", srconfigs_word_t::unsupported, "Viewsnaps are SAR's." },
	    { "reset_sens", srconfigs_word_t::unsupported, "Viewsnaps are SAR's." },
	    { "auto", srconfigs_word_t::unsupported, "The client picks the category itself." },
	    { "run_chapter", srconfigs_word_t::unsupported, "Start chapter runs from the Fullgame screen." },
	    { "run_cur_chapter", srconfigs_word_t::unsupported, "Start chapter runs from the Fullgame screen." },
	    { "map_list", srconfigs_word_t::unsupported, "Pick maps from the Practice screen." },
	};

	// the srconfigs word, or null for one it doesn't have.
	const srconfigs_alias_t* find_srconfigs_alias( const std::string& word ) noexcept;

	// srconfigs' svars a player sets and their defaults (its README).
	inline constexpr const char* fullbright_amount_svar{ "fullbright_amount" };
	inline constexpr const char* solocoop_fullscreen_svar{ "solocoop_fullscreen" };

	// srconfigs' slow walk speed when none is given, and the client's row's
	// nearest whole number.
	inline constexpr double srconfigs_slow_walk{ 83.967 };
}
