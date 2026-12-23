#include "tests.h"

#include <cstdio>

namespace p2sr::tests {
	namespace {
		// every area is registered here once; areas add tests in their own file.
		constexpr test_table_t ( *areas[] )( ) noexcept {
		    os_tests,
		    memory_tests,
		    engine_tests,
		    core_tests,
		    data_tests,
		    config_tests,
		    timer_tests,
		    demos_tests,
		    partner_clock_tests,
		    partner_sync_tests,
		    triggers_tests,
		    restart_tests,
		    practice_tests,
		    ghost_tests,
		    coop_tests,
		    ui_tests,
		    mods_tests,
		    fixes_tests,
		    leaderboard_tests,
		    attempts_tests,
		    run_mode_tests,
		    fullgame_tests,
		    cm_tests,
		    menus_tests,
		    demos_screen_tests,
		    hud_tests,
		    crosshair_tests,
		    game_options_tests,
		    boards_tests,
		    frontend_tests,
		    livesplit_tests,
		    pause_tests,
		    preflight_tests,
		    loading_tests,
		    coop_lobby_tests,
		    console_tests,
		    chat_tests,
		    modpacks_tests,
		    update_check_tests,
		    settings_tests,
		    custom_actions_tests,
		    sar_import_tests,
		    livesplit_import_tests,
		    viewsnaps_tests,
		    map_presses_tests,
		    run_demos_tests,
		    speedrun_tests,
		    fullgame_board_tests,
		    demo_robot_track_tests,
		    partner_links_tests,
		    partner_body_tests,
		    partner_aside_tests,
		    partner_relations_tests,
		};

		// runs every test, prints its result, and says whether all passed.
		bool run_all( ) {
			bool passed = true;

			for( const auto area : areas ) {
				const test_table_t table = area( );
				for( std::size_t i = 0; i < table.m_count; ++i ) {
					const test_t& test = table.m_tests[ i ];
					const bool    ok   = test.m_run( );
					std::printf( "%s=%s ", test.m_name, ok ? "ok" : "FAIL" );
					passed = passed && ok;
				}
			}

			std::printf( "\n" );

			return passed;
		}
	}
}

int main( ) {
	return p2sr::tests::run_all( ) ? 0 : 1;
}
