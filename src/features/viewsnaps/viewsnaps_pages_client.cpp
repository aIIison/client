#include "bridge/engine_bridge.h"
#include "client.h"
#include "client_callbacks.h"
#include "menus/game_menu.h"
#include "settings/open_settings.h"
#include "settings/session_panel.h"
#include "viewsnaps.h"
#include "viewsnaps_page.h"
#include "viewsnaps_panel.h"

// what the viewsnaps' route editor and their page in Settings ask of the client (docs/viewsnaps-plan.md).
namespace p2sr::viewsnaps {

	// -- the route editor --

	void ViewsnapsPanel::install( ) {
		panel_sources_t sources{ };
		sources.m_context   = &client( );
		sources.m_ui        = &ui( );
		sources.m_viewsnaps = &get< Viewsnaps >( );
		sources.m_binding   = engine_callback< &EngineBridge::key_binding >;
		sources.m_user_data = client( ).user_data( ).c_str( );

		if( !install( sources ) )
			fail( "the UI refused its document or data" );
	}

	bool ViewsnapsPanel::open_in_level( ) {
		if( !open( ) )
			return false;

		// what covers the game goes.
		get< settings::SessionPanel >( ).close( );
		get< menu::GameMenu >( ).close_menus( );
		get< menu::GameMenu >( ).resume_game( );

		return true;
	}

	// -- the page --

	void ViewsnapsPage::install( ) {
		page_sources_t sources{ };
		sources.m_context = &client( );

		// where it shows.
		sources.m_ui       = &ui( );
		sources.m_events   = &events( );
		sources.m_config   = &config( );
		sources.m_settings = &get< settings::OpenSettings >( ).screen( );

		// the routes it lists, and its Edit button.
		sources.m_viewsnaps = &get< Viewsnaps >( );
		sources.m_edit      = component_callback< &ViewsnapsPanel::open_in_level >;

		if( !install( sources ) )
			fail( "the UI refused its document or data" );
	}
}
