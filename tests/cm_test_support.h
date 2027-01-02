#pragma once

#include "boards/boards.h"
#include "boards_test_support.h"
#include "challenge_mode/chamber_panel.h"
#include "challenge_mode/cm_finish_screen.h"
#include "challenge_mode/cm_model.h"
#include "challenge_mode/cm_screen.h"
#include "config.h"
#include "events.h"
#include "fake_game/board_run_test_support.h"
#include "fake_game/test_client.h"
#include "leaderboard.h"
#include "practice/practice_screen.h"
#include "private_member.h"
#include "run/timer.h"
#include "shown.h"
#include "store.h"
#include "test_support.h"
#include "text.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

// what the test files split from test_cm.cpp share.
namespace p2sr::tests {
	inline constexpr const char* dash = "\xE2\x80\x94";

	// prints the checks that failed, by their place in the list.
	inline bool all_checks( const char* what, std::initializer_list< bool > results ) {
		bool        all   = true;
		std::size_t index = 0;

		for( const bool result : results ) {
			if( !result )
				std::printf( "  %s check %zu failed\n", what, index );

			all = all && result;
			++index;
		}

		return all;
	}

	// -- the lists on the screens, which only their documents read --

	// the browser's: its chambers, and the panel of the picked one.
	inline std::array< cm::chamber_row_t, cm::max_rows > cm::CmScreen::* g_rows{ };
	inline std::size_t cm::CmScreen::* g_row_count{ };
	inline cm::ChamberPanel cm::CmScreen::* g_browser_panel{ };
	inline cm::detail_t cm::ChamberPanel::* g_detail{ };
	inline boards::board_panel_t cm::ChamberPanel::* g_panel_board{ };

	template struct private_member_t< g_rows, &cm::CmScreen::m_rows >;
	template struct private_member_t< g_row_count, &cm::CmScreen::m_row_count >;
	template struct private_member_t< g_browser_panel, &cm::CmScreen::m_panel >;
	template struct private_member_t< g_detail, &cm::ChamberPanel::m_detail >;
	template struct private_member_t< g_panel_board, &cm::ChamberPanel::m_panel >;

	// the finish screen's: its chambers and its board.
	inline std::array< cm::chamber_row_t, cm::max_rows > cm::CmFinishScreen::* g_levels{ };
	inline std::size_t cm::CmFinishScreen::*                               g_level_count{ };
	inline std::array< cm::finish_board_row_t, cm::max_finish_board_rows > cm::CmFinishScreen::* g_board_rows{ };
	inline std::size_t cm::CmFinishScreen::* g_board_count{ };

	template struct private_member_t< g_levels, &cm::CmFinishScreen::m_levels >;
	template struct private_member_t< g_level_count, &cm::CmFinishScreen::m_level_count >;
	template struct private_member_t< g_board_rows, &cm::CmFinishScreen::m_board_rows >;
	template struct private_member_t< g_board_count, &cm::CmFinishScreen::m_board_count >;

	// how many of the boards' requests are out.
	inline std::size_t boards::Boards::* g_requests_out{ };
	template struct private_member_t< g_requests_out, &boards::Boards::m_pending >;

	// what the browser and its panel show under that name, and what the finish screen does.
	inline std::string in_browser( const char* name ) {
		return shown( cm::CmScreen::screen_id, name );
	}

	inline std::string at_finish( const char* name ) {
		return shown( "cm_finish", name );
	}

	// the challenge mode browser and the finish screen in a client of their own, with a store in a folder. the boards
	// are off at first, and ask nothing over the network.
	struct cm_rig_t {
		TempFolder          m_folder{ "cm" };
		TestClient          m_client;
		FakeGame&           m_game{ m_client.game( ) };
		Events&             m_events{ m_client.events( ) };
		Config&             m_config{ m_client.config( ) };
		Store&              m_store{ m_client.store( ) };
		Ui&                 m_ui{ m_client.ui( ) };
		boards::Boards&     m_boards{ m_client.get< boards::Boards >( ) };
		timer::Timer&       m_timer{ m_client.get< timer::Timer >( ) };
		cm::CmScreen&       m_browser{ m_client.get< cm::CmScreen >( ) };
		cm::ChamberPanel&   m_panel{ m_browser.*g_browser_panel };
		cm::CmFinishScreen& m_finish{ m_client.get< cm::CmFinishScreen >( ) };

		// Practice opens it over the browser, in a test that installs it.
		practice::PracticeScreen& m_practice{ m_client.get< practice::PracticeScreen >( ) };

		~cm_rig_t( ) {
			m_practice.remove( );
			m_finish.remove( );
			m_browser.remove( );
			m_client.stop( );
			m_store.close( );
		}

		// both screens go in, without the main menu they come after in the game.
		bool install( ) {
			m_browser.install( );
			m_finish.install( );

			return m_browser.installed( ) && m_finish.installed( );
		}

		// whether the browser built its table since this was asked last: that writes over the mark.
		bool built_again( ) {
			char& mark = ( m_browser.*g_rows )[ 0 ].m_number[ 0 ];

			return std::exchange( mark, '?' ) != '?';
		}

		// -- the store --

		void record( const char* map, attempt_result_t result, std::int32_t ticks, std::int64_t started_at = 0,
		             const std::vector< split_t >& splits = { } ) {
			attempt_t attempt{ };
			copy_text( attempt.m_map, map );
			copy_text( attempt.m_category, timer::cm_category );
			attempt.m_result     = result;
			attempt.m_ticks      = ticks;
			attempt.m_started_at = started_at;
			m_store.record_attempt( attempt, splits.data( ), splits.size( ) );
		}

		// opened, or read back after the worker wrote it.
		bool open_store( ) {
			m_store.close( );
			return m_store.open( m_folder.path( ) );
		}

		// chapter 1: Container Ride and Portal Carousel (9.41, three
		// attempts) have PBs. chapter 9: every chamber has one.
		bool fill( ) {
			if( !open_store( ) )
				return false;

			record( "sp_a1_intro1", attempt_result_t::finished, 835 );
			record( "sp_a1_intro2", attempt_result_t::reset, 300 );
			record( "sp_a1_intro2", attempt_result_t::finished, 572 );
			record( "sp_a1_intro2", attempt_result_t::finished, 565 );

			for( const char* map : { "sp_a4_finale1", "sp_a4_finale2", "sp_a4_finale3", "sp_a4_finale4" } )
				record( map, attempt_result_t::finished, 1000 );

			return open_store( );
		}

		// -- the boards --

		// on, for that player, without a network. no board has a run yet.
		void turn_boards_on( std::uint64_t player = 0 ) {
			set_board_runs( m_client.client( ), "sp_a1_intro1", { } );
			m_boards.set_steam_id( player );
		}

		// on, over a network of the test's own. the player's times were imported in an earlier start.
		bool start_boards( fake_boards_network_t& network, std::uint64_t player = 0 ) {
			m_client.set_user_data( m_folder.path( ) );
			m_client.get< Leaderboard >( ).set_transport( boards_transport, &network );

			if( !m_client.start< Leaderboard, boards::Boards >( ) )
				return false;

			m_config.set_text( m_config.find( boards::Boards::imported_setting ), std::to_string( player ).c_str( ) );
			m_boards.set_steam_id( player );

			return true;
		}

		// the demo that was asked for has its answer, and so has all else: the network is at rest.
		bool download_ends( ) {
			return wait_until( m_boards, [ & ] { return !m_boards.downloading( ) && m_boards.*g_requests_out == 0; } );
		}

		void set_board( const char* map, std::vector< leaderboard::board_entry_t > entries ) {
			m_boards.set_board( map, std::move( entries ), board_status_t::ok, leaderboard::source_t::new_boards, 0 );
		}

		// -- the game --

		// in that chamber, in challenge mode.
		void enter( const char* map ) {
			m_game.enter( map );
			m_game.m_state.m_challenge_mode = true;
		}

		// the map is left, and the game stands at its menu for two frames.
		void pass_through_menu( ) {
			m_client.frame( );
			m_game.leave( );
			m_client.frame( );
			m_client.frame( );
		}

		// what the game was told since the last time: "restart_level;"
		std::string told( ) {
			std::string commands;

			for( const std::string& command : std::exchange( m_game.m_commands, { } ) )
				commands += command + ";";

			return commands;
		}

		std::size_t frame_listeners( ) const {
			return m_events.listener_count( event_t::frame );
		}
	};
}
