#include "hud_part.h"

#include "feature_table.h"
#include "game_part.h"
#include "game_state.h"
#include "menus/menu_screen.h"
#include "menus/pause_screen.h"
#include "menus/screen.h"
#include "part_callbacks.h"
#include "settings_part.h"
#include "ui.h"

#include <cstddef>
#include <cstdint>

// the HUD and its layout editor: what they read from the client.
namespace p2sr {

	namespace {
		// how every element looks; without it none shows.
		constexpr const char* element_style{ "screens/hud/hud_element.rcss" };
	}

	// -- the HUD --

	void HudPart::install_hud( ) {
		m_client->require_ui( feature_t::hud, element_style, []( Client& client ) {
			return client.hud( ).m_hud.install( services_of( client ), client.user_data( ).c_str( ) );
		} );
	}

	// -- the layout editor --

	// it moves the HUD's elements, mods' included.
	void HudPart::install_editor( ) {
		if( !m_client->feature_available( feature_t::hud ) )
			return;

		hud::HudEditor::sources_t sources{ };

		// what the editor works with.
		sources.m_ui        = &m_client->ui( );
		sources.m_events    = &m_client->events( );
		sources.m_hud       = &m_hud;
		sources.m_user_data = m_client->user_data( ).c_str( );

		const bool installed = m_hud_editor.install( sources );

		m_client->require( installed, "the HUD layout editor couldn't start: the UI refused its document or data" );

		// a button beside the HUD's switch opens it.
		settings::row_tool_t edit{ };
		edit.m_setting     = "feature_hud";
		edit.m_labels[ 0 ] = "Edit layout";
		edit.m_act         = hud_callback< &HudPart::edit_layout >;
		edit.m_context     = m_client;
		edit.m_beside      = true;

		m_client->settings( ).m_settings.set_row_tool( edit );
	}

	void HudPart::edit_layout( std::int32_t ) {
		open_hud_editor( );
	}

	bool HudPart::open_hud_editor( ) {
		if( m_hud_editor.showing( ) )
			return true;

		if( !m_client->feature_available( feature_t::hud ) )
			return false;

		close_covering_screens( );

		if( m_hud_editor.open( hud_callback< &HudPart::hud_editor_closed >, m_client ) )
			return true;

		// it didn't open, so the screens come back at once.
		hud_editor_closed( false );
		return false;
	}

	void HudPart::close_covering_screens( ) {
		Ui&                       ui       = m_client->ui( );
		pause::PauseScreen&       pause    = m_client->get< pause::PauseScreen >( );
		settings::SettingsScreen& settings = m_client->settings( ).m_settings;

		// only the main menu's document: the menu stays open for itself, or its frame check would
		// open it again at once.
		m_reopen_menu = ui.showing( menu::MenuScreen::screen_id );

		if( m_reopen_menu )
			ui.close( menu::MenuScreen::screen_id );

		// the pause menu.
		m_reopen_pause = pause.showing( );

		if( m_reopen_pause )
			pause.close( );

		for( Component* const component : m_client->components( ).in_order( ) ) {
			if( ScreenBase* const screen = component->as_screen( ) )
				screen->step_aside( );
		}

		// Settings.
		m_reopen_settings = ui.showing( settings::SettingsScreen::screen_id );

		if( m_reopen_settings )
			settings.close( );
	}

	// the screens it closed come back.
	void HudPart::hud_editor_closed( bool ) {
		// the main menu, only while the game is still at it.
		const bool at_menu = m_client->game_state( ).m_map[ 0 ] == '\0';

		if( m_reopen_menu && at_menu )
			m_client->ui( ).open( menu::MenuScreen::screen_id );

		// the pause menu, which closes itself again if the game was resumed meanwhile.
		if( m_reopen_pause )
			m_client->get< pause::PauseScreen >( ).open( );

		// Settings.
		if( m_reopen_settings )
			m_client->settings( ).m_settings.open( );

		// the screens over them.
		for( Component* const component : m_client->components( ).in_order( ) ) {
			if( ScreenBase* const screen = component->as_screen( ) )
				screen->come_back( );
		}

		m_reopen_menu     = false;
		m_reopen_pause    = false;
		m_reopen_settings = false;
	}
}
