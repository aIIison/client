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
	test_table_t memory_tests( ) noexcept;
	test_table_t engine_tests( ) noexcept;
	test_table_t core_tests( ) noexcept;
	test_table_t data_tests( ) noexcept;
	test_table_t config_tests( ) noexcept;
	test_table_t timer_tests( ) noexcept;
	test_table_t demos_tests( ) noexcept;
	test_table_t partner_clock_tests( ) noexcept;
	test_table_t partner_sync_tests( ) noexcept;
	test_table_t triggers_tests( ) noexcept;
	test_table_t restart_tests( ) noexcept;
	test_table_t practice_tests( ) noexcept;
	test_table_t ghost_tests( ) noexcept;
	test_table_t coop_tests( ) noexcept;
	test_table_t ui_tests( ) noexcept;
	test_table_t mods_tests( ) noexcept;
	test_table_t fixes_tests( ) noexcept;
	test_table_t leaderboard_tests( ) noexcept;
	test_table_t attempts_tests( ) noexcept;
	test_table_t run_mode_tests( ) noexcept;
	test_table_t fullgame_tests( ) noexcept;
	test_table_t cm_tests( ) noexcept;
	test_table_t menus_tests( ) noexcept;
	test_table_t demos_screen_tests( ) noexcept;
	test_table_t hud_tests( ) noexcept;
	test_table_t crosshair_tests( ) noexcept;
	test_table_t game_options_tests( ) noexcept;
	test_table_t boards_tests( ) noexcept;
	test_table_t frontend_tests( ) noexcept;
	test_table_t livesplit_tests( ) noexcept;
	test_table_t pause_tests( ) noexcept;
	test_table_t preflight_tests( ) noexcept;
	test_table_t loading_tests( ) noexcept;
	test_table_t coop_lobby_tests( ) noexcept;
	test_table_t console_tests( ) noexcept;
	test_table_t chat_tests( ) noexcept;
	test_table_t modpacks_tests( ) noexcept;
	test_table_t update_check_tests( ) noexcept;
	test_table_t settings_tests( ) noexcept;
	test_table_t custom_actions_tests( ) noexcept;
	test_table_t sar_import_tests( ) noexcept;
	test_table_t livesplit_import_tests( ) noexcept;
	test_table_t viewsnaps_tests( ) noexcept;
	test_table_t map_presses_tests( ) noexcept;
	test_table_t meetings_tests( ) noexcept;
	test_table_t run_demos_tests( ) noexcept;
	test_table_t speedrun_tests( ) noexcept;
	test_table_t fullgame_board_tests( ) noexcept;
	test_table_t demo_robot_track_tests( ) noexcept;
	test_table_t partner_links_tests( ) noexcept;
	test_table_t partner_body_tests( ) noexcept;
	test_table_t partner_relations_tests( ) noexcept;
	test_table_t partner_sim_tests( ) noexcept;
}
