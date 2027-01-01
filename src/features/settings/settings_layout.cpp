#include "settings_layout.h"

#include "hud/crosshair_styles.h"
#include "session_rows.h"

#include <cstring>
#include <iterator>
#include <string_view>
#include <unordered_map>

// which page and section each row shows on, and in what order.
namespace p2sr::settings {
	namespace {
		constexpr shown_as_t slider{ shown_as_t::slider };
		constexpr shown_as_t advanced{ shown_as_t::advanced };
		constexpr shown_as_t advanced_slider{ shown_as_t::advanced_slider };

		// -- Video --

		constexpr layout_row_t display_rows[]{
		    { "display_mode" },
		    { "resolution" },
		    { "mat_viewportscale", slider },
		    { "mat_vsync" },
		    { "mat_monitorgamma", slider },
		    { "p2sr_intensity", slider },
		    { "fullbright" },
		    { "fullbright_brightness", slider },
		};

		constexpr layout_row_t latency_rows[]{
		    { "fps_max" },
		    { "video_reflex" },
		    { "video_anti_lag" },
		    { "feature_low_latency" },
		    { "feature_frame_limiter" },
		};

		constexpr layout_row_t view_rows[]{
		    { "cl_fov", slider },
		    { "cl_viewmodelfov", slider },
		    { "feature_no_weapon_sway" },
		};

		constexpr layout_row_t quality_rows[]{
		    { "mat_antialias" },
		    { "mat_forceaniso" },
		    { "gpu_level" },
		    { "cpu_level" },
		    { "gpu_mem_level" },
		    { "mat_motion_blur_enabled" },
		    { "r_portal_use_pvs_optimization", advanced, "Portal visibility optimization" },
		    { "feature_no_viewmodel_shadow", advanced },
		    { "save_screenshot", advanced },
		};

		// -- Audio --

		constexpr layout_row_t volume_rows[]{
		    { "volume", slider },
		    { "snd_musicvolume", slider },
		    { "voice_scale", slider },
		    { "feature_dialogue_mute" },
		    { "snd_mute_losefocus" },
		};

		constexpr layout_row_t menu_sound_rows[]{
		    { "p2sr_menu_sounds" },
		    { "p2sr_menu_sounds_volume", slider },
		    { "startup_film_volume", slider },
		};

		// -- Keys & mouse --

		constexpr layout_row_t mouse_rows[]{
		    { "sensitivity" },
		    { "m_rawinput" },
		    { "m_pitch" },
		};

		constexpr layout_row_t movement_rows[]{
		    { "slow_walk_speed", slider },
		};

		// -- HUD & crosshair --

		constexpr layout_row_t hud_rows[]{
		    { "feature_hud" },
		    { "hud_scale", slider },
		    { "feature_stock_cm_timer", { }, "Game's challenge mode timer" },
		};

		constexpr layout_row_t crosshair_rows[]{
		    { "feature_crosshair", { }, "Custom crosshair" },
		    { "crosshair_style", { }, "Crosshair style", &crosshair::crosshair_shown },
		    { "crosshair_colour", { }, nullptr, &crosshair::crosshair_drawn },
		    { "crosshair_size", slider, nullptr, &crosshair::crosshair_has_arms },
		    { "crosshair_gap", slider, nullptr, &crosshair::crosshair_has_arms },
		    { "crosshair_line_thickness", slider, nullptr, &crosshair::crosshair_has_shape },
		    { "crosshair_outline", slider, nullptr, &crosshair::crosshair_drawn },
		    { "crosshair_resolution_scale", advanced, nullptr, &crosshair::any_shown },
		    { "crosshair_scaling", advanced, nullptr, &crosshair::any_drawn },
		    { "feature_crosshair_pixels", advanced_slider, "Crosshair size", &crosshair::crosshair_has_width },
		};

		constexpr layout_row_t indicator_rows[]{
		    { "feature_portal_indicator", { }, "Custom portal indicator" },
		    { "quickhud_style", { }, "Portal indicator style", &crosshair::indicator_shown },
		    { "quickhud_blue", { }, nullptr, &crosshair::indicator_has_shape },
		    { "quickhud_orange", { }, nullptr, &crosshair::indicator_has_shape },
		};

		// -- Full game --

		constexpr layout_row_t fullgame_timer_rows[]{
		    { "fullgame_chapter_splits", { }, "Autosplitter" },
		    { "feature_load_removal" },
		    { "fullgame_experimental", advanced },
		};

		// -- Coop --

		constexpr layout_row_t partner_rows[]{
		    { "coop_remote_view" },
		    { "feature_coop_link", { }, "Coop link" },
		    { "feature_keep_steam_logon", { }, "Keep partners when Steam logon fails" },
		};

		constexpr layout_row_t solo_coop_rows[]{
		    { "feature_ss_fullscreen_active", { }, "Solo Co-op: only your robot's view" },
		};

		constexpr layout_row_t chat_rows[]{
		    { "chat_line_seconds", slider },
		};

		// -- Session settings --

		// rows of tools and of a run that are chosen where they are used.

		constexpr layout_row_t savestate_rows[]{
		    { "instant_restart_lead", slider },
		    { "takeover_point" },
		    { "takeover_lead_in", slider },
		};

		constexpr layout_row_t slot_rows[]{
		    { "savestate_slot" },
		    { "bookmark_slot" },
		};

		constexpr layout_row_t guest_rows[]{
		    { "guest_bookmarks" },
		    { "guest_savestates" },
		};

		constexpr layout_row_t tool_rows[]{
		    { "feature_route_line" },
		    { "practice_timescale", slider },
		    { "feature_trigger_view" },
		    { "feature_karaoke_subtitles" },
		};

		constexpr layout_row_t trigger_view_rows[]{
		    { "trigger_view_every_trigger" },
		};

		constexpr layout_row_t recorded_partner_rows[]{
		    { "recorded_partner_robot" },
		    { "recorded_partner_timing" },
		};

		constexpr layout_row_t run_rows[]{
		    { "timer_compare" },
		    { "feature_pb_ghost" },
		    { "feature_auto_restart", { }, "Restart behind PB pace, auto-restart" },
		};

		constexpr layout_row_t run_margin_rows[]{
		    { "auto_restart_margin", { }, "Auto-restart margin, how far behind" },
		};

		constexpr layout_row_t session_view_rows[]{
		    { "feature_funnel_into_portals" },
		};

		constexpr layout_row_t coop_session_rows[]{
		    { "feature_load_delay" },
		};

		constexpr layout_row_t ehm_rows[]{
		    { "feature_prevent_ehm" },
		};

		constexpr layout_row_t ehm_slot_rows[]{
		    { "ehm_slot" },
		    { "ehm_serial" },
		};

		// -- the Full game screen --

		constexpr layout_row_t fullgame_run_rows[]{
		    { "fullgame_category" },
		    { "fullgame_start", { }, "Single player start" },
		    { "fullgame_chapter_betsrighter", { }, "Chapter runs start with betsrighter" },
		    { "fullgame_chapter_fly", { }, "Chapter 9 starts with crouch fly" },
		};

		// -- Viewsnaps --

		constexpr layout_row_t viewsnap_rows[]{
		    { "feature_viewsnaps" },
		    { "viewsnap_auto_arm", { }, "Arm at a challenge mode load" },
		    { "viewsnap_hint", { }, "Show the snap hint" },
		    { "viewsnaps_base_updates", { }, "Update the community viewsnap routes" },
		};

		constexpr layout_row_t viewsnap_mouse_rows[]{
		    { "viewsnap_auto_divider", { }, "Auto count divider" },
		    { "viewsnap_divider" },
		};

		constexpr layout_row_t angle_decay_rows[]{
		    { "feature_no_small_angle_decay" },
		    { "feature_no_minor_angle_decay" },
		};

		// -- Split triggers --

		constexpr layout_row_t splitting_rows[]{
		    { "feature_triggers" },
		    { "triggers_base_updates", { }, "Update the community trigger sets" },
		};

		// -- Demos & boards --

		constexpr layout_row_t demo_rows[]{
		    { "feature_auto_demos", { }, "Auto demos" },
		    { "demos_keep" },
		    { "demo_commands_block", advanced },
		    { "demo_commands_blocked", advanced },
		};

		constexpr layout_row_t board_rows[]{
		    { "feature_leaderboards" },
		    { "cm_finish_board_start", { }, "Leaderboard starting position" },
		    { "speedrun_name" },
		    { "leaderboard_old_fallback" },
		};

		constexpr layout_row_t submit_rows[]{
		    { "tool_board_account" },
		    { "board_submit" },
		};

		// -- Performance --

		constexpr layout_row_t performance_rows[]{
		    { "performance_fixes" },
		    { "performance_rendering" },
		    { "performance_loading" },
		    { "feature_raw_mouse_thread" },
		    { "feature_shadow_depth_fps", advanced, "Shadow depth refresh rate" },
		    { "feature_partner_view_fps", advanced },
		    { "feature_frame_queue_depth", advanced },
		    { "feature_xinput_throttle", advanced },
		};

		constexpr layout_row_t fix_rows[]{
		    { "feature_frametime_uncap" },
		    { "feature_no_focus_sleep", { }, "Don't sleep when unfocused" },
		};

		// -- Import --

		constexpr layout_row_t setup_rows[]{
		    { "tool_checklist" },
		    { "tool_sar_import", { }, "Import SAR setup" },
		};

		constexpr layout_row_t times_rows[]{
		    { "tool_board_import", { }, "Import my times" },
		    { "livesplit_import", { }, "Import LiveSplit splits" },
		};

		// -- General --

		constexpr layout_row_t menu_rows[]{
		    { "interface_scale" },
		    { "confirm_mode_switch", { }, "Confirm mode switches" },
		};

		constexpr layout_row_t console_rows[]{
		    { "console_height", slider },
		    { "console_notify_lines" },
		    { "console_notify_time", { }, "Seconds at the top left" },
		    { "console_hide_known" },
		    { "console_own_filters" },
		    { "console_details", advanced, "Show client details" },
		};

		constexpr layout_row_t disk_rows[]{
		    { "workshop_maps_gb" },
		    { "leaderboard_demo_cache_mb" },
		};

		constexpr layout_row_t update_rows[]{
		    { "update_check" },
		    { "update_install", { }, "Install updates automatically" },
		    { "update_prereleases", { }, "Include pre-releases" },
		};

		constexpr layout_row_t about_rows[]{
		    { "about_client" },
		    { "about_folder" },
		    { "about_licence" },
		};

		// -- the sections --

		template < std::size_t count >
		constexpr layout_section_t section( const char* id, std::size_t page, const char* label,
		                                    const layout_row_t ( &rows )[ count ], const char* folded = nullptr ) {
			return { id, page, label, folded, rows, count };
		}

		// one on a hidden page: where a player finds its rows, for the search.
		template < std::size_t count >
		constexpr layout_section_t elsewhere( const char* id, std::size_t page, const char* label,
		                                      const layout_row_t ( &rows )[ count ], const char* where ) {
			return { id, page, label, nullptr, rows, count, where };
		}

		constexpr const char* in_practice_session{ "In Session settings, from the pause menu in Practice mode" };
		constexpr const char* with_triggers_shown{
		    "In Session settings, from the pause menu in Practice mode, while Show triggers is on" };
		constexpr const char* in_hosted_practice{
		    "In Session settings, from the pause menu while you host Practice mode in coop" };
		constexpr const char* in_coop_session{ "In Session settings, from the pause menu in coop" };
		constexpr const char* in_session{ "In Session settings, from the pause menu" };
		constexpr const char* on_practice{ "On the Practice screen, and in Session settings from the pause menu" };
		constexpr const char* on_challenge{ "On the chamber's page in Challenge mode, and in Session settings" };

		// ids are what older code and settings.ini call a section; labels are what the player reads.
		constexpr layout_section_t sections[]{
		    section( "Display", video_page, "Display", display_rows ),
		    section( "Frame rate & latency", video_page, "Frame rate & latency", latency_rows ),
		    section( "View", video_page, "View", view_rows ),
		    section( "Quality", video_page, "Graphics quality", quality_rows,
		             "Portal visibility, shadows on the portal gun, screenshots with saves" ),

		    section( "Volume", audio_page, "Volume", volume_rows ),
		    section( "Menu sounds", audio_page, "Menus & startup", menu_sound_rows ),

		    section( "Mouse", controls_page, "Mouse", mouse_rows ),
		    section( "Movement", controls_page, "Movement", movement_rows ),

		    section( hud_section, hud_page, "HUD", hud_rows ),
		    section( "Crosshair", hud_page, "Crosshair", crosshair_rows, "Size and scaling" ),
		    section( indicator_section, hud_page, "Portal indicator", indicator_rows ),

		    section( "Full game timer", fullgame_page, "Timer", fullgame_timer_rows, "Experimental categories" ),

		    section( "Partner", coop_page, "Partner", partner_rows ),
		    section( "Solo Co-op", coop_page, "Solo Co-op", solo_coop_rows ),
		    section( "Chat", coop_page, "Chat", chat_rows ),

		    section( "Viewsnaps", viewsnaps_page, "Viewsnaps", viewsnap_rows ),
		    section( "Viewsnap mouse", viewsnaps_page, "Mouse", viewsnap_mouse_rows ),
		    section( "Angle decay", viewsnaps_page, "Angle decay", angle_decay_rows ),

		    section( "Splitting", triggers_page, "Splitting", splitting_rows ),

		    section( "Demos", demos_page, "Demos", demo_rows, "Commands in demos" ),
		    section( "Leaderboards", demos_page, "Boards", board_rows ),
		    section( "Submitting runs", demos_page, "Submitting runs", submit_rows ),

		    section( "Performance", performance_page, "Performance fixes", performance_rows,
		             "Shadow and partner view rate, render queue depth, controller probes" ),
		    section( "Game fixes", performance_page, "Game fixes", fix_rows ),

		    section( "Import setup", import_page, "Your setup", setup_rows ),
		    section( "Import times", import_page, "Your times", times_rows ),

		    section( "Menus", general_page, "Menus", menu_rows ),
		    section( "Console", general_page, "Console", console_rows, "Client details" ),
		    section( "Disk space", general_page, "Disk space", disk_rows ),
		    section( updates_section, general_page, "Updates", update_rows ),
		    section( "About", general_page, "About", about_rows ),

		    elsewhere( savestates_section, session_page, "Savestates and restarts", savestate_rows, on_practice ),
		    elsewhere( "Slots", session_page, "Savestates and restarts", slot_rows, in_practice_session ),
		    elsewhere( "Guests", session_page, "Savestates and restarts", guest_rows, in_hosted_practice ),
		    elsewhere( tools_section, session_page, "Tools", tool_rows, in_practice_session ),
		    elsewhere( "Trigger view", session_page, "Tools", trigger_view_rows, with_triggers_shown ),
		    elsewhere( recorded_partner_section, session_page, "Recorded partner", recorded_partner_rows, on_practice ),
		    elsewhere( run_section, session_page, "Run", run_rows, on_challenge ),
		    elsewhere( "Run margin", session_page, "Run", run_margin_rows, in_session ),
		    elsewhere( "Session view", session_page, "View", session_view_rows, in_session ),
		    elsewhere( coop_section, session_page, "Coop", coop_session_rows, in_coop_session ),
		    elsewhere( "EHM", session_page, "Entity handles (EHM)", ehm_rows, in_session ),
		    elsewhere( "EHM slot", session_page, "Entity handles (EHM)", ehm_slot_rows, in_practice_session ),

		    elsewhere( fullgame_run_section, fullgame_screen_page, "Your run", fullgame_run_rows,
		               "On the Full game screen" ),
		};

		// a row the layout doesn't name has its own section, "Other" for none.
		const char* own_section( const setting_info_t& info ) noexcept {
			return info.m_section && info.m_section[ 0 ] ? info.m_section : "Other";
		}
	}

	// -- finding --

	const layout_section_t* layout_sections( std::size_t& count ) noexcept {
		count = std::size( sections );
		return sections;
	}

	const layout_section_t* find_section( const char* id ) noexcept {
		for( const layout_section_t& section : sections ) {
			if( id && std::strcmp( section.m_id, id ) == 0 )
				return &section;
		}

		return nullptr;
	}

	namespace {
		struct row_place_t {
			const layout_row_t*     m_row;
			const layout_section_t* m_section;
		};

		using row_places_t = std::unordered_map< std::string_view, row_place_t >;

		// every row by its name: the list looks up hundreds of them whenever it is built.
		row_places_t every_row( ) {
			row_places_t places;

			for( const layout_section_t& section : sections ) {
				for( const layout_row_t& row : section )
					places.try_emplace( row.m_name, row_place_t{ &row, &section } );
			}

			return places;
		}
	}

	const layout_row_t* find_layout_row( const char* name, const layout_section_t** found ) noexcept {
		static const row_places_t places = every_row( );

		const auto place = places.find( name ? name : "" );
		if( place == places.end( ) )
			return nullptr;

		if( found )
			*found = place->second.m_section;

		return place->second.m_row;
	}

	std::size_t layout_page( const char* id ) noexcept {
		std::size_t page = 0;
		while( page < layout_page_count && ( !id || std::strcmp( id, layout_pages[ page ].m_id ) != 0 ) )
			++page;

		return page;
	}

	// -- where a row is --

	const char* shown_section( const setting_info_t& info ) noexcept {
		const layout_section_t* section{ };
		if( find_layout_row( info.m_name, &section ) )
			return section->m_id;

		// a row of the panel's alone.
		const session_row_t* row = find_session_row( info.m_name );
		return row ? row->m_section : own_section( info );
	}

	const char* section_label( const char* id ) noexcept {
		if( const layout_section_t* section = find_section( id ) )
			return section->m_label;

		return id ? id : "";
	}

	std::size_t section_page( const char* id ) noexcept {
		const layout_section_t* section = find_section( id );
		return section ? section->m_page : general_page;
	}

	std::size_t shown_page( const setting_info_t& info ) noexcept {
		// a row of the panel's alone.
		if( !find_layout_row( info.m_name ) && find_session_row( info.m_name ) )
			return session_page;

		return section_page( shown_section( info ) );
	}

	bool off_settings( const setting_info_t& info ) noexcept {
		return layout_pages[ shown_page( info ) ].m_hidden;
	}

	bool file_place( void*, const setting_info_t& info, setting_file_place_t& place ) noexcept {
		if( !info.m_owner || std::strcmp( info.m_owner, "client" ) != 0 )
			return false;

		const std::size_t page    = shown_page( info );
		const char*       section = shown_section( info );

		// a section the layout doesn't name comes after its page's others.
		std::size_t rank = 0;
		while( rank < std::size( sections ) && std::strcmp( sections[ rank ].m_id, section ) != 0 )
			++rank;

		const std::size_t order = page << 16 | rank;
		place                   = { layout_pages[ page ].m_id, section_label( section ), static_cast< std::uint32_t >( order ) };

		return true;
	}
}
