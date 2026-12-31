#include "settings_screen.h"

#include "callback.h"
#include "screen_input.h"
#include "text.h"

#include <cstring>

// the rows on a page with its own document and in the Session settings panel: what they show and their focus.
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

	bool SettingsScreen::show_page_rows( const char* id, const char* owner ) {
		// the page's own screen shows the rows: an added page's, or the Session settings panel's.
		const page_t* page = added_page( id );
		copy_text( m_page_screen, page ? page->m_screen : "" );
		if( id && std::strcmp( id, session_page_id ) == 0 )
			copy_text( m_page_screen, session_screen_id );

		const bool shown = m_page_model.show_page( id, owner );
		dirty( "page_rows" );
		publish_picked( m_page_model );
		return shown;
	}

	void SettingsScreen::page_entries( const char* id, std::int32_t first_section, search_add_fn_t add,
	                                   void* sink ) const {
		// the page's own numbers for a row's section and item.
		struct shifted_t {
			std::int32_t    m_first_section;
			search_add_fn_t m_add;
			void*           m_sink;

			void add( const search_entry_t& entry ) const {
				search_entry_t shifted = entry;
				shifted.m_section_index += m_first_section;
				shifted.m_item += page_row_base;
				m_add( m_sink, shifted );
			}
		};

		shifted_t shifted{ first_section, add, sink };
		m_page_model.search_entries( id, member_callback< &shifted_t::add >, &shifted );
	}

	std::int32_t SettingsScreen::page_section_count( const char* id ) const {
		return static_cast< std::int32_t >( m_page_model.sections_of_page( id ) );
	}

	bool SettingsScreen::show_page_row( ui_model_t model, const char* id, std::int32_t section, std::int32_t item ) {
		if( !page_row( item ) || !show_page( id ) )
			return false;

		// an Advanced row over it opens, and the page scrolls there.
		const auto setting = static_cast< setting_id_t >( item - page_row_base );
		show_page_rows( id );
		m_page_model.reveal( setting );
		set_subsection( model, section, item, true );

		highlight_page_row( setting );
		dirty( "page_rows" );

		return true;
	}

	bool SettingsScreen::show_page_entry( ui_model_t model, const char* id, std::int32_t section, std::int32_t item ) {
		if( page_row( item ) )
			return show_page_row( model, id, section, item );

		if( !show_page( id ) )
			return false;

		set_subsection( model, section, item, true );
		return true;
	}

	void SettingsScreen::hold_page_rows( ) {
		m_page_settling = true;
		m_page_hold     = 2;

		dirty( "page_settling" );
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
		publish_picked( m_page_model );
	}

	void SettingsScreen::highlight_page_row( setting_id_t setting ) {
		// the list's own highlight is the list's while it shows.
		const std::int32_t highlight = setting == invalid_setting ? -1 : static_cast< std::int32_t >( setting );
		if( m_ui.showing( screen_id ) || m_highlight == highlight )
			return;

		m_highlight = highlight;
		dirty( "highlight" );
		if( m_highlight >= 0 )
			focus_page_row( setting, false );
	}

	void SettingsScreen::take_highlight( ) {
		if( m_highlight < 0 )
			return;

		m_highlight = -1;
		dirty( "highlight" );
	}

	bool SettingsScreen::move_page_focus( std::int32_t direction ) {
		if( !m_page_model.move_focus( direction ) )
			return false;

		dirty( "page_rows" );
		publish_picked( m_page_model );
		return true;
	}

	bool SettingsScreen::page_focus_edge( std::int32_t direction ) {
		if( !m_page_model.focus_edge( direction ) )
			return false;

		dirty( "page_rows" );
		publish_picked( m_page_model );
		return true;
	}

	void SettingsScreen::focus_page_section( std::int32_t section ) {
		if( section < 0 || !m_page_model.focus_section( static_cast< std::size_t >( section ) ) )
			return;

		dirty( "page_rows" );
		publish_picked( m_page_model );
	}

	void SettingsScreen::hover_row( setting_id_t setting ) {
		if( m_page_hover )
			m_page_hover( m_page_hover_context, setting );

		// what is open over the rows keeps its row picked.
		SettingsModel& model = shown_model( );
		if( model.focused( ) == setting || rows_covered( ) || m_dropdown.showing( ) || m_menu.showing( ) )
			return;

		// the keyboard's row was kept in view until now.
		if( model.showing_focus( ) )
			dirty( &model == &m_page_model ? "page_rows" : "rows" );

		// the keys and the wheel change it once it is pressed.
		take_row( invalid_setting );
		m_passed = setting;

		// a page's own row: that page's focus moves there too.
		model.set_focus( setting, false );
		if( &model == &m_page_model && m_page_press )
			m_page_press( m_page_press_context, setting );

		publish_picked( model );
	}

	bool SettingsScreen::page_row_key( std::int32_t key, bool shift ) {
		const setting_id_t setting = m_page_model.focused( );
		if( setting == invalid_setting )
			return false;

		if( passed_over( m_page_model, key ) )
			return true;

		// the page moved the focus there with its keys, so it shows.
		m_page_model.set_focus( setting, true );
		if( row_action( m_page_model, key, shift ) )
			publish( );

		return true;
	}

	// -- the keys --

	bool SettingsScreen::own_page_key( ui_model_t model, const char* id, std::int32_t key, bool shift, bool control ) {
		// a text field's keys are its own, but for Escape. the open colour picker takes every key.
		const bool field = take_field_key( key );
		if( key == ui_key::escape )
			return m_colours.showing( ) || close_innermost( );

		if( field || rows_covered( ) || match_key( key ) )
			return true;

		if( control ) {
			if( key == ui_key::z )
				on_undo( );

			return true;
		}

		take_highlight( );

		switch( key ) {
		case ui_key::up:
		case ui_key::down:
			move_page_focus( key == ui_key::up ? -1 : 1 );
			return true;

		case ui_key::home:
		case ui_key::end:
			page_focus_edge( key == ui_key::home ? -1 : 1 );
			return true;

		case ui_key::page_up:
		case ui_key::page_down:
			turn_page_section( model, id, key == ui_key::page_up ? -1 : 1 );
			return true;

		case ui_key::left:
		case ui_key::right:
		case ui_key::enter:
		case ui_key::numpad_enter:
		case ui_key::space:
			// with no row focused yet, the first one is.
			if( !page_row_key( key, shift ) )
				page_focus_edge( -1 );

			return true;

		default:
			page_row_key( key, shift );
			return true;
		}
	}

	// the next section scrolls into view; past the page's ends, the page before or after shows.
	void SettingsScreen::turn_page_section( ui_model_t model, const char* id, std::int32_t direction ) {
		const page_t*      page = added_page( id );
		const std::int32_t next = subsection( model ) + direction;

		if( !page || next < 0 || next >= page->m_sections ) {
			turn_from( id, direction );
			return;
		}

		set_subsection( model, next );
		focus_page_section( next );
	}
}
