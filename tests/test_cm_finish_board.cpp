#include "boards/boards.h"
#include "challenge_mode/cm_finish_board.h"
#include "challenge_mode/cm_finish_screen.h"
#include "challenge_mode/cm_model.h"
#include "cm_test_support.h"
#include "elements/dropdown.h"
#include "elements/row_window.h"
#include "fake_game/fake_friends.h"
#include "fake_game/fake_pause.h"
#include "private_member.h"
#include "run/restart.h"
#include "run/timer.h"
#include "screen_input.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		// the chapter shown and the list of them.
		std::int32_t cm::CmFinishScreen::* g_chapter{ };
		Dropdown cm::CmFinishScreen::* g_chapter_list{ };

		// where the cursor is on the board, the chapters and the chambers.
		bool on_place( std::int32_t place ) {
			return at_finish( "board_cursor" ) == std::to_string( place );
		}

		bool on_chamber( std::int32_t index ) {
			return at_finish( "cursor" ) == std::to_string( index );
		}

		bool test_cm_finish_board( ) {
			// the sparkline: oldest first, the newest PB marked, the fastest the shortest.
			const cm::pb_record_t records[]{
			    { 1400, 300, true, false }, { 1450, 200, true, false }, { 1500, 100, true, false } };
			cm::finish_bar_t  bars[ cm::max_pb_bars ];
			const std::size_t bar_count = cm::build_pb_bars( records, 3, bars, cm::max_pb_bars );
			const bool        spark     = bar_count == 3 && bars[ 0 ].m_height > bars[ 1 ].m_height &&
			                   bars[ 1 ].m_height > bars[ 2 ].m_height && bars[ 2 ].m_pb && !bars[ 0 ].m_pb;

			return spark;
		}

		leaderboard::board_entry_t finish_entry( const char* id, std::int32_t score, std::int32_t rank ) {
			leaderboard::board_entry_t entry{ };
			entry.m_rank         = rank;
			entry.m_score        = score;
			entry.m_runner_count = 1;
			copy_text( entry.m_runners[ 0 ].m_profile, id );
			copy_text( entry.m_runners[ 0 ].m_name, "Same name" );
			entry.m_runners[ 0 ].m_demo_id = 500 + rank;

			return entry;
		}

		bool test_cm_finish_friends( ) {
			std::vector< leaderboard::board_entry_t > entries;

			for( int i = 1; i <= 20; ++i )
				entries.push_back( finish_entry( std::to_string( i ).c_str( ), 1000 + 100 * i, i ) );

			// the local PB replaces the slower board PB. ties share a friend rank.
			const std::vector< std::uint64_t > ids{ 11, 12, 13, 14, 15, 16, 17, 18, 19 };
			cm::finish_list_t                  list;
			const auto&                        rows = list.m_places;
			cm::build_finish_list( list, entries, "20", ids, 1320, true );

			if( rows.size( ) != 10 || list.m_global_rank != 12 || rows[ 0 ].m_profile != 11 || list.m_own != 1 ||
			    rows[ 1 ].m_entry >= 0 || rows[ 1 ].m_ticks != 1320 || rows[ 2 ].m_rank != 2 || rows[ 3 ].m_rank != 4 ||
			    !list.m_has_friends )
				return false;

			cm::build_finish_list( list, entries, "20", ids, no_time, false );

			if( rows.size( ) != 20 || rows[ 0 ].m_friend || !rows[ 18 ].m_friend || list.m_own != 19 ||
			    cm::finish_row( rows.back( ), entries, no_time ).m_demo != 520 || rows.back( ).m_rank != 20 )
				return false;

			// a runner who is not a friend still has a Steam id for their picture, and no friend mark.
			const auto stranger = cm::finish_row( rows[ 0 ], entries, no_time );
			if( stranger.m_profile != 1 || stranger.m_friend )
				return false;

			// both partners qualify, but a team appears once, with the friend's demo when there is one.
			entries             = { finish_entry( "11", 1200, 1 ) };
			auto& team          = entries.front( );
			team.m_runner_count = 2;
			copy_text( team.m_runners[ 1 ].m_profile, "12" );
			copy_text( team.m_runners[ 1 ].m_name, "Partner" );
			cm::build_finish_list( list, entries, "", { 12 }, no_time, true );

			if( rows.size( ) != 1 || rows[ 0 ].m_profile != 12 ||
			    cm::finish_row( rows[ 0 ], entries, no_time ).m_demo != 501 )
				return false;

			team.m_runners[ 1 ].m_demo_id = 888;
			cm::build_finish_list( list, entries, "", ids, no_time, true );

			if( rows.size( ) != 1 )
				return false;

			const auto pair = cm::finish_row( rows[ 0 ], entries, no_time );
			if( !pair.m_coop || pair.m_demo != 501 || pair.m_runner_demo[ 0 ] != 501 ||
			    pair.m_runner_demo[ 1 ] != 888 || !pair.m_has_runner_demo[ 0 ] || !pair.m_has_runner_demo[ 1 ] ||
			    !text_is( pair.m_runners[ 1 ], "Partner" ) )
				return false;

			cm::build_finish_list( list, entries, "12", ids, no_time, true );

			if( rows.size( ) != 1 || list.m_has_friends || !rows[ 0 ].m_you ||
			    cm::finish_row( rows[ 0 ], entries, no_time ).m_demo != 888 )
				return false;

			cm::build_finish_list( list, { finish_entry( "11bad", 1300, 1 ) }, "", ids, no_time, true );
			return rows.empty( ) && !list.m_has_friends;
		}

		// where a place of the board is bound.
		std::size_t finish_slot( std::int32_t place ) {
			return row_window_slot( place, static_cast< std::int32_t >( cm::max_finish_board_rows ) );
		}

		// one run on the map's board, of the runner with that id.
		void set_finish_board( boards::Boards& boards, const char* map, const char* id ) {
			boards.set_board( map, { finish_entry( id, 2300, 1 ) }, board_status_t::ok,
			                  leaderboard::source_t::new_boards, 0 );
		}

		// the first places on the board that are bound, and how many.
		const cm::finish_board_row_t* rows_of( const cm_rig_t& rig ) {
			return ( rig.m_finish.*g_board_rows ).data( );
		}

		std::size_t count_of( const cm_rig_t& rig ) {
			return rig.m_finish.*g_board_count;
		}

		// the board opens at the chosen place; WR and the friends filter move and keep it.
		bool finish_board_starts_where_chosen( cm_rig_t& rig, const cm::finish_view_t& view ) {
			cm::CmFinishScreen& screen = rig.m_finish;

			if( !screen.open( view, true ) || at_finish( "board_tab" ) != "0" || at_finish( "friends_only" ) != "0" ||
			    !on_place( 1 ) || count_of( rig ) != 2 || rows_of( rig )[ 0 ].m_profile != 11 ||
			    rows_of( rig )[ 1 ].m_ticks != 1464 )
				return false;

			const auto setting = rig.m_config.find( cm::board_start_setting( ).m_name );
			if( !rig.m_config.set_text( setting, "wr" ) || !screen.open( view, true ) || !on_place( 0 ) )
				return false;

			screen.jump_board( false );

			if( !on_place( 1 ) || !rig.m_config.set_text( setting, "friends" ) || !screen.open( view, true ) ||
			    at_finish( "friends_only" ) != "1" )
				return false;

			screen.jump_board( true );

			if( at_finish( "friends_only" ) != "0" || !on_place( 0 ) || !text_is( rig.m_config.text( setting ), "friends" ) )
				return false;

			screen.toggle_friends( );
			screen.pick_level( 3 );

			return on_place( 0 ) && count_of( rig ) == 1 && rows_of( rig )[ 0 ].m_profile == 12;
		}

		// a level pick and a newer answer show on the board, and Tab swaps it with the run's splits.
		bool finish_board_follows_levels( cm_rig_t& rig ) {
			cm::CmFinishScreen& screen = rig.m_finish;
			set_finish_board( rig.m_boards, "sp_a1_intro4", "11" );
			rig.enter( "sp_a1_intro3" );
			rig.m_client.frame( );

			if( !on_chamber( 3 ) || rows_of( rig )[ 0 ].m_profile != 11 )
				return false;

			screen.key( ui_key::tab );

			if( at_finish( "board_tab" ) != "1" || count_of( rig ) != 0 || at_finish( "name" ) != "Portal Gun" ||
			    screen.view( ).m_ticks != 1320 )
				return false;

			screen.key( ui_key::tab );

			return at_finish( "board_tab" ) == "0" && at_finish( "friends_only" ) == "1" && count_of( rig ) == 1 &&
			       !rows_of( rig )[ 0 ].m_run;
		}

		// a chamber with no PB or matching friends still opens the whole board from WR.
		bool finish_board_without_friends( cm_rig_t& rig ) {
			set_finish_board( rig.m_boards, "sp_a1_intro5", "77" );
			rig.m_finish.pick_level( 4 );

			if( count_of( rig ) != 0 )
				return false;

			rig.m_finish.jump_board( true );

			return at_finish( "friends_only" ) == "0" && count_of( rig ) == 1;
		}

		bool test_cm_finish_tabs( ) {
			cm_rig_t rig;
			if( !rig.fill( ) || !rig.install( ) )
				return false;

			rig.turn_boards_on( 10 );
			set_finish_board( rig.m_boards, "sp_a1_intro3", "11" );
			set_finish_board( rig.m_boards, "sp_a1_intro4", "12" );
			std::optional< FakeFriends > steam;
			steam.emplace( std::vector< std::uint64_t >{ 12, 11 } );

			cm::finish_input_t input{ };
			input.m_map         = "sp_a1_intro3";
			input.m_ticks       = 1320;
			input.m_previous_pb = 1464;
			cm::finish_view_t view{ };
			cm::build_finish( input, view );

			if( !finish_board_starts_where_chosen( rig, view ) || !finish_board_follows_levels( rig ) ||
			    !finish_board_without_friends( rig ) )
				return false;

			rig.m_finish.close( );
			const bool again = rig.m_finish.open( view, true ) && at_finish( "friends_only" ) == "1" && on_place( 1 );

			// without Steam there are no friends to show alone.
			steam.reset( );
			const bool without = rig.m_finish.open( view, true ) && at_finish( "friends_only" ) == "0";

			return again && without;
		}

		// the footer of the splits names the WR while it stands in for the chamber's picked run, and the picked run
		// as soon as there is one.
		bool test_cm_finish_stand_in( ) {
			cm_rig_t rig;
			if( !rig.install( ) )
				return false;

			rig.turn_boards_on( );
			rig.set_board( "sp_a1_intro3", { finish_entry( "11", 2300, 1 ), finish_entry( "12", 2400, 2 ) } );

			cm::finish_input_t input{ };
			input.m_map   = "sp_a1_intro3";
			input.m_ticks = 1320;
			cm::finish_view_t view{ };
			cm::build_finish( input, view );

			const bool opened = rig.m_finish.open( view, true );
			rig.m_finish.choose_comparison( static_cast< std::int32_t >( timer::comparison_t::board_run ) );
			const bool record = at_finish( "gap_label" ) == "Gap to WR";

			// the second place is picked.
			const bool picked = rig.m_boards.compare( "sp_a1_intro3", 1 );
			rig.enter( "sp_a1_intro3" );
			rig.m_client.frame( );
			const bool named = at_finish( "gap_label" ) == "Gap to Board run";

			return opened && record && picked && named;
		}

		// Doors' board: four runs of two players, the orange one with a demo.
		void set_doors_board( cm_rig_t& rig ) {
			std::vector< leaderboard::board_entry_t > entries;

			for( int rank = 1; rank <= 4; ++rank ) {
				leaderboard::board_entry_t entry = finish_entry( std::to_string( rank ).c_str( ), 1000 + rank * 10,
				                                                 rank );
				entry.m_runner_count             = 2;
				entry.m_roles                    = true;
				copy_text( entry.m_runners[ 1 ].m_profile, ( "9" + std::to_string( rank ) ).c_str( ) );
				copy_text( entry.m_runners[ 1 ].m_name, "Partner" );
				entry.m_runners[ 1 ].m_demo_id = 600 + rank;
				entries.push_back( entry );
			}

			rig.set_board( "mp_coop_doors", entries );
		}

		// a coop board on the finish screen: each player's own demo shows.
		bool test_cm_finish_coop_players( ) {
			cm_rig_t rig;
			if( !rig.fill( ) || !rig.install( ) )
				return false;

			rig.turn_boards_on( );
			set_doors_board( rig );

			// the store's own PB on Doors is the board's first place, so the board's runs are one place lower; the run
			// itself is no PB.
			cm::finish_input_t input{ };
			input.m_map   = "mp_coop_doors";
			input.m_ticks = 9000;
			input.m_saved = true;
			cm::finish_view_t view{ };
			cm::build_finish( input, view );

			rig.m_finish.open( view, true );
			rig.m_finish.jump_board( true );
			const auto& first = rows_of( rig )[ finish_slot( 1 ) ];

			return at_finish( "board_total" ) == "5" && first.m_coop && first.m_entry == 0 &&
			       first.m_runner_demo[ 0 ] == 501 && first.m_runner_demo[ 1 ] == 601;
		}

		// the chapter's chambers with the one just run, and Enter loading another or restarting it.
		bool columns_pick_a_chamber( cm_rig_t& rig, const cm::finish_view_t& view ) {
			cm::CmFinishScreen& screen = rig.m_finish;
			const auto&         levels = screen.*g_levels;

			// the chapter's nine chambers, the cursor on the one just run, PBs
			// where there are any, and the run at its place on the board.
			const bool opened =
			    screen.open( view, true ) && rig.m_finish.*g_chapter == 0 && screen.*g_level_count == 9 && on_chamber( 2 ) &&
			    text_is( levels[ 1 ].m_pb, "9.41" ) && text_is( levels[ 3 ].m_pb, dash ) &&
			    at_finish( "board_tab" ) == "0" && at_finish( "board_total" ) == "121" &&
			    count_of( rig ) == cm::max_finish_board_rows && on_place( 73 ) &&
			    rows_of( rig )[ finish_slot( 73 ) ].m_run && at_finish( "rank" ) == "#74";

			// the cursor moves in the level select only while it has the focus.
			screen.key( ui_key::down );
			const bool still = on_chamber( 2 );
			screen.key( ui_key::left );
			screen.key( ui_key::down );
			screen.key( ui_key::down );
			screen.key( ui_key::up );
			const bool moved = at_finish( "column" ) == "0" && on_chamber( 3 );

			// Enter loads the chamber from the menu, without a trip through it by the player.
			screen.key( ui_key::enter );
			const bool loads = !screen.showing( ) && rig.told( ) == "disconnect;";
			rig.pass_through_menu( );
			const bool started = rig.told( ) == "disconnect; map sp_a1_intro4;";

			// Enter on the chamber just run restarts it.
			rig.enter( "sp_a1_intro3" );
			screen.open( view, true );
			screen.key( ui_key::left );
			screen.key( ui_key::enter );
			const bool again = !screen.showing( ) && rig.told( ) == "restart_level;";

			return all_checks( "finish columns pick", { opened, still, moved, loads, started, again } );
		}

		// the chapters page through, and the board scrolls, centres and watches a run's demo.
		bool columns_page_and_watch( cm_rig_t& rig, const fake_boards_network_t& network, const cm::finish_view_t& view ) {
			cm::CmFinishScreen& screen  = rig.m_finish;
			const std::int32_t& chapter = screen.*g_chapter;

			// the chapter changes with Page Down and back, the cursor on its first
			// chamber; the chamber just run is marked in its own chapter again.
			screen.open( view, true );
			screen.key( ui_key::page_down );
			const bool next = chapter == 1 && on_chamber( cm::map_index( "sp_a2_laser_intro" ) ) &&
			                  screen.*g_level_count == 8;
			screen.key( ui_key::page_up );
			const bool back = chapter == 0 && on_chamber( 2 );

			screen.open( view, true );
			screen.jump_board( true );

			for( int i = 0; i < 80; ++i )
				screen.key( ui_key::down );

			const bool scrolled = on_place( 80 ) && at_finish( "board_first" ) != "0";
			screen.jump_board( false );
			const bool centred = on_place( 73 );
			screen.pick_level( 3 );
			const bool top = scrolled && centred && on_place( 0 ) && at_finish( "board_total" ) == "120";

			// the third run has no demo, the fourth one's is asked for at the menu.
			screen.key( ui_key::right );
			screen.key( ui_key::right );
			screen.key( ui_key::down );
			screen.key( ui_key::down );
			screen.key( ui_key::down );
			screen.key( ui_key::up );
			screen.key( ui_key::enter );
			const bool no_demo = screen.showing( ) && rig.told( ).empty( ) && on_place( 2 );
			screen.key( ui_key::down );
			screen.key( ui_key::enter );
			const bool watch_leaves = !screen.showing( ) && rig.told( ) == "disconnect;" && !rig.m_boards.downloading( );
			rig.pass_through_menu( );
			const bool asked   = rig.told( ).empty( ) && rig.m_boards.downloading( );
			const bool watched = asked && rig.download_ends( ) &&
			                     network.m_urls.find( "/demos/504/" ) != std::string::npos &&
			                     screen.take_watch_list( ) == cm::chamber_list_t::browser;

			return all_checks( "finish columns page", { next, back, top, no_demo, watch_leaves, watched } );
		}

		// the chapters a finished chamber of a mode lists: where they start, how many, and their end labels.
		struct chapters_t {
			const char*  m_map;
			bool         m_coop;
			std::int32_t m_first;
			std::size_t  m_count;
			const char*  m_first_label;
			const char*  m_last_label;
		};

		// the list and Page Up and Page Down keep to those chapters.
		bool lists_chapters( cm::CmFinishScreen& screen, const chapters_t& expected ) {
			cm::finish_input_t input{ };
			input.m_map   = expected.m_map;
			input.m_ticks = 1460;
			input.m_coop  = expected.m_coop;
			cm::finish_view_t view{ };
			cm::build_finish( input, view );
			screen.open( view, true );

			// Space lists them all, the last one is picked there, and Page Down stops at it.
			const std::int32_t& chapter = screen.*g_chapter;
			const std::int32_t  last    = expected.m_first + static_cast< std::int32_t >( expected.m_count ) - 1;
			Dropdown&           list    = screen.*g_chapter_list;
			screen.key( ui_key::space );
			const bool listed = list.showing( ) && list.count( ) == expected.m_count &&
			                    text_is( list.label( 0 ), expected.m_first_label ) &&
			                    text_is( list.label( expected.m_count - 1 ), expected.m_last_label );
			list.captured( ui_key::end, -1, 0 );
			list.captured( ui_key::enter, -1, 0 );
			const bool picked = !list.showing( ) && chapter == last;
			screen.key( ui_key::page_down );
			const bool end = chapter == last;

			// the second one shows its own chambers, and Page Up stops at the first.
			screen.key( ui_key::space );
			list.pick( 1 );
			const bool second = chapter == expected.m_first + 1 &&
			                    cm::in_chapter( cm_maps[ std::stoi( at_finish( "cursor" ) ) ],
			                                    static_cast< std::size_t >( chapter ) );
			screen.key( ui_key::page_up );
			screen.key( ui_key::page_up );
			const bool start = chapter == expected.m_first;
			screen.close( );

			return listed && picked && end && second && start;
		}

		// a coop guest can't pick a chamber, and the chapters are the finished chamber's mode's only.
		bool columns_keep_to_the_mode( cm_rig_t& rig ) {
			cm::CmFinishScreen& screen = rig.m_finish;

			// a coop guest can't pick a chamber: its host does.
			cm::finish_input_t input{ };
			input.m_map        = "mp_coop_doors";
			input.m_ticks      = 1460;
			input.m_coop_guest = true;
			cm::finish_view_t view{ };
			cm::build_finish( input, view );
			screen.open( view, true );
			screen.key( ui_key::left );
			screen.key( ui_key::down );
			screen.key( ui_key::enter );
			const bool guest = screen.showing( ) && rig.told( ).empty( );
			screen.close( );

			// the chapters are the finished chamber's mode's only, numbered from 1,
			// in the list and with Page Up and Page Down; an unlisted coop map
			// has the courses too.
			constexpr const char* first_part{ "1 \xC2\xB7 The Courtesy Call" };
			constexpr const char* last_part{ "9 \xC2\xB7 The Part Where He Kills You" };
			constexpr const char* first_course{ "1 \xC2\xB7 Team Building" };
			constexpr const char* last_course{ "6 \xC2\xB7 Art Therapy" };

			const bool sp_chapters   = lists_chapters( screen, { "sp_a1_intro3", false, 0, 9, first_part, last_part } );
			const bool coop_chapters = lists_chapters( screen, { "mp_coop_doors", true, 9, 6, first_course, last_course } );
			const bool unlisted      = lists_chapters( screen, { "a_community_map", false, 0, 9, first_part, last_part } ) &&
			                      lists_chapters( screen, { "a_community_map", true, 9, 6, first_course, last_course } );

			return all_checks( "finish columns mode", { guest, sp_chapters, coop_chapters, unlisted } );
		}

		// without boards the column says why, and the rest works.
		bool columns_work_without_boards( const cm::finish_view_t& view ) {
			cm_rig_t rig;
			if( !rig.fill( ) || !rig.install( ) )
				return false;

			const bool none = rig.m_finish.open( view, true ) && at_finish( "board_note" ) == "The boards are off." &&
			                  count_of( rig ) == 0 && rig.m_finish.*g_level_count == 9 && at_finish( "rank" ) == dash;
			rig.m_finish.key( ui_key::right );
			rig.m_finish.key( ui_key::right );
			rig.m_finish.key( ui_key::enter );
			const bool holds = rig.m_finish.showing( ) && rig.told( ).empty( );

			return all_checks( "finish columns without boards", { none, holds } );
		}

		// two chambers with 120 runs, one of them without a demo.
		void set_solo_boards( cm_rig_t& rig ) {
			std::vector< leaderboard::board_entry_t > entries;

			for( int rank = 1; rank <= 120; ++rank )
				entries.push_back( finish_entry( std::to_string( rank ).c_str( ), 1695 + rank * 10, rank ) );

			entries[ 2 ].m_runners[ 0 ].m_demo_id = 0;

			for( const char* map : { "sp_a1_intro3", "sp_a1_intro4" } )
				rig.set_board( map, entries );
		}

		// the runs marked as the one to race, by their place on the boards.
		std::string raced_places( const cm_rig_t& rig ) {
			std::string places;

			for( std::size_t at = 0; at < count_of( rig ); ++at ) {
				const cm::finish_board_row_t& row = rows_of( rig )[ at ];
				if( row.m_compared )
					places += std::to_string( row.m_entry ) + ";";
			}

			return places;
		}

		// Compare on a row of the board: that run, and only that one, is marked as the one to race.
		bool test_cm_finish_compare( ) {
			cm_rig_t rig;
			if( !rig.fill( ) || !rig.m_client.start< timer::Timer >( ) || !rig.install( ) )
				return false;

			rig.turn_boards_on( );
			set_solo_boards( rig );
			rig.m_timer.set_comparison( timer::comparison_t::board_run );

			cm::finish_input_t input{ };
			input.m_map   = "sp_a1_intro3";
			input.m_ticks = 1460;
			cm::finish_view_t view{ };
			cm::build_finish( input, view );
			rig.m_finish.open( view, true );
			rig.m_finish.jump_board( true );

			// the WR stands in until a run is picked.
			const bool                    record = raced_places( rig ) == "0;";
			const cm::finish_board_row_t& row    = rows_of( rig )[ 4 ];
			rig.m_finish.compare_board( row.m_place );
			const bool picked = row.m_entry > 0 && raced_places( rig ) == std::to_string( row.m_entry ) + ";" &&
			                    rig.m_finish.showing( ) &&
			                    rig.m_boards.compared_place( "sp_a1_intro3", timer::comparison_t::board_run ) == row.m_entry;

			return all_checks( "finish compare", { record, picked } );
		}

		// selection, scrolling a full board and watching a demo on another chamber.
		bool test_cm_finish_columns( ) {
			fake_boards_network_t network;
			network.m_online = false;

			cm_rig_t rig;
			if( !rig.fill( ) || !rig.m_client.start< timer::Timer, restart::Restart >( ) || !rig.start_boards( network ) ||
			    !rig.install( ) )
				return false;

			set_solo_boards( rig );

			cm::finish_input_t input{ };
			input.m_map         = "sp_a1_intro3";
			input.m_ticks       = 1460;
			input.m_previous_pb = 1464;
			input.m_check       = { false, true, false, 0 };
			input.m_saved       = true;
			input.m_guarded     = true;
			cm::finish_view_t view{ };
			cm::build_finish( input, view );
			rig.enter( "sp_a1_intro3" );

			const bool picks = columns_pick_a_chamber( rig, view );
			const bool pages = columns_page_and_watch( rig, network, view );
			const bool mode  = columns_keep_to_the_mode( rig );

			return picks && pages && mode && columns_work_without_boards( view );
		}

		// the pause starts with the panel, and every action that needs it ends it first.
		bool pause_ends_with_the_actions( cm_rig_t& rig, FakePause& game_pause, const cm::finish_view_t& view ) {
			cm::CmFinishScreen& screen = rig.m_finish;

			// opening pauses; the pause taking hold a few frames later keeps it open.
			const bool paused = screen.open( view, true ) && screen.holding( ) && rig.told( ) == "gameui_activate;";
			rig.m_client.frame( );
			game_pause.set_paused( true );
			rig.m_client.frame( );
			screen.open( view, true );
			const bool held = screen.showing( ) && screen.holding( ) && rig.told( ).empty( );

			// Restart unpauses first, and so does Esc; Watch and Next leave
			// the map, whose pause ends with it, as the stock scoreboard's does.
			screen.key( ui_key::r );
			const bool restart = !screen.holding( ) && rig.told( ) == "gameui_hide;restart_level;";
			screen.open( view, true );
			screen.key( ui_key::w );
			screen.open( view, true );
			screen.key( ui_key::n );
			const bool leaves = rig.told( ) == "gameui_activate;disconnect;gameui_activate;disconnect;";
			screen.open( view, true );
			screen.key( ui_key::escape );
			const bool resumes = rig.told( ) == "gameui_activate;gameui_hide;" && !screen.holding( );
			rig.m_client.frame( );

			return all_checks( "pause actions", { paused, held, restart, leaves, resumes } );
		}

		// a map or a UI ending the pause, or none starting, leaves nothing to unpause.
		bool pause_is_never_ended_twice( cm_rig_t& rig, FakePause& game_pause, const cm::finish_view_t& view ) {
			cm::CmFinishScreen& screen = rig.m_finish;

			// the map ending: nothing left to unpause.
			screen.open( view, true );
			rig.m_game.m_state.m_loading = true;
			rig.m_client.frame( );
			rig.m_game.m_state.m_loading = false;
			const bool ended             = !screen.showing( ) && !screen.holding( ) && rig.told( ) == "gameui_activate;";

			// the game's UI hidden elsewhere (a second Esc the engine took): it closes, no second unpause.
			game_pause.set_paused( false );
			screen.open( view, true );
			rig.m_client.frame( );
			const bool waits = screen.showing( ) && screen.holding( );
			game_pause.set_paused( true );
			rig.m_client.frame( );
			game_pause.set_paused( false );
			rig.m_client.frame( );
			const bool hidden = waits && !screen.showing( ) && !screen.holding( ) && rig.told( ) == "gameui_activate;";

			// a pause that couldn't start is never ended.
			g_pause_hook->remove( );
			screen.open( view, true );
			const bool unpaused = screen.showing( ) && !screen.holding( );
			screen.key( ui_key::escape );
			const bool none = unpaused && !screen.showing( ) && rig.told( ).empty( );

			return all_checks( "pause endings", { ended, hidden, none } );
		}

		// the game pauses behind the panel, as behind the stock scoreboard. the pause ends before any action or on
		// close, never twice (not after the map or the game ended it). without a pause, nothing is resumed.
		bool test_cm_finish_pause( ) {
			cm_rig_t  rig;
			FakePause game_pause{ rig.m_client.client( ) };

			if( !rig.m_client.start< timer::Timer, restart::Restart >( ) || !rig.install( ) )
				return false;

			cm::finish_input_t input{ };
			input.m_map         = "sp_a1_intro3";
			input.m_ticks       = 565;
			input.m_previous_pb = no_time;
			input.m_check       = { false, true, false, 0 };
			input.m_saved       = true;
			input.m_guarded     = true;
			cm::finish_view_t view{ };
			cm::build_finish( input, view );
			rig.enter( "sp_a1_intro3" );

			const bool actions = pause_ends_with_the_actions( rig, game_pause, view );
			const bool endings = pause_is_never_ended_twice( rig, game_pause, view );

			return actions && endings;
		}

		constexpr test_t tests[]{
		    { "cm finish pause", test_cm_finish_pause },
		    { "cm finish board", test_cm_finish_board },
		    { "cm finish friends", test_cm_finish_friends },
		    { "cm finish tabs", test_cm_finish_tabs },
		    { "cm finish names the WR that stands in", test_cm_finish_stand_in },
		    { "cm finish columns", test_cm_finish_columns },
		    { "cm finish compare", test_cm_finish_compare },
		    { "cm finish coop players", test_cm_finish_coop_players },
		};
	}

	template struct private_member_t< g_chapter, &cm::CmFinishScreen::m_chapter >;
	template struct private_member_t< g_chapter_list, &cm::CmFinishScreen::m_dropdown >;

	const add_tests_t add{ tests };
}
