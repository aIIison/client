#include "tools_part.h"

#include "game_part.h"
#include "menus_part.h"
#include "part_callbacks.h"
#include "settings/session_panel.h"
#include "settings_part.h"
#include "ui.h"
#include "viewsnaps/viewsnaps.h"

// viewsnaps, their route editor and their page (docs/viewsnaps-plan.md).
namespace p2sr {

	void ToolsPart::install_viewsnaps_pages( ) {
		// the route editor.
		viewsnaps::panel_sources_t panel{ };
		panel.m_context   = m_client;
		panel.m_ui        = &m_client->ui( );
		panel.m_viewsnaps = &m_client->get< viewsnaps::Viewsnaps >( );
		panel.m_binding   = engine_callback< &EngineBridge::key_binding >;
		panel.m_user_data = m_client->user_data( ).c_str( );

		const bool panel_installed = m_viewsnaps_panel.install( panel );

		m_client->require( panel_installed,
		                   "the viewsnap route editor couldn't start: the UI refused its document or data" );

		// the page.
		const bool page_installed = m_viewsnaps_page.install( viewsnaps_page_sources( ) );

		m_client->require( page_installed, "the Viewsnaps page couldn't start: the UI refused its document or data" );
	}

	viewsnaps::page_sources_t ToolsPart::viewsnaps_page_sources( ) {
		viewsnaps::page_sources_t sources{ };
		sources.m_context = m_client;

		// where it shows.
		sources.m_ui       = &m_client->ui( );
		sources.m_events   = &m_client->events( );
		sources.m_config   = &m_client->config( );
		sources.m_settings = &m_client->settings( ).m_settings;

		// the routes it lists, and its Edit button.
		sources.m_viewsnaps = &m_client->get< viewsnaps::Viewsnaps >( );
		sources.m_edit      = tools_part_callback< &ToolsPart::open_viewsnap_editor >;

		return sources;
	}

	bool ToolsPart::open_viewsnap_editor( ) {
		// it shows over the running game.
		if( !m_viewsnaps_panel.open( ) )
			return false;

		// close what covers the game.
		m_client->get< settings::SessionPanel >( ).close( );
		close_pause_and_settings( );

		// the player tries the route.
		m_client->menus( ).resume_game( );
		return true;
	}
}
