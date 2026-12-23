#include "boards/boards.h"
#include "challenge_mode/chamber_panel.h"
#include "challenge_mode/cm_finish_board.h"
#include "challenge_mode/cm_finish_screen.h"
#include "challenge_mode/cm_model.h"
#include "cm_test_support.h"
#include "config.h"
#include "elements/row_window.h"
#include "events.h"
#include "screen_input.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ui.h"

#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		bool log_watch_only( void* context, const char* ) {
			return finish_action( context, "watch" );
		}

		bool log_watch_board( void* context, const char* map, std::int64_t demo ) {
			return finish_action( context, ( std::string( "watch " ) + map + " " + std::to_string( demo ) ).c_str( ) );
		}

		bool log_pause( void* context ) {
			finish_action( context, "pause" );
			return static_cast< finish_log_t* >( context )->m_can_pause;
		}

		void log_resume( void* context ) {
			finish_action( context, "resume" );
		}

		bool log_paused( void* context ) {
			return static_cast< finish_log_t* >( context )->m_paused;
		}

		void boards_panel( void* context, const char* map, boards::board_panel_t& panel ) {
			static_cast< boards::Boards* >( context )->panel( map, panel );
		}

		// leaves the map, waits two frames at the menu, then the map is loaded again.
		void pass_through_menu( Events& events, game_state_t& state, const char* map ) {
			step_frame( events, state );
			state.m_map[ 0 ] = '\0';
			step_frame( events, state );
			step_frame( events, state );
			copy_text( state.m_map, map );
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

			// Local PB replaces the slower board PB. Ties share a friend rank.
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

			// Both partners qualify, but a team appears once. Prefer the friend's demo when available.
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

		// one run on the map's board, of the runner with that id.
		void set_finish_board( boards::Boards& boards, const char* map, const char* id ) {
			boards.set_board( map, { finish_entry( id, 2300, 1 ) }, board_status_t::ok,
			                  leaderboard::source_t::new_boards, 0 );
		}

		bool finish_tabs_friends( void*, std::vector< std::uint64_t >& ids ) {
			ids = { 12, 11 };
			return true;
		}

		void finish_tabs_panel( void* context, const char* map, boards::board_panel_t& panel ) {
			static_cast< boards::Boards* >( context )->panel( map, panel );
		}

		std::uint32_t finish_tabs_revision( void* context ) {
			return static_cast< boards::Boards* >( context )->revision( );
		}

		// the board opens at the chosen place; WR and the friends filter move and keep it.
		bool finish_board_starts_where_chosen( cm::CmFinishScreen& screen, Config& config,
		                                       const cm::finish_view_t& view, const cm::finish_input_t& input ) {
			if( !screen.open( view, true ) || screen.board_tab( ) != cm::finish_board_tab_t::leaderboard ||
			    screen.friends_only( ) || screen.board_cursor( ) != 1 || screen.board_count( ) != 2 ||
			    screen.board_rows( )[ 0 ].m_profile != 11 || screen.board_rows( )[ 1 ].m_ticks != input.m_previous_pb )
				return false;

			const auto setting = config.find( cm::board_start_setting( ).m_name );
			if( !config.set_text( setting, "wr" ) || !screen.open( view, true ) || screen.board_cursor( ) != 0 )
				return false;

			screen.jump_board( false );

			if( screen.board_cursor( ) != 1 || !config.set_text( setting, "friends" ) || !screen.open( view, true ) ||
			    !screen.friends_only( ) )
				return false;

			screen.jump_board( true );

			if( screen.friends_only( ) || screen.board_cursor( ) != 0 || !text_is( config.text( setting ), "friends" ) )
				return false;

			screen.toggle_friends( );
			screen.pick_level( 3 );

			if( screen.board_cursor( ) != 0 || screen.board_count( ) != 1 || screen.board_rows( )[ 0 ].m_profile != 12 )
				return false;

			return true;
		}

		// a level pick and a newer answer show on the board, and Tab swaps it with the run's splits.
		bool finish_board_follows_levels( cm::CmFinishScreen& screen, Events& events, boards::Boards& boards,
		                                  const cm::finish_input_t& input ) {
			set_finish_board( boards, "sp_a1_intro4", "11" );
			game_state_t state{ };
			copy_text( state.m_map, input.m_map );
			events.dispatch( frame_event_t{ 0, 0.0f, &state } );

			if( screen.cursor( ) != 3 || screen.board_rows( )[ 0 ].m_profile != 11 )
				return false;

			screen.key( ui_key::tab );

			if( screen.board_tab( ) != cm::finish_board_tab_t::splits || screen.board_count( ) ||
			    !text_is( screen.view( ).m_name, "Portal Gun" ) || screen.view( ).m_ticks != input.m_ticks )
				return false;

			screen.key( ui_key::tab );

			if( screen.board_tab( ) != cm::finish_board_tab_t::leaderboard || !screen.friends_only( ) ||
			    screen.board_count( ) != 1 || screen.board_rows( )[ 0 ].m_run )
				return false;

			return true;
		}

		// a chamber with no PB or matching friends still opens the whole board from WR.
		bool finish_board_without_friends( cm::CmFinishScreen& screen, boards::Boards& boards ) {
			// No PB or matching friends here. WR still opens the full board.
			set_finish_board( boards, "sp_a1_intro5", "77" );
			screen.pick_level( 4 );

			if( screen.board_count( ) != 0 )
				return false;

			screen.jump_board( true );

			if( screen.friends_only( ) || screen.board_count( ) != 1 )
				return false;

			return true;
		}

		bool test_cm_finish_tabs( ) {
			cm_store_t store;
			auto       boards = std::make_unique< boards::Boards >( );
			if( !store.fill( ) || !boards->install( { } ) )
				return false;

			boards->set_steam_id( 10 );
			set_finish_board( *boards, "sp_a1_intro3", "11" );
			set_finish_board( *boards, "sp_a1_intro4", "12" );
			Ui                 ui;
			Events             events;
			cm::CmFinishScreen screen;
			cm::cm_actions_t   browser{ };
			browser.m_context        = boards.get( );
			browser.m_board_panel    = finish_tabs_panel;
			browser.m_board_revision = finish_tabs_revision;

			cm::finish_actions_t actions{ };
			actions.m_friend_ids = finish_tabs_friends;

			Config config;

			if( !screen.install( { &ui, &events, actions, &store.m_store, browser, boards.get( ), &config } ) )
				return false;

			cm::finish_input_t input{ };
			input.m_map         = "sp_a1_intro3";
			input.m_ticks       = 1320;
			input.m_previous_pb = 1464;
			input.m_saved       = false;
			cm::finish_view_t view{ };
			cm::build_finish( input, view );

			if( !finish_board_starts_where_chosen( screen, config, view, input ) ||
			    !finish_board_follows_levels( screen, events, *boards, input ) ||
			    !finish_board_without_friends( screen, *boards ) )
				return false;

			screen.close( );
			return screen.open( view, true ) && screen.friends_only( ) && screen.board_cursor( ) == 1;
		}

		// Doors' board: four runs of two players, the orange one with a demo and a video.
		void set_doors_board( boards::Boards& boards ) {
			std::vector< leaderboard::board_entry_t > entries;

			for( int rank = 1; rank <= 4; ++rank ) {
				leaderboard::board_entry_t entry = finish_entry( std::to_string( rank ).c_str( ), 1000 + rank * 10,
				                                                 rank );
				entry.m_runner_count             = 2;
				entry.m_roles                    = true;
				copy_text( entry.m_runners[ 1 ].m_profile, ( "9" + std::to_string( rank ) ).c_str( ) );
				copy_text( entry.m_runners[ 1 ].m_name, "Partner" );
				entry.m_runners[ 1 ].m_demo_id = 600 + rank;
				copy_text( entry.m_runners[ 1 ].m_youtube_id, "partnervid" );
				entries.push_back( entry );
			}

			boards.set_board( "mp_coop_doors", entries, board_status_t::ok, leaderboard::source_t::new_boards, 0 );
		}

		// what the coop finish screen asked for, and what the boards answer.
		struct finish_coop_log_t {
			finish_log_t        m_finish;
			boards::Boards*     m_boards;
			cm::partner_ready_t m_ready{ cm::partner_ready_t::ready };
			std::uint32_t       m_revision{ 1 };
		};

		void finish_coop_panel( void* context, const char* map, boards::board_panel_t& panel ) {
			static_cast< finish_coop_log_t* >( context )->m_boards->panel( map, panel );
		}

		std::uint32_t finish_coop_revision( void* context ) {
			return static_cast< finish_coop_log_t* >( context )->m_revision;
		}

		bool finish_coop_video( void* context, const char* map, std::int32_t row, std::int32_t runner ) {
			const std::string asked = std::string( "video " ) + map + " " + std::to_string( row ) + " " +
			                          std::to_string( runner );

			return finish_action( &static_cast< finish_coop_log_t* >( context )->m_finish, asked.c_str( ) );
		}

		bool finish_coop_offered( void* ) {
			return true;
		}

		cm::partner_ready_t finish_coop_ready( void* context, const char*, std::int64_t demo ) {
			auto* log = static_cast< finish_coop_log_t* >( context );
			finish_action( &log->m_finish, ( "ready? " + std::to_string( demo ) ).c_str( ) );

			return log->m_ready;
		}

		bool finish_coop_practice( void* context, const char* map, std::int64_t demo ) {
			return finish_action( &static_cast< finish_coop_log_t* >( context )->m_finish,
			                      ( std::string( "practice " ) + map + " " + std::to_string( demo ) ).c_str( ) );
		}

		cm::cm_actions_t finish_coop_browser( finish_coop_log_t& log ) {
			cm::cm_actions_t browser{ };
			browser.m_context          = &log;
			browser.m_board_panel      = finish_coop_panel;
			browser.m_board_revision   = finish_coop_revision;
			browser.m_watch_video      = finish_coop_video;
			browser.m_partner_offered  = finish_coop_offered;
			browser.m_partner_ready    = finish_coop_ready;
			browser.m_practice_partner = finish_coop_practice;

			return browser;
		}

		// a coop board on the finish screen: each player's Video and
		// each player's video passes that player; practice leaves the map first, and waits for the robot.
		bool finish_coop_video_and_practice( cm::CmFinishScreen& screen, Events& events, finish_coop_log_t& log,
		                                     const cm::finish_view_t& view, game_state_t& state ) {
			const auto to_menu = [ & ] { pass_through_menu( events, state, "mp_coop_doors" ); };
			screen.open( view, true );
			screen.jump_board( true );
			const auto& rows  = screen.board_rows( );
			const auto& first = rows[ row_window_slot( 1, static_cast< std::int32_t >( cm::max_finish_board_rows ) ) ];
			const bool  shown = screen.board_total( ) == 5 && first.m_coop && first.m_entry == 0 &&
			                   !first.m_has_runner_video[ 0 ] && first.m_has_runner_video[ 1 ];

			// each player's video, by the run's place on the board.
			screen.video_board( 2, 1 );
			screen.video_board( 2, 0 );
			const bool videos = screen.showing( ) && log.m_finish.m_log == "video mp_coop_doors 1 1;";

			// the orange player's practice leaves, then starts at the menu.
			log.m_finish.m_log.clear( );
			screen.practice_board( 3, 1 );
			const bool left = !screen.showing( ) && log.m_finish.m_log == "ready? 603;leave;";
			to_menu( );
			const bool practised = log.m_finish.m_log == "ready? 603;leave;practice mp_coop_doors 603;";

			return all_checks( "finish coop players", { shown, videos, left, practised } );
		}

		// a robot not yet known waits for the boards, and a coop guest has no practice.
		bool finish_coop_waits_and_guests( cm::CmFinishScreen& screen, Events& events, finish_coop_log_t& log,
		                                   cm::finish_input_t& input, cm::finish_view_t& view, game_state_t& state ) {
			const auto frame   = [ & ] { step_frame( events, state ); };
			const auto to_menu = [ & ] { pass_through_menu( events, state, "mp_coop_doors" ); };
			// a robot not yet known: it stays, and goes once the boards answer.
			log.m_finish.m_log.clear( );
			log.m_ready = cm::partner_ready_t::waiting;
			screen.open( view, true );
			screen.jump_board( true );
			screen.practice_board( 1, 0 );
			const bool waiting = screen.showing( ) && screen.practice_waiting( ) == 501 &&
			                     log.m_finish.m_log == "ready? 501;";
			log.m_ready = cm::partner_ready_t::ready;
			++log.m_revision;
			frame( );
			const bool learned = !screen.showing( ) && screen.practice_waiting( ) == 0 &&
			                     log.m_finish.m_log == "ready? 501;ready? 501;leave;";
			to_menu( );
			const bool learned_started = log.m_finish.m_log ==
			                             "ready? 501;ready? 501;leave;practice mp_coop_doors 501;";

			// a coop guest has no practice.
			log.m_finish.m_log.clear( );
			input.m_coop_guest = true;
			cm::build_finish( input, view );
			screen.open( view, true );
			screen.jump_board( true );
			screen.practice_board( 1, 1 );
			const bool guest = screen.showing( ) && log.m_finish.m_log.empty( );
			screen.remove( );

			return all_checks( "finish coop players", { waiting, learned, learned_started, guest } );
		}

		// Practice with this partner pass that player; practice leaves the
		// map first, and waits while the client learns the player's robot.
		bool test_cm_finish_coop_players( ) {
			cm_store_t store;

			if( !store.fill( ) )
				return false;

			Ui     ui;
			Events events;
			auto   boards = std::make_unique< boards::Boards >( );

			if( !boards->install( { } ) )
				return false;

			set_doors_board( *boards );
			finish_coop_log_t    log{ { }, boards.get( ) };
			cm::finish_actions_t actions{ };
			actions.m_context = &log.m_finish;
			actions.m_leave   = log_leave;
			cm::CmFinishScreen screen;

			if( !screen.install(
			        { &ui, &events, actions, &store.m_store, finish_coop_browser( log ), boards.get( ) } ) )
				return false;

			// the store's own PB on Doors is the board's first place, so the board's runs are one place lower; the run
			// itself is no PB.
			cm::finish_input_t input{ };
			input.m_map   = "mp_coop_doors";
			input.m_ticks = 9000;
			input.m_saved = true;
			cm::finish_view_t view{ };
			cm::build_finish( input, view );
			game_state_t state{ };
			copy_text( state.m_map, "mp_coop_doors" );

			const bool practises = finish_coop_video_and_practice( screen, events, log, view, state );
			const bool waits     = finish_coop_waits_and_guests( screen, events, log, input, view, state );
			screen.remove( );

			if( !( practises && waits ) )
				std::printf( "  finish coop players log %s\n", log.m_finish.m_log.c_str( ) );

			return practises && waits;
		}

		// the chapter's chambers with the one just run, and Enter loading another or restarting it.
		bool columns_pick_a_chamber( cm::CmFinishScreen& screen, Events& events, finish_log_t& log,
		                             const cm::finish_view_t& view, game_state_t& state ) {
			const auto to_menu = [ & ] { pass_through_menu( events, state, "sp_a1_intro3" ); };
			// the chapter's nine chambers, the cursor on the one just run, PBs
			// where there are any, and the run at its place on the board.
			const bool opened =
			    screen.open( view, true ) && screen.chapter( ) == 0 && screen.level_count( ) == 9 &&
			    screen.cursor( ) == 2 && text_is( screen.levels( )[ 1 ].m_pb, "9.41" ) &&
			    text_is( screen.levels( )[ 3 ].m_pb, dash ) && screen.run_rank( ) == 74 &&
			    screen.board_tab( ) == cm::finish_board_tab_t::leaderboard && screen.board_total( ) == 121 &&
			    screen.board_count( ) == cm::max_finish_board_rows &&
			    screen
			        .board_rows( )[ row_window_slot( screen.board_cursor( ),
			                                         static_cast< std::int32_t >( cm::max_finish_board_rows ) ) ]
			        .m_run &&
			    text_is( screen.view( ).m_rank, "#74" );

			// the cursor moves in the level select only while it has the focus.
			screen.key( ui_key::down );
			const bool still = screen.cursor( ) == 2;
			screen.key( ui_key::left );
			screen.key( ui_key::down );
			screen.key( ui_key::down );
			screen.key( ui_key::up );
			const bool moved = screen.column( ) == cm::finish_column_t::levels && screen.cursor( ) == 3;

			// Enter loads the chamber from the menu, without a trip through it by the player.
			screen.key( ui_key::enter );
			const bool loads = !screen.showing( ) && log.m_log == "leave;";
			to_menu( );
			const bool started = log.m_log == "leave;next sp_a1_intro4;";

			// Enter on the chamber just run restarts it.
			log.m_log.clear( );
			screen.open( view, true );
			screen.key( ui_key::left );
			screen.key( ui_key::enter );
			const bool again = !screen.showing( ) && log.m_log == "restart;";

			return all_checks( "finish columns", { opened, still, moved, loads, started, again } );
		}

		// the chapters page through, and the board scrolls, centres and watches a run's demo.
		bool columns_page_and_watch( cm::CmFinishScreen& screen, Events& events, finish_log_t& log,
		                             const cm::finish_view_t& view, game_state_t& state ) {
			const auto to_menu = [ & ] { pass_through_menu( events, state, "sp_a1_intro3" ); };
			// the chapter changes with Page Down and back, the cursor on its first
			// chamber; the chamber just run is marked in its own chapter again.
			screen.open( view, true );
			screen.key( ui_key::page_down );
			const bool chapter = screen.chapter( ) == 1 && screen.cursor( ) == cm::map_index( "sp_a2_laser_intro" ) &&
			                     screen.level_count( ) == 8;
			screen.key( ui_key::page_up );
			const bool back = screen.chapter( ) == 0 && screen.cursor( ) == 2;

			screen.open( view, true );
			screen.jump_board( true );

			for( int i = 0; i < 80; ++i )
				screen.key( ui_key::down );

			const bool scrolled = screen.board_cursor( ) == 80 && screen.board_first( ) > 0;
			screen.jump_board( false );
			const bool centred = screen.board_cursor( ) == 73;
			screen.pick_level( 3 );
			const bool top = scrolled && centred && screen.board_cursor( ) == 0 && screen.board_total( ) == 120;
			screen.key( ui_key::right );
			screen.key( ui_key::right );
			screen.key( ui_key::down );
			screen.key( ui_key::down );
			screen.key( ui_key::down );
			log.m_log.clear( );
			screen.key( ui_key::up );
			screen.key( ui_key::enter );
			const bool no_demo = screen.showing( ) && log.m_log.empty( ) && screen.board_cursor( ) == 2;
			screen.key( ui_key::down );
			screen.key( ui_key::enter );
			const bool watch_leaves = !screen.showing( ) && log.m_log == "leave;";
			to_menu( );
			const bool watched = log.m_log == "leave;watch sp_a1_intro4 504;" &&
			                     screen.take_watch_list( ) == cm::chamber_list_t::browser;

			return all_checks( "finish columns", { chapter, back, top, no_demo, watch_leaves, watched } );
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
		bool lists_chapters( cm::CmFinishScreen& screen, cm::finish_input_t& input, cm::finish_view_t& view,
		                     const chapters_t& expected ) {
			const auto [ map, in_coop, first, count, first_label, last_label ] = expected;

			input.m_map        = map;
			input.m_coop       = in_coop;
			input.m_coop_guest = false;
			cm::build_finish( input, view );
			screen.open( view, true );
			Dropdown& list = screen.dropdown( );
			screen.key( ui_key::space );
			const bool listed = list.showing( ) && list.count( ) == count && text_is( list.label( 0 ), first_label ) &&
			                    text_is( list.label( count - 1 ), last_label );
			list.captured( ui_key::end, -1, 0 );
			list.captured( ui_key::enter, -1, 0 );
			const auto last   = static_cast< std::size_t >( first ) + count - 1;
			const bool picked = !list.showing( ) && screen.chapter( ) == last;
			screen.key( ui_key::page_down );
			const bool end = screen.chapter( ) == last;
			screen.key( ui_key::space );
			list.pick( 1 );
			const bool second = screen.chapter( ) == static_cast< std::size_t >( first ) + 1 &&
			                    cm::in_chapter( cm_maps[ screen.cursor( ) ], screen.chapter( ) );
			screen.key( ui_key::page_up );
			screen.key( ui_key::page_up );
			const bool start = screen.chapter( ) == static_cast< std::size_t >( first );
			screen.close( );

			return listed && picked && end && second && start;
		}

		// a coop guest can't pick a chamber, and the chapters are the finished chamber's mode's only.
		bool columns_keep_to_the_mode( cm::CmFinishScreen& screen, Ui& ui, Events& events, finish_log_t& log,
		                               cm::finish_input_t& input, cm::finish_view_t& view, cm_store_t& store,
		                               const cm::finish_actions_t& actions, const cm::cm_actions_t& browser,
		                               boards::Boards& boards ) {
			// a coop guest can't pick a chamber: its host does.
			input.m_map        = "mp_coop_doors";
			input.m_coop_guest = true;
			cm::build_finish( input, view );
			log.m_log.clear( );
			screen.open( view, true );
			screen.key( ui_key::left );
			screen.key( ui_key::down );
			screen.key( ui_key::enter );
			const bool guest = screen.showing( ) && log.m_log.empty( );
			screen.remove( );

			// the chapters are the finished chamber's mode's only, numbered from 1,
			// in the list and with Page Up and Page Down; an unlisted coop map
			// has the courses too.
			screen.install( { &ui, &events, actions, &store.m_store, browser, &boards } );
			const auto chapters = [ & ]( const char* map, bool in_coop, std::int32_t first, std::size_t count,
			                             const char* first_label, const char* last_label ) {
				return lists_chapters( screen, input, view, { map, in_coop, first, count, first_label, last_label } );
			};

			const bool sp_chapters   = chapters( "sp_a1_intro3", false, 0, 9, "1 \xC2\xB7 The Courtesy Call",
			                                     "9 \xC2\xB7 The Part Where He Kills You" );
			const bool coop_chapters = chapters( "mp_coop_doors", true, 9, 6, "1 \xC2\xB7 Team Building",
			                                     "6 \xC2\xB7 Art Therapy" );
			const bool unlisted      = chapters( "a_community_map", false, 0, 9, "1 \xC2\xB7 The Courtesy Call",
			                                     "9 \xC2\xB7 The Part Where He Kills You" ) &&
			                      chapters( "a_community_map", true, 9, 6, "1 \xC2\xB7 Team Building",
			                                "6 \xC2\xB7 Art Therapy" );
			screen.remove( );
			input.m_coop = false;

			return all_checks( "finish columns", { guest, sp_chapters, coop_chapters, unlisted } );
		}

		// without boards the column says why, and the rest works.
		bool columns_work_without_boards( Ui& ui, Events& events, finish_log_t& log, cm::finish_input_t& input,
		                                  cm::finish_view_t& view, cm_store_t& store,
		                                  const cm::finish_actions_t& actions ) {
			// without boards the column says why, and the rest works.
			cm::CmFinishScreen bare;

			if( !bare.install( { &ui, &events, actions, &store.m_store, {} } ) )
				return false;

			input.m_map        = "sp_a1_intro3";
			input.m_coop_guest = false;
			cm::build_finish( input, view );
			const bool none = bare.open( view, true ) && bare.board_count( ) == 0 && bare.level_count( ) == 9 &&
			                  bare.run_rank( ) == 0;
			bare.key( ui_key::right );
			bare.key( ui_key::right );
			bare.key( ui_key::enter );
			const bool bare_ok = none && bare.showing( ) && log.m_log.empty( );
			bare.remove( );

			return all_checks( "finish columns", { bare_ok } );
		}

		// two chambers with 120 runs, one of them without a demo.
		void set_solo_boards( boards::Boards& boards ) {
			std::vector< leaderboard::board_entry_t > entries;

			for( int rank = 1; rank <= 120; ++rank )
				entries.push_back( finish_entry( std::to_string( rank ).c_str( ), 1695 + rank * 10, rank ) );

			entries[ 2 ].m_runners[ 0 ].m_demo_id = 0;

			for( const char* map : { "sp_a1_intro3", "sp_a1_intro4" } )
				boards.set_board( map, entries, board_status_t::ok, leaderboard::source_t::new_boards, 0 );
		}

		// Selection, scrolling a full board and watching a demo on another chamber.
		bool test_cm_finish_columns( ) {
			cm_store_t store;

			if( !store.fill( ) )
				return false;

			Ui           ui;
			Events       events;
			finish_log_t log;
			auto         boards = std::make_unique< boards::Boards >( );

			if( !boards->install( { } ) )
				return false;

			set_solo_boards( *boards );
			cm::CmFinishScreen   screen;
			cm::finish_actions_t actions{ };
			actions.m_context     = &log;
			actions.m_restart     = log_restart;
			actions.m_next        = log_next;
			actions.m_leave       = log_leave;
			actions.m_watch_board = log_watch_board;
			cm::cm_actions_t browser{ };
			browser.m_board       = fake_board;
			browser.m_context     = boards.get( );
			browser.m_board_panel = boards_panel;

			if( !screen.install( { &ui, &events, actions, &store.m_store, browser, boards.get( ) } ) )
				return false;

			cm::finish_input_t input{ };
			input.m_map         = "sp_a1_intro3";
			input.m_ticks       = 1460;
			input.m_previous_pb = 1464;
			input.m_check       = { false, true, false, 0 };
			input.m_saved       = true;
			input.m_guarded     = true;
			cm::finish_view_t view{ };
			cm::build_finish( input, view );
			game_state_t state{ };
			copy_text( state.m_map, "sp_a1_intro3" );

			const bool picks = columns_pick_a_chamber( screen, events, log, view, state );
			const bool pages = columns_page_and_watch( screen, events, log, view, state );
			const bool mode  = columns_keep_to_the_mode( screen, ui, events, log, input, view, store, actions, browser,
			                                             *boards );
			const bool bare  = columns_work_without_boards( ui, events, log, input, view, store, actions );

			return picks && pages && mode && bare;
		}

		// the pause starts with the panel, and every action that needs it ends it first.
		bool pause_ends_with_the_actions( cm::CmFinishScreen& screen, Events& events, finish_log_t& log,
		                                  const cm::finish_view_t& view, game_state_t& state ) {
			const auto frame = [ & ] { step_frame( events, state ); };
			// opening pauses; the pause taking hold a few frames later keeps it open.
			const bool paused = screen.open( view, true ) && screen.holding( ) && log.m_log == "pause;";
			frame( );
			log.m_paused = true;
			frame( );
			screen.open( view, true );
			const bool held = screen.showing( ) && screen.holding( ) && log.m_log == "pause;";

			// Restart unpauses first, and so does Esc; Watch and Next leave
			// the map, whose pause ends with it, as the stock scoreboard's does.
			screen.key( ui_key::r );
			const bool restart = !screen.holding( ) && log.m_log == "pause;resume;restart;";
			log.m_log.clear( );
			screen.open( view, true );
			screen.key( ui_key::w );
			screen.open( view, true );
			screen.key( ui_key::n );
			screen.open( view, true );
			screen.key( ui_key::escape );
			const bool actions_resume = log.m_log == "pause;leave;pause;leave;pause;resume;" && !screen.holding( );
			log.m_log.clear( );
			frame( );
			copy_text( state.m_map, "sp_a1_intro3" );

			return all_checks( "pause actions", { paused, held, restart, actions_resume } );
		}

		// a map or a UI ending the pause, or none starting, leaves nothing to unpause.
		bool pause_is_never_ended_twice( cm::CmFinishScreen& screen, Events& events, finish_log_t& log,
		                                 const cm::finish_view_t& view, game_state_t& state ) {
			const auto frame = [ & ] { step_frame( events, state ); };
			// the map ending: nothing left to unpause.
			screen.open( view, true );
			state.m_loading = true;
			frame( );
			state.m_loading  = false;
			const bool ended = !screen.showing( ) && !screen.holding( ) && log.m_log == "pause;";

			// the game's UI hidden elsewhere (a second Esc the engine took): it closes, no second unpause.
			log.m_log.clear( );
			log.m_paused = false;
			screen.open( view, true );
			frame( );
			const bool waits = screen.showing( ) && screen.holding( );
			log.m_paused     = true;
			frame( );
			log.m_paused = false;
			frame( );
			const bool hidden = waits && !screen.showing( ) && !screen.holding( ) && log.m_log == "pause;";

			// a pause that couldn't start is never ended.
			log.m_log.clear( );
			log.m_can_pause = false;
			screen.open( view, true );
			const bool unpaused = screen.showing( ) && !screen.holding( );
			screen.key( ui_key::escape );
			const bool none = unpaused && !screen.showing( ) && log.m_log == "pause;";

			return all_checks( "pause endings", { ended, hidden, none } );
		}

		// the game pauses behind the panel, as behind the stock scoreboard. the pause ends before any action or on
		// close, never twice (not after the map or the game ended it). without a pause, nothing is resumed.
		bool test_cm_finish_pause( ) {
			Ui                   ui;
			Events               events;
			finish_log_t         log;
			cm::CmFinishScreen   screen;
			cm::finish_actions_t actions{ };
			actions.m_context = &log;
			actions.m_restart = log_restart;
			actions.m_leave   = log_leave;
			actions.m_watch   = log_watch_only;
			actions.m_pause   = log_pause;
			actions.m_resume  = log_resume;
			actions.m_paused  = log_paused;

			if( !screen.install( { &ui, &events, actions } ) )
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
			game_state_t state{ };
			copy_text( state.m_map, "sp_a1_intro3" );

			const bool actions_checked = pause_ends_with_the_actions( screen, events, log, view, state );
			const bool endings         = pause_is_never_ended_twice( screen, events, log, view, state );
			screen.remove( );

			return actions_checked && endings;
		}

		constexpr test_t tests[]{
		    { "cm finish pause", test_cm_finish_pause },     { "cm finish board", test_cm_finish_board },
		    { "cm finish friends", test_cm_finish_friends }, { "cm finish tabs", test_cm_finish_tabs },
		    { "cm finish columns", test_cm_finish_columns }, { "cm finish coop players", test_cm_finish_coop_players },
		};
	}

	test_table_t cm_finish_board_tests( ) noexcept {
		return make_table( tests );
	}
}
