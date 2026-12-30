#include "game_menu.h"

#include "callback.h"
#include "challenge_mode/cm_finish_screen.h"
#include "client.h"
#include "client_callbacks.h"
#include "console/console.h"
#include "coop/coop_lobby_screen.h"
#include "pause_screen.h"
#include "pause_takeover.h"
#include "run/preflight_screen.h"
#include "settings/open_settings.h"
#include "settings/settings_screen.h"
#include "ui_backend.h"
#include "workshop/workshop_finish.h"

namespace p2sr::menu {
	GameMenu::GameMenu( ) : SelfAdding{ "game_menu", stage_t::menus } {
	}

	bool GameMenu::resume_game( ) {
		return client( ).run_command( "gameui_hide" );
	}

	// pauses as the stock scoreboard does (docs/re/frontend.md). without the takeover the stock
	// pause menu would open over the client's panel, so then the game runs on.
	bool GameMenu::pause_game( ) {
		if( !get< PauseTakeover >( ).hooked( ) )
			return false;

		return client( ).run_command( "gameui_activate" );
	}

	void GameMenu::close_menus( ) {
		pause::PauseScreen& pause = get< pause::PauseScreen >( );

		if( pause.showing( ) )
			pause.close( );

		if( ui( ).showing( settings::SettingsScreen::screen_id ) )
			get< settings::OpenSettings >( ).screen( ).close( );
	}

	bool GameMenu::leave_map( ) {
		// by choice: the main menu after it, not the coop lobby.
		get< coop_lobby::CoopLobbyScreen >( ).note_left( );

		return client( ).run_command( "disconnect" );
	}

	bool GameMenu::quit_game( ) {
		// the settings go first, should the game end before the shutdown runs.
		config( ).save( );

		return client( ).run_command( "quit" );
	}

	void GameMenu::pause_behind( pause_actions_t& actions ) const {
		actions.m_context = &client( );
		actions.m_pause   = component_callback< &GameMenu::pause_game >;
		actions.m_resume  = component_callback< &GameMenu::resume_game >;
		actions.m_paused  = component_callback< &PauseTakeover::game_ui_visible >;
	}

	bool GameMenu::over_pause( ) const {
		return get< pause::PauseScreen >( ).showing( ) || get< PauseTakeover >( ).game_ui_visible( );
	}

	bool GameMenu::panel_holds_pause( ) const {
		return get< cm::CmFinishScreen >( ).holding( ) || get< workshop::FinishScreen >( ).holding( ) ||
		       get< preflight::PreflightScreen >( ).holding_game( );
	}

	const char* GameMenu::pause_cause( ) const {
		if( get< pause::PauseScreen >( ).showing( ) )
			return "the pause menu";

		if( get< console::Console >( ).holding_pause( ) )
			return "the console";

		if( panel_holds_pause( ) )
			return "a client panel";

		return get< PauseTakeover >( ).game_ui_visible( ) ? "the game's own menu or console" : nullptr;
	}

	bool GameMenu::screen_up( ) const noexcept {
		return UiBackend::instance( ).wants_input( ) || get< PauseTakeover >( ).game_ui_visible( );
	}
}
