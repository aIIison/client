#include "boards/boards.h"
#include "bridge/engine_bridge.h"
#include "challenge_mode/cm_finish_screen.h"
#include "challenge_mode/cm_screen.h"
#include "client.h"
#include "client_callbacks.h"
#include "clock.h"
#include "console.h"
#include "coop/coop_lobby_screen.h"
#include "demos/demos_screen.h"
#include "fullgame/fullgame_screen.h"
#include "game_display.h"
#include "game_menu.h"
#include "menu_screen.h"
#include "player_card.h"
#include "practice/practice_screen.h"
#include "settings/open_settings.h"
#include "workshop/workshop_screen.h"

#include <cstdint>
#include <string>
#include <string_view>

// what the main menu asks of the client: its entries, the chamber to resume, and its console command.
namespace p2sr::menu {
	namespace {
		// p2sr_menu: the chamber the main menu resumes (tests/game/menu_board_pb.cfg).
		void menu_command( const sdk::CCommand& ) {
			const MenuScreen&  menu = g_client.get< MenuScreen >( );
			const menu_view_t& view = menu.view( );

			const char* state        = menu.showing( ) ? "open" : "closed";
			const char* continue_map = view.m_has_continue ? view.m_continue_map : "none";

			console_print( "[p2sr] main menu: %s, continue %s, PB %s, WR %s, gap %s, rank %s\n", state,
			               continue_map, view.m_pb, view.m_world_record, view.m_gap,
			               view.m_rank[ 0 ] ? view.m_rank : "none" );
		}
	}

	// it shows whenever the game is at its own menu, which hide_stock_menu keeps from drawing.
	void MenuScreen::install( ) {
		if( const std::string problem = get< GameDisplay >( ).ui_problem( document ); !problem.empty( ) ) {
			fail( problem );
			return;
		}

		sources_t sources{ };

		// what the menu works with.
		sources.m_ui      = &ui( );
		sources.m_store   = &store( );
		sources.m_config  = &config( );
		sources.m_events  = &events( );
		sources.m_actions = client_actions( );

		sources.m_workshop    = true;
		sources.m_player_card = &get< PlayerCard >( );
		sources.m_pictures    = &m_pictures;

		// a friend's coop invite, kept by the coop lobby.
		sources.m_invite_card = &get< coop_lobby::CoopLobbyScreen >( ).invite_card( );

		if( !install( sources ) )
			fail( "the UI refused its document or data" );
	}

	// the client starts before the engine, whose place tells where the game's pictures are.
	void MenuScreen::first_frame( ) {
		m_pictures.start( Client::game_root( ) + "/portal2", static_cast< std::uint32_t >( unix_time( ) ) );

		game( ).add_command( "p2sr_menu", "Print the main menu's Continue card and recent PBs.", &menu_command );
	}

	menu_actions_t MenuScreen::client_actions( ) const {
		menu_actions_t actions{ };
		actions.m_context = &client( );

		// the menu's entries.
		actions.m_open     = component_callback< &menu::MenuScreen::open_screen >;
		actions.m_set_mode = member_callback< &Client::set_mode >;
		actions.m_quit     = component_callback< &menu::GameMenu::quit_game >;

		// the chamber to resume, with its WR, gap and rank.
		actions.m_resume         = component_callback< &cm::CmScreen::play_chamber >;
		actions.m_board          = component_callback< &boards::Boards::peek >;
		actions.m_board_revision = component_callback< &boards::Boards::revision >;
		actions.m_board_pending  = component_callback< &MenuScreen::board_pending >;

		return actions;
	}

	bool MenuScreen::open_screen( const char* screen ) {
		const std::string_view wanted = screen;

		// every screen but Practice starts sessions that go back to the browser.
		if( wanted != practice::PracticeScreen::screen_id )
			get< cm::CmFinishScreen >( ).set_chamber_list( cm::chamber_list_t::browser );

		// open the one it names.
		if( wanted == settings::SettingsScreen::screen_id )
			return get< settings::OpenSettings >( ).open( );

		if( wanted == cm::CmScreen::screen_id )
			return get< cm::CmScreen >( ).open( );

		if( wanted == fullgame::FullgameScreen::screen_id )
			return get< fullgame::FullgameScreen >( ).open( );

		if( wanted == practice::PracticeScreen::screen_id )
			return get< practice::PracticeScreen >( ).open( );

		if( wanted == workshop::WorkshopScreen::screen_id )
			return get< workshop::WorkshopScreen >( ).open( );

		if( wanted == demos::DemosScreen::screen_id )
			return get< demos::DemosScreen >( ).open( );

		if( wanted == coop_lobby::CoopLobbyScreen::screen_id )
			return get< coop_lobby::CoopLobbyScreen >( ).open( );

		return false;
	}

	bool MenuScreen::board_pending( const char* map ) const {
		return get< boards::Boards >( ).pending( map );
	}
}
