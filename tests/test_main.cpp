#include "tests.h"
#include "ui_backend.h"

#include <cstdio>
#include <cstring>

namespace p2sr::tests {
	namespace {
		// every area is registered here once; areas add tests in their own file.
		constexpr test_table_t ( *areas[] )( ) noexcept {
		    os_tests,
		    restart_cover_tests,
		    taskbar_tests,
		    memory_tests,
		    typed_hooks_tests,
		    engine_tests,
		    steam_call_tests,
		    mixer_mute_tests,
		    bridge_tests,
		    coop_bridge_tests,
		    player_fade_tests,
		    game_config_tests,
		    held_values_tests,
		    world_draw_tests,
		    entity_fields_tests,
		    finished_courses_tests,
		    core_tests,
		    client_tests,
		    boot_tests,
		    data_tests,
		    store_runs_tests,
		    config_tests,
		    timer_tests,
		    timer_comparison_tests,
		    timer_watch_tests,
		    demos_tests,
		    demo_partner_tests,
		    demo_recording_tests,
		    demo_folder_tests,
		    watched_runs_tests,
		    demo_start_tests,
		    stamp_reading_tests,
		    demo_stamps_tests,
		    partner_clock_tests,
		    partner_gates_tests,
		    partner_outcomes_tests,
		    partner_presses_tests,
		    partner_flights_tests,
		    partner_ties_tests,
		    partner_sync_tests,
		    partner_recovery_tests,
		    partner_own_fall_tests,
		    partner_player_uses_tests,
		    partner_given_objects_tests,
		    partner_lost_cube_tests,
		    partner_way_tests,
		    partner_walk_tests,
		    triggers_tests,
		    trigger_base_tests,
		    trigger_editor_tests,
		    trigger_tools_tests,
		    restart_tests,
		    instant_restart_tests,
		    practice_tests,
		    practice_saves_tests,
		    button_stick_tests,
		    practice_screen_tests,
		    partner_logic_tests,
		    recorded_partner_tests,
		    partner_drive_tests,
		    ghost_tests,
		    route_line_tests,
		    run_points_tests,
		    subtitle_tests,
		    takeover_tests,
		    coop_tests,
		    coop_fullgame_tests,
		    coop_swap_tests,
		    coop_link_tests,
		    coop_savestates_tests,
		    ui_tests,
		    ui_images_tests,
		    ui_input_tests,
		    ui_focus_tests,
		    hud_fit_tests,
		    fold_motion_tests,
		    hud_updates_tests,
		    settings_screen_tests,
		    settings_search_tests,
		    settings_favourites_tests,
		    settings_pages_tests,
		    colour_picker_tests,
		    menu_screen_tests,
		    runner_checklist_tests,
		    player_card_tests,
		    startup_film_tests,
		    display_tests,
		    mods_tests,
		    mod_ids_tests,
		    mods_screen_tests,
		    fixes_tests,
		    frame_limiter_tests,
		    latency_tests,
		    fps_fixes_tests,
		    visual_fixes_tests,
		    raw_mouse_tests,
		    server_fixes_tests,
		    coop_fixes_tests,
		    leaderboard_tests,
		    leaderboard_request_tests,
		    attempts_tests,
		    run_mode_tests,
		    run_rules_tests,
		    fullgame_tests,
		    fullgame_categories_tests,
		    fullgame_maps_tests,
		    cm_tests,
		    cm_finish_tests,
		    cm_finish_board_tests,
		    workshop_tests,
		    workshop_about_tests,
		    menus_tests,
		    fullgame_runs_tests,
		    demos_screen_tests,
		    workshop_delete_tests,
		    workshop_download_tests,
		    workshop_page_tests,
		    workshop_pictures_tests,
		    workshop_steam_tests,
		    hud_tests,
		    hud_layout_tests,
		    hud_editor_tests,
		    hud_editor_tools_tests,
		    hud_splits_tests,
		    hud_options_tests,
		    hud_readout_tests,
		    hud_perf_tests,
		    hud_share_tests,
		    crosshair_tests,
		    crosshair_pictures_tests,
		    game_options_tests,
		    game_options_settings_tests,
		    key_bindings_tests,
		    key_map_tests,
		    key_map_screen_tests,
		    cvar_rows_tests,
		    boards_tests,
		    board_submit_tests,
		    board_compare_tests,
		    board_request_tests,
		    board_picked_run_tests,
		    playback_tests,
		    cm_board_tests,
		    board_import_tests,
		    demo_rules_tests,
		    frontend_tests,
		    livesplit_tests,
		    pause_tests,
		    pause_hub_tests,
		    preflight_tests,
		    loading_tests,
		    coop_lobby_tests,
		    lobby_workshop_tests,
		    coop_reset_tests,
		    console_tests,
		    chat_tests,
		    modpacks_tests,
		    modpacks_unread_tests,
		    folders_tests,
		    modpacks_run_tests,
		    update_check_tests,
		    update_staging_tests,
		    settings_tests,
		    settings_row_menu_tests,
		    settings_session_tests,
		    custom_actions_tests,
		    sar_import_tests,
		    sar_import_review_tests,
		    livesplit_import_tests,
		    viewsnaps_tests,
		    viewsnaps_routes_tests,
		    viewsnaps_files_tests,
		    viewsnaps_base_tests,
		    viewsnaps_arm_tests,
		    map_presses_tests,
		    run_demo_data_tests,
		    run_demos_tests,
		    partner_screen_tests,
		    partner_session_tests,
		    full_run_tests,
		    partner_sets_tests,
		    partner_segments_tests,
		    speedrun_tests,
		    fullgame_board_tests,
		    demo_robot_track_tests,
		    partner_links_tests,
		    partner_body_tests,
		    partner_takeoff_tests,
		    partner_aside_tests,
		    partner_relations_tests,
		    partner_play_tests,
		};

		// one of several equal shares of the tests, so programs side by side run them all.
		struct share_t {
			unsigned m_number{ 1 };
			unsigned m_of{ 1 };
		};

		// runs every test of the share with the wanted text in its name ("" for all) and prints its result. true when all
		// passed.
		bool run_all( const char* wanted, share_t share ) {
			bool     passed = true;
			unsigned place{ };

			for( const auto area : areas ) {
				const test_table_t table = area( );
				for( std::size_t i = 0; i < table.m_count; ++i ) {
					const test_t& test = table.m_tests[ i ];
					if( !std::strstr( test.m_name, wanted ) || place++ % share.m_of != share.m_number - 1 )
						continue;

					const bool holds = test.m_run( );
					std::printf( "%s=%s ", test.m_name, holds ? "ok" : "FAIL" );

					// a crash in the next one loses nothing.
					std::fflush( stdout );
					passed = passed && holds;

					// all tests share the UI's queue of commands: what this one left would fill it up for the others.
					UiBackend::instance( ).drop_commands( );
				}
			}

			std::printf( "\n" );

			return passed;
		}
	}
}

// p2sr_tests [text]: only the tests with that text in their name. p2sr_tests 2/4: the second quarter of them all.
int main( int count, char** arguments ) {
	const char*          wanted = count > 1 ? arguments[ 1 ] : "";
	p2sr::tests::share_t share;

	const bool shared = std::sscanf( wanted, "%u/%u", &share.m_number, &share.m_of ) == 2;
	if( shared && ( share.m_number == 0 || share.m_number > share.m_of ) ) {
		std::printf( "there is no share %s\n", wanted );
		return 1;
	}

	return p2sr::tests::run_all( shared ? "" : wanted, share ) ? 0 : 1;
}
