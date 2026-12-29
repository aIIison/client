#include "tools_part.h"

#include "clock.h"
#include "game_part.h"
#include "menus/pause_screen.h"
#include "menus_part.h"
#include "part_callbacks.h"
#include "settings_part.h"
#include "triggers/split_triggers.h"
#include "triggers/trigger_tools.h"
#include "ui.h"
#include "version.h"

// split triggers, their editor and page, and the sets the client ships.
namespace p2sr {

	// -- the shipped sets --

	// the shipped sets are copied into user data by a worker, which never touches user/.
	// newer ones are then fetched once a day, unless the setting is off.
	void ToolsPart::install_base_sets( ) {
		// where the sets come from and go to.
		const std::string core      = Client::core_folder( );
		const std::string triggers  = core + "/triggers/base";
		const std::string viewsnaps = core + "/viewsnaps/base";
		const char*       user_data = m_client->user_data( ).c_str( );

		// how to look for newer ones.
		const upstream::options_t online{ nullptr, nullptr, user_agent( ), unix_time( ), nullptr };

		// the split triggers.
		const bool update_triggers = triggers::base_updates_enabled( m_client->config( ) );
		m_base_triggers.start( triggers.c_str( ), user_data, update_triggers ? &online : nullptr );

		// the viewsnap routes; a new set is read at the next start.
		const bool update_viewsnaps = viewsnaps::base_updates_enabled( m_client->config( ) );
		m_base_viewsnaps.start( viewsnaps.c_str( ), user_data, update_viewsnaps ? &online : nullptr );
	}

	// -- the trigger editor --

	bool ToolsPart::open_trigger_editor( ) {
		// it says itself why it won't open.
		if( !m_client->get< triggers::TriggerTools >( ).edit( ) )
			return false;

		// close what covers the game.
		close_pause_and_settings( );
		m_triggers_page.close( );

		// the player walks to where a zone goes.
		m_client->menus( ).resume_game( );
		return true;
	}

	// an editor shows over the running game.
	void ToolsPart::close_pause_and_settings( ) {
		pause::PauseScreen&       pause    = m_client->get< pause::PauseScreen >( );
		settings::SettingsScreen& settings = m_client->settings( ).m_settings;

		// the pause menu.
		if( pause.showing( ) )
			pause.close( );

		// Settings.
		if( m_client->ui( ).showing( settings::SettingsScreen::screen_id ) )
			settings.close( );
	}

	// -- the Split triggers page in Settings --

	void ToolsPart::install_triggers_page( ) {
		const bool installed = m_triggers_page.install( triggers_page_sources( ) );

		m_client->require( installed, "the Split triggers page couldn't start: the UI refused its document or data" );
	}

	triggers::page_sources_t ToolsPart::triggers_page_sources( ) const {
		triggers::page_sources_t sources{ };
		sources.m_context = m_client;

		// where it shows, and the sets it lists.
		sources.m_ui        = &m_client->ui( );
		sources.m_events    = &m_client->events( );
		sources.m_settings  = &m_client->settings( ).m_settings;
		sources.m_state     = &m_client->game_state( );
		sources.m_user_data = m_client->user_data( ).c_str( );

		// its buttons.
		sources.m_edit   = tools_part_callback< &ToolsPart::open_trigger_editor >;
		sources.m_reload = component_callback< &triggers::SplitTriggers::reload >;

		return sources;
	}
}
