#include "hud_editor.h"

#include "callback.h"
#include "client.h"
#include "client_callbacks.h"
#include "components.h"
#include "game_state.h"
#include "menus/menu_screen.h"
#include "menus/pause_screen.h"
#include "menus/screen.h"
#include "settings/open_settings.h"
#include "ui.h"

#include <cstdint>

// the layout editor in the client: the button beside the HUD's switch, and the screens that make room for it.
namespace p2sr::hud {
	// it moves the HUD's elements, mods' included.
	void HudEditor::install( ) {
		Hud& hud = get< Hud >( );

		if( !hud.works( ) )
			return;

		sources_t sources{ };

		// what the editor works with.
		sources.m_ui        = &ui( );
		sources.m_events    = &events( );
		sources.m_hud       = &hud;
		sources.m_user_data = client( ).user_data( ).c_str( );

		if( !install( sources ) ) {
			fail( "the UI refused its document or data" );
			return;
		}

		settings::row_tool_t edit{ };
		edit.m_setting     = "feature_hud";
		edit.m_labels[ 0 ] = "Edit layout";
		edit.m_act         = component_callback< &HudEditor::press_edit >;
		edit.m_context     = &client( );
		edit.m_beside      = true;

		get< settings::OpenSettings >( ).screen( ).set_row_tool( edit );
	}

	void HudEditor::press_edit( std::int32_t ) {
		edit_layout( );
	}

	bool HudEditor::edit_layout( ) {
		if( showing( ) )
			return true;

		if( !works( ) )
			return false;

		close_covering_screens( );

		if( open( member_callback< &HudEditor::open_covered_screens >, this ) )
			return true;

		// it didn't open, so the screens come back at once.
		open_covered_screens( false );
		return false;
	}

	void HudEditor::close_covering_screens( ) {
		Ui&                       screens  = ui( );
		pause::PauseScreen&       pause    = get< pause::PauseScreen >( );
		settings::SettingsScreen& settings = get< settings::OpenSettings >( ).screen( );

		// only the main menu's document: the menu stays open for itself, or its frame check would
		// open it again at once.
		m_reopen_menu = screens.showing( menu::MenuScreen::screen_id );

		if( m_reopen_menu )
			screens.close( menu::MenuScreen::screen_id );

		// the pause menu.
		m_reopen_pause = pause.showing( );

		if( m_reopen_pause )
			pause.close( );

		for( Component* const component : client( ).components( ).in_order( ) ) {
			if( ScreenBase* const screen = component->as_screen( ) )
				screen->step_aside( );
		}

		// Settings.
		m_reopen_settings = screens.showing( settings::SettingsScreen::screen_id );

		if( m_reopen_settings )
			settings.close( );
	}

	// the screens it closed come back.
	void HudEditor::open_covered_screens( bool ) {
		// the main menu, only while the game is still at it.
		const bool at_menu = client( ).game_state( ).m_map[ 0 ] == '\0';

		if( m_reopen_menu && at_menu )
			ui( ).open( menu::MenuScreen::screen_id );

		// the pause menu, which closes itself again if the game was resumed meanwhile.
		if( m_reopen_pause )
			get< pause::PauseScreen >( ).open( );

		// Settings.
		if( m_reopen_settings )
			get< settings::OpenSettings >( ).screen( ).open( );

		// the screens over them.
		for( Component* const component : client( ).components( ).in_order( ) ) {
			if( ScreenBase* const screen = component->as_screen( ) )
				screen->come_back( );
		}

		m_reopen_menu     = false;
		m_reopen_pause    = false;
		m_reopen_settings = false;
	}
}
