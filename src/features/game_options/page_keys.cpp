// the keyboard and the mouse on Keys & mouse: the focus, which goes from the key rows on to Settings' own, what a key
// does to the focused row, and going through the sections and pages.
#include "game_options_screen.h"

#include "screen_input.h"

namespace p2sr::game_options {
	void GameOptionsScreen::key( std::int32_t key, bool shift, bool control ) {
		if( key == ui_key::escape ) {
			escape( );
			return;
		}

		// a field's keys are its own, and so are the search's.
		if( m_settings->take_field_key( key ) || busy( ) || m_settings->match_key( key ) )
			return;

		// the picture has its own keys.
		if( map_shown( ) && m_key_map.key( key, shift, control ) )
			return;

		if( control ) {
			if( key == ui_key::z && ( m_undo_shown || m_model.can_undo( ) ) )
				on_undo( );

			return;
		}

		row_key( key, shift );
	}

	// whether a bar or a capture has the keys.
	bool GameOptionsScreen::busy( ) const noexcept {
		return m_model.capturing( ) || m_settings->values( ).showing( ) || m_settings->places( ).showing( );
	}

	// Escape ends what is open first, then leaves the page.
	void GameOptionsScreen::escape( ) {
		if( m_model.capturing( ) ) {
			m_model.cancel_capture( );
			publish( );
		}
		else if( m_settings->values( ).showing( ) ) {
			m_settings->values( ).close( );
		}
		else if( m_settings->places( ).showing( ) ) {
			m_settings->places( ).close( );
		}
		else if( m_settings->search( ).searching( ) ) {
			m_settings->end_search( );
		}
		else if( map_shown( ) && m_key_map.escape( ) ) {
			return;
		}
		else if( !m_owners.m_actions_escape || !m_owners.m_actions_escape( m_owners.m_context ) ) {
			close( );
		}
	}

	void GameOptionsScreen::row_key( std::int32_t key, bool shift ) {
		take_highlight( );

		switch( key ) {
		case ui_key::up:
		case ui_key::down:
			move_focus( key == ui_key::up ? -1 : 1 );
			return;

		case ui_key::home:
		case ui_key::end:
			focus_edge( key == ui_key::end );
			return;

		case ui_key::page_up:
		case ui_key::page_down:
			turn( key == ui_key::page_up ? -1 : 1 );
			return;

		default:
			break;
		}

		// the others act on the focused row: Settings on its own.
		if( settings_focused( ) ) {
			m_settings->page_row_key( key, shift );
			return;
		}

		if( m_focus < 0 )
			return;

		if( key == ui_key::enter || key == ui_key::numpad_enter || key == ui_key::space )
			m_model.begin_capture( static_cast< std::size_t >( m_focus ) );
		else if( key == ui_key::del )
			clear_focused( );
		else
			return;

		m_focus_shown = true;
		publish( );
	}

	// a key row loses its keys; one without any goes back to the game's.
	void GameOptionsScreen::clear_focused( ) {
		const auto option = static_cast< std::size_t >( m_focus );
		m_settings->forget_page_undo( );
		if( !m_model.clear_key( option ) )
			m_model.reset( option );
	}

	// -- the focus --

	bool GameOptionsScreen::settings_focused( ) const noexcept {
		return m_settings->page_model( ).focused( ) != invalid_setting;
	}

	// the keys go on from the row the search opened: one of Settings' own, or a key row.
	void GameOptionsScreen::take_highlight( ) {
		m_settings->take_highlight( );
		if( m_highlight < 0 )
			return;

		m_focus       = m_highlight;
		m_focus_shown = true;
		m_highlight   = -1;
		publish( );
	}

	// the page is one list. Up or Down first shows where the focus is after a click or a picked section, as on
	// Settings' list.
	void GameOptionsScreen::move_focus( std::int32_t direction ) {
		// on Settings' rows, and back up from the first of them.
		if( settings_focused( ) ) {
			if( m_settings->move_page_focus( direction ) || direction > 0 || m_map_view )
				return;

			m_settings->focus_page_row( invalid_setting, false );
			m_focus = -1;
		}

		// the picture has the keys, so the list starts with the settings.
		if( m_map_view ) {
			m_settings->page_focus_edge( -direction );
			return;
		}

		const std::int32_t before = m_focus;
		if( m_focus < 0 || m_focus_shown )
			m_focus = next_focus( m_model.rows( ), *m_model.row_count( ), m_focus, direction );

		// past the last key row.
		if( m_focus_shown && m_focus == before && direction > 0 ) {
			m_focus = -1;
			m_settings->page_focus_edge( -1 );
		}

		m_focus_shown = true;
		publish( );
	}

	void GameOptionsScreen::focus_edge( bool last ) {
		m_focus_shown = true;
		m_focus       = -1;

		if( last )
			m_settings->page_focus_edge( 1 );
		else if( m_map_view )
			m_settings->page_focus_edge( -1 );
		else
			focus_section( key_section );

		publish( );
	}

	// a section's first row; the custom actions have none.
	void GameOptionsScreen::focus_section( std::int32_t section ) {
		// the custom actions may have changed on their own section since.
		if( section == key_section )
			m_model.relist( );

		const std::size_t count = *m_model.row_count( );
		m_highlight             = -1;
		m_settings->highlight_page_row( invalid_setting );

		const bool rows = section == key_section && !m_map_view;
		m_focus         = rows ? next_focus( m_model.rows( ), count, -1, focus_first ) : -1;

		m_settings->focus_page_row( invalid_setting, false );
		if( section != key_section )
			m_settings->focus_page_section( section - first_settings_section );
	}

	// -- the mouse on a row --

	void GameOptionsScreen::press_row( std::int32_t option ) {
		if( option == m_focus )
			return;

		// the keys go on from here, not from the row the search opened.
		if( m_highlight != option )
			m_highlight = -1;

		m_settings->highlight_page_row( invalid_setting );
		m_settings->focus_page_row( invalid_setting, false );
		m_focus       = option;
		m_focus_shown = false;
		publish( );
	}

	void GameOptionsScreen::press_settings_row( setting_id_t ) {
		if( m_focus < 0 && m_highlight < 0 )
			return;

		m_highlight   = -1;
		m_focus       = -1;
		m_focus_shown = false;
		publish( );
	}

	// -- the sections and pages --

	// the next section scrolls into view; past the page's ends Settings' pages around it.
	void GameOptionsScreen::turn( std::int32_t direction ) {
		const std::int32_t section = m_settings->subsection( m_handle ) + direction;
		if( section < 0 || section > action_section( ) ) {
			m_settings->turn_from( page_id, direction );
			return;
		}

		m_settings->set_subsection( m_handle, section );
		focus_section( section );
		m_focus_shown = true;
		publish( );
	}
}
