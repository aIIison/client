#include "menus_part.h"

#include "challenge_mode/cm_finish_screen.h"
#include "challenge_mode/cm_screen.h"
#include "config.h"
#include "console/console.h"
#include "coop/coop_lobby_screen.h"
#include "demos/demos_screen.h"
#include "feature_table.h"
#include "fullgame/fullgame.h"
#include "fullgame/fullgame_screen.h"
#include "menus/pause_screen.h"
#include "part_callbacks.h"
#include "pause_takeover.h"
#include "practice/practice_screen.h"
#include "run/preflight_screen.h"
#include "run_part.h"
#include "settings/open_settings.h"
#include "settings/settings_screen.h"
#include "settings_part.h"
#include "ui.h"
#include "ui_backend.h"
#include "workshop/workshop_finish.h"
#include "workshop/workshop_screen.h"

#include <string_view>

// what every menu asks of the game.
namespace p2sr {
	bool MenusPart::resume_game( ) {
		return m_client->run_command( "gameui_hide" );
	}

	// pauses as the stock scoreboard does (docs/re/frontend.md). without the takeover the stock
	// pause menu would open over the client's panel, so then the game runs on.
	bool MenusPart::pause_game( ) {
		if( !m_client->get< PauseTakeover >( ).hooked( ) )
			return false;

		return m_client->run_command( "gameui_activate" );
	}

	void MenusPart::close_menus( ) {
		pause::PauseScreen& pause = m_client->get< pause::PauseScreen >( );

		if( pause.showing( ) )
			pause.close( );

		if( m_client->ui( ).showing( settings::SettingsScreen::screen_id ) )
			m_client->settings( ).m_settings.close( );
	}

	bool MenusPart::leave_map( ) {
		// by choice: the main menu after it, not the coop lobby.
		m_client->get< coop_lobby::CoopLobbyScreen >( ).note_left( );

		return m_client->run_command( "disconnect" );
	}

	bool MenusPart::quit_game( ) {
		// the settings go first, should the game end before the shutdown runs.
		m_client->config( ).save( );

		return m_client->run_command( "quit" );
	}

	bool MenusPart::open_screen( const char* screen ) {
		const std::string_view wanted = screen;

		// every screen but Practice starts sessions that go back to the browser.
		if( wanted != practice::PracticeScreen::screen_id )
			m_client->get< cm::CmFinishScreen >( ).set_chamber_list( cm::chamber_list_t::browser );

		// open the one it names.
		if( wanted == settings::SettingsScreen::screen_id )
			return m_client->get< settings::OpenSettings >( ).open( );

		if( wanted == cm::CmScreen::screen_id )
			return m_client->get< cm::CmScreen >( ).open( );

		if( wanted == fullgame::FullgameScreen::screen_id )
			return m_client->get< fullgame::FullgameScreen >( ).open( );

		if( wanted == practice::PracticeScreen::screen_id )
			return m_client->get< practice::PracticeScreen >( ).open( );

		if( wanted == workshop::WorkshopScreen::screen_id )
			return m_client->get< workshop::WorkshopScreen >( ).open( );

		if( wanted == demos::DemosScreen::screen_id )
			return m_client->get< demos::DemosScreen >( ).open( );

		if( wanted == coop_lobby::CoopLobbyScreen::screen_id )
			return m_client->get< coop_lobby::CoopLobbyScreen >( ).open( );

		return false;
	}

	void MenusPart::play_in_run_mode( ) {
		m_client->set_mode( run_mode_t::run );
	}

	bool MenusPart::in_run_mode( ) const {
		return m_client->mode( ) == run_mode_t::run;
	}

	// as a reset, as the Restart key ends it. the new run may start on the map the old one is on, which is no map change
	// for the timer, so it would carry on.
	bool MenusPart::end_run_after( bool started ) {
		if( started )
			m_client->get< fullgame::Timer >( ).reset_run( );

		return started;
	}

	bool MenusPart::online_coop( ) const {
		const game_state_t& state = m_client->game_state( );

		return state.m_coop_role != coop_role_t::none && !state.m_splitscreen;
	}

	bool MenusPart::online_host( ) const {
		const game_state_t& state = m_client->game_state( );
		return state.m_coop_role == coop_role_t::host && !state.m_splitscreen;
	}

	void MenusPart::pause_behind( pause_actions_t& actions ) const {
		actions.m_context = m_client;
		actions.m_pause   = menus_callback< &MenusPart::pause_game >;
		actions.m_resume  = menus_callback< &MenusPart::resume_game >;
		actions.m_paused  = component_callback< &PauseTakeover::game_ui_visible >;
	}

	bool MenusPart::over_pause( ) const {
		return m_client->get< pause::PauseScreen >( ).showing( ) || m_client->get< PauseTakeover >( ).game_ui_visible( );
	}

	bool MenusPart::panel_holds_pause( ) const {
		return m_client->get< cm::CmFinishScreen >( ).holding( ) || m_client->get< workshop::FinishScreen >( ).holding( ) ||
		       m_client->get< preflight::PreflightScreen >( ).holding_game( );
	}

	const char* MenusPart::pause_cause( ) const {
		if( m_client->get< pause::PauseScreen >( ).showing( ) )
			return "the pause menu";

		if( m_client->get< console::Console >( ).holding_pause( ) )
			return "the console";

		if( panel_holds_pause( ) )
			return "a client panel";

		return m_client->get< PauseTakeover >( ).game_ui_visible( ) ? "the game's own menu or console" : nullptr;
	}

	bool MenusPart::screen_up( ) const noexcept {
		return UiBackend::instance( ).wants_input( ) || m_client->get< PauseTakeover >( ).game_ui_visible( );
	}
}
