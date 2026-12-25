#pragma once

#include <cstddef>

namespace p2sr::tests {
	// one named check; it returns false on failure and never throws.
	struct test_t {
		const char* m_name;
		bool ( *m_run )( );
	};

	// every area owns one table, defined in its own tests/test_<area>.cpp, so
	// adding a test never touches another area's file.
	struct test_table_t {
		const test_t* m_tests;
		std::size_t   m_count;
	};

	template < std::size_t count >
	constexpr test_table_t make_table( const test_t ( &tests )[ count ] ) noexcept {
		return { tests, count };
	}

	test_table_t os_tests( ) noexcept;
	test_table_t restart_cover_tests( ) noexcept;
	test_table_t memory_tests( ) noexcept;
	test_table_t typed_hooks_tests( ) noexcept;
	test_table_t engine_tests( ) noexcept;
	test_table_t mixer_mute_tests( ) noexcept;
	test_table_t bridge_tests( ) noexcept;
	test_table_t coop_bridge_tests( ) noexcept;
	test_table_t game_config_tests( ) noexcept;
	test_table_t held_values_tests( ) noexcept;
	test_table_t world_draw_tests( ) noexcept;
	test_table_t entity_fields_tests( ) noexcept;
	test_table_t core_tests( ) noexcept;
	test_table_t client_tests( ) noexcept;
	test_table_t boot_tests( ) noexcept;
	test_table_t data_tests( ) noexcept;
	test_table_t config_tests( ) noexcept;
	test_table_t timer_tests( ) noexcept;
	test_table_t timer_comparison_tests( ) noexcept;
	test_table_t timer_watch_tests( ) noexcept;
	test_table_t demos_tests( ) noexcept;
	test_table_t demo_partner_tests( ) noexcept;
	test_table_t demo_recording_tests( ) noexcept;
	test_table_t watched_runs_tests( ) noexcept;
	test_table_t demo_start_tests( ) noexcept;
	test_table_t stamp_reading_tests( ) noexcept;
	test_table_t demo_stamps_tests( ) noexcept;
	test_table_t partner_clock_tests( ) noexcept;
	test_table_t partner_gates_tests( ) noexcept;
	test_table_t partner_outcomes_tests( ) noexcept;
	test_table_t partner_presses_tests( ) noexcept;
	test_table_t partner_flights_tests( ) noexcept;
	test_table_t partner_ties_tests( ) noexcept;
	test_table_t partner_sync_tests( ) noexcept;
	test_table_t triggers_tests( ) noexcept;
	test_table_t trigger_base_tests( ) noexcept;
	test_table_t trigger_editor_tests( ) noexcept;
	test_table_t trigger_tools_tests( ) noexcept;
	test_table_t restart_tests( ) noexcept;
	test_table_t instant_restart_tests( ) noexcept;
	test_table_t practice_tests( ) noexcept;
	test_table_t practice_saves_tests( ) noexcept;
	test_table_t partner_logic_tests( ) noexcept;
	test_table_t recorded_partner_tests( ) noexcept;
	test_table_t partner_drive_tests( ) noexcept;
	test_table_t ghost_tests( ) noexcept;
	test_table_t route_line_tests( ) noexcept;
	test_table_t run_points_tests( ) noexcept;
	test_table_t takeover_tests( ) noexcept;
	test_table_t coop_tests( ) noexcept;
	test_table_t coop_fullgame_tests( ) noexcept;
	test_table_t coop_swap_tests( ) noexcept;
	test_table_t coop_link_tests( ) noexcept;
	test_table_t coop_savestates_tests( ) noexcept;
	test_table_t ui_tests( ) noexcept;
	test_table_t ui_images_tests( ) noexcept;
	test_table_t ui_input_tests( ) noexcept;
	test_table_t ui_focus_tests( ) noexcept;
	test_table_t hud_fit_tests( ) noexcept;
	test_table_t fold_motion_tests( ) noexcept;
	test_table_t hud_updates_tests( ) noexcept;
	test_table_t settings_screen_tests( ) noexcept;
	test_table_t settings_search_tests( ) noexcept;
	test_table_t settings_pages_tests( ) noexcept;
	test_table_t colour_picker_tests( ) noexcept;
	test_table_t menu_screen_tests( ) noexcept;
	test_table_t player_card_tests( ) noexcept;
	test_table_t display_tests( ) noexcept;
	test_table_t mods_tests( ) noexcept;
	test_table_t mod_ids_tests( ) noexcept;
	test_table_t mods_screen_tests( ) noexcept;
	test_table_t fixes_tests( ) noexcept;
	test_table_t frame_limiter_tests( ) noexcept;
	test_table_t latency_tests( ) noexcept;
	test_table_t fps_fixes_tests( ) noexcept;
	test_table_t visual_fixes_tests( ) noexcept;
	test_table_t raw_mouse_tests( ) noexcept;
	test_table_t server_fixes_tests( ) noexcept;
	test_table_t coop_fixes_tests( ) noexcept;
	test_table_t leaderboard_tests( ) noexcept;
	test_table_t leaderboard_request_tests( ) noexcept;
	test_table_t attempts_tests( ) noexcept;
	test_table_t run_mode_tests( ) noexcept;
	test_table_t run_rules_tests( ) noexcept;
	test_table_t fullgame_tests( ) noexcept;
	test_table_t fullgame_categories_tests( ) noexcept;
	test_table_t fullgame_maps_tests( ) noexcept;
	test_table_t cm_tests( ) noexcept;
	test_table_t cm_finish_tests( ) noexcept;
	test_table_t cm_finish_board_tests( ) noexcept;
	test_table_t workshop_tests( ) noexcept;
	test_table_t menus_tests( ) noexcept;
	test_table_t demos_screen_tests( ) noexcept;
	test_table_t hud_tests( ) noexcept;
	test_table_t hud_layout_tests( ) noexcept;
	test_table_t hud_editor_tests( ) noexcept;
	test_table_t hud_editor_tools_tests( ) noexcept;
	test_table_t hud_splits_tests( ) noexcept;
	test_table_t hud_options_tests( ) noexcept;
	test_table_t hud_readout_tests( ) noexcept;
	test_table_t hud_perf_tests( ) noexcept;
	test_table_t hud_share_tests( ) noexcept;
	test_table_t crosshair_tests( ) noexcept;
	test_table_t crosshair_pictures_tests( ) noexcept;
	test_table_t game_options_tests( ) noexcept;
	test_table_t game_options_settings_tests( ) noexcept;
	test_table_t key_bindings_tests( ) noexcept;
	test_table_t key_map_tests( ) noexcept;
	test_table_t key_map_screen_tests( ) noexcept;
	test_table_t cvar_rows_tests( ) noexcept;
	test_table_t boards_tests( ) noexcept;
	test_table_t board_compare_tests( ) noexcept;
	test_table_t board_request_tests( ) noexcept;
	test_table_t board_picked_run_tests( ) noexcept;
	test_table_t playback_tests( ) noexcept;
	test_table_t cm_board_tests( ) noexcept;
	test_table_t board_import_tests( ) noexcept;
	test_table_t demo_rules_tests( ) noexcept;
	test_table_t frontend_tests( ) noexcept;
	test_table_t livesplit_tests( ) noexcept;
	test_table_t pause_tests( ) noexcept;
	test_table_t preflight_tests( ) noexcept;
	test_table_t loading_tests( ) noexcept;
	test_table_t coop_lobby_tests( ) noexcept;
	test_table_t coop_reset_tests( ) noexcept;
	test_table_t console_tests( ) noexcept;
	test_table_t chat_tests( ) noexcept;
	test_table_t modpacks_tests( ) noexcept;
	test_table_t modpacks_unread_tests( ) noexcept;
	test_table_t folders_tests( ) noexcept;
	test_table_t modpacks_run_tests( ) noexcept;
	test_table_t update_check_tests( ) noexcept;
	test_table_t update_staging_tests( ) noexcept;
	test_table_t settings_tests( ) noexcept;
	test_table_t settings_row_menu_tests( ) noexcept;
	test_table_t settings_session_tests( ) noexcept;
	test_table_t custom_actions_tests( ) noexcept;
	test_table_t sar_import_tests( ) noexcept;
	test_table_t livesplit_import_tests( ) noexcept;
	test_table_t viewsnaps_tests( ) noexcept;
	test_table_t viewsnaps_routes_tests( ) noexcept;
	test_table_t viewsnaps_files_tests( ) noexcept;
	test_table_t viewsnaps_base_tests( ) noexcept;
	test_table_t viewsnaps_arm_tests( ) noexcept;
	test_table_t map_presses_tests( ) noexcept;
	test_table_t run_demos_tests( ) noexcept;
	test_table_t speedrun_tests( ) noexcept;
	test_table_t fullgame_board_tests( ) noexcept;
	test_table_t demo_robot_track_tests( ) noexcept;
	test_table_t partner_links_tests( ) noexcept;
	test_table_t partner_body_tests( ) noexcept;
	test_table_t partner_takeoff_tests( ) noexcept;
	test_table_t partner_aside_tests( ) noexcept;
	test_table_t partner_relations_tests( ) noexcept;
	test_table_t partner_play_tests( ) noexcept;
}
