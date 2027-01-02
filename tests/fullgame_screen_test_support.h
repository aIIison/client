#pragma once

// the Full game screen in a game made here, and what it shows.

#include "fullgame/fullgame_screen.h"
#include "fullgame_test_support.h"
#include "menus/menu_screen.h"
#include "private_member.h"
#include "run/run_mode.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace p2sr::tests {
	// -- what the screen keeps to itself --

	inline bool Component::* g_part_works{ };
	inline std::string fullgame::FullgameScreen::* g_saves_folder{ };
	inline std::string fullgame::FullgameScreen::* g_run_saves_folder{ };
	inline fullgame::menu_view_t fullgame::FullgameScreen::* g_card{ };
	inline attempts::StatsView fullgame::FullgameScreen::* g_stats{ };
	inline fullgame::run_rows_t fullgame::FullgameScreen::* g_run_rows{ };
	inline std::int32_t fullgame::FullgameScreen::* g_selected_run{ };
	inline bool fullgame::FullgameScreen::* g_asks_delete{ };
	inline fullgame::board_view_t fullgame::FullgameScreen::* g_board_tab{ };
	inline bool fullgame::FullgameScreen::* g_board_shown{ };

	template struct private_member_t< g_part_works, &Component::m_works >;
	template struct private_member_t< g_saves_folder, &fullgame::FullgameScreen::m_saves >;
	template struct private_member_t< g_run_saves_folder, &fullgame::FullgameScreen::m_run_saves >;
	template struct private_member_t< g_card, &fullgame::FullgameScreen::m_view >;
	template struct private_member_t< g_stats, &fullgame::FullgameScreen::m_stats >;
	template struct private_member_t< g_run_rows, &fullgame::FullgameScreen::m_run_rows >;
	template struct private_member_t< g_selected_run, &fullgame::FullgameScreen::m_run_selected >;
	template struct private_member_t< g_asks_delete, &fullgame::FullgameScreen::m_run_asks >;
	template struct private_member_t< g_board_tab, &fullgame::FullgameScreen::m_board >;
	template struct private_member_t< g_board_shown, &fullgame::FullgameScreen::m_board_shown >;

	// a part of the client counts as installed, so what needs it goes in.
	template < typename component_t >
	void pretend_there( TestClient& client ) {
		client.get< component_t >( ).*g_part_works                                           = true;
		client.client( ).available( )[ static_cast< std::size_t >( component_t::which( ) ) ] = true;
		client.client( ).apply_enabled_state( );
	}

	// the screen with the full game timer and Run mode, over save folders of its own. the store is the test's to open.
	struct fullgame_screen_t {
		TempFolder                m_folder{ "fullgame_store" };
		TempFolder                m_saves{ "fullgame_saves" };
		TempFolder                m_run_saves{ "fullgame_run_saves" };
		TestClient                m_client;
		FakeGame&                 m_game{ m_client.game( ) };
		Config&                   m_config{ m_client.config( ) };
		Store&                    m_store{ m_client.store( ) };
		fullgame::FullgameScreen& m_screen{ m_client.get< fullgame::FullgameScreen >( ) };

		const fullgame::menu_view_t&  m_card{ m_screen.*g_card };
		const fullgame::run_rows_t&   m_runs{ m_screen.*g_run_rows };
		const fullgame::board_view_t& m_board{ m_screen.*g_board_tab };

		~fullgame_screen_t( ) {
			m_client.stop( );
			m_store.close( );
		}

		bool start( ) {
			// the main menu isn't needed, only that it is there.
			pretend_there< menu::MenuScreen >( m_client );

			if( !start_fullgame_timer( m_client ) || !m_client.start< fullgame::FullgameScreen >( ) )
				return false;

			m_screen.*g_saves_folder     = m_saves.path( );
			m_screen.*g_run_saves_folder = m_run_saves.path( );

			return true;
		}

		// the chosen category or start, as the timer's settings have it.
		void choose( const char* setting, const char* value ) {
			m_config.set_text( m_config.find( setting ), value );
		}

		bool chose( const char* setting, const char* value ) const {
			return text_is( m_config.text( m_config.find( setting ) ), value );
		}

		// what the game was told since the last call, after the mode it is in: "run: disconnect; map sp_a1_intro1".
		std::string started( ) {
			std::string text{ m_client.client( ).mode( ) == run_mode_t::run ? "run:" : "practice:" };

			for( const std::string& command : m_game.m_commands )
				text += " " + command;

			m_game.m_commands.clear( );

			return text;
		}

		bool asks_delete( ) const {
			return m_screen.*g_asks_delete;
		}

		// its row; -1 for none.
		std::int32_t selected_run( ) const {
			return m_screen.*g_selected_run;
		}
	};
}
