// the client's rows on a game page and in the Session settings panel: what they show and their focus.
#include "settings_screen.h"

#include "screen_input.h"
#include "text.h"

#include <cstring>

namespace p2sr::settings {
	void SettingsScreen::publish_page_rows( ) {
		if( !page_shown( ) )
			return;
		if( m_handle == invalid_model )
			return;

		m_page_model.rebuild( );
		dirty( "page_rows" );
	}

	SettingsModel& SettingsScreen::shown_model( ) noexcept {
		return page_shown( ) ? m_page_model : m_model;
	}

	bool SettingsScreen::page_shown( ) const {
		return m_page_screen[ 0 ] && m_ui.showing( m_page_screen );
	}

	bool SettingsScreen::show_page_rows( const char* id, const page_slot_t* slots, std::size_t count,
	                                     const char* owner ) {
		// the page's own screen shows the rows: an added page's, or the Session settings panel's.
		const page_t* page = added_page( id );
		copy_text( m_page_screen, page ? page->m_screen : "" );
		if( id && std::strcmp( id, session_page_id ) == 0 )
			copy_text( m_page_screen, session_screen_id );

		m_page_model.set_page_slots( slots, count );
		const bool shown = m_page_model.show_page( id, owner );
		dirty( "page_rows" );
		return shown;
	}

	void SettingsScreen::page_entries( const char* id, search_add_fn_t add, void* sink ) const {
		m_page_model.search_entries( id, add, sink );
	}

	void SettingsScreen::hold_page_rows( std::int32_t kept ) {
		m_page_settling = true;
		m_page_hold     = 2;
		m_page_kept     = kept;

		dirty( "page_settling" );
		dirty( "page_kept" );
	}

	void SettingsScreen::settle_page_rows( ) {
		if( !m_page_settling || --m_page_hold > 0 )
			return;

		m_page_settling = false;
		dirty( "page_settling" );
	}

	void SettingsScreen::focus_page_row( setting_id_t setting, bool shown ) {
		const bool ring = shown && setting != invalid_setting;
		if( m_page_model.focused( ) == setting && m_page_model.showing_focus( ) == ring )
			return;

		m_page_model.set_focus( setting, shown );
		dirty( "page_rows" );
	}

	void SettingsScreen::highlight_page_row( setting_id_t setting ) {
		// the list's own highlight is the list's while it shows.
		const std::int32_t highlight = setting == invalid_setting ? -1 : static_cast< std::int32_t >( setting );
		if( m_ui.showing( screen_id ) || m_highlight == highlight )
			return;

		m_highlight = highlight;
		dirty( "highlight" );
	}

	bool SettingsScreen::move_page_focus( std::int32_t direction ) {
		if( !m_page_model.move_focus( direction ) )
			return false;

		dirty( "page_rows" );
		return true;
	}

	bool SettingsScreen::page_focus_edge( std::int32_t direction ) {
		if( !m_page_model.focus_edge( direction ) )
			return false;

		dirty( "page_rows" );
		return true;
	}

	bool SettingsScreen::page_row_key( std::int32_t key, bool shift ) {
		// the page moved the focus there with its keys, so it shows.
		const setting_id_t setting = m_page_model.focused( );
		if( setting == invalid_setting )
			return false;

		m_page_model.set_focus( setting, true );
		if( row_action( m_page_model, key, shift ) )
			publish( );

		return true;
	}
}
