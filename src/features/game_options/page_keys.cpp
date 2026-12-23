// the keyboard and the mouse on a page's rows: the focus, what a key does to the focused row, and going
// through the sub-sections and pages.
#include "game_options_screen.h"

#include "elements/number_steps.h"
#include "screen_input.h"

namespace p2sr::game_options {
	void GameOptionsScreen::key( std::int32_t key, bool shift, bool control ) {
		if( trial_key( key ) )
			return;

		if( key == ui_key::escape ) {
			escape( );
			return;
		}

		// a field's keys are its own, and the search lists its matches.
		if( busy( ) )
			return;

		if( control ) {
			if( key == ui_key::z && m_model.undo( ) )
				publish( );

			return;
		}

		row_key( key, shift );
	}

	// a new video mode on trial: Enter keeps it, Escape goes back.
	bool GameOptionsScreen::trial_key( std::int32_t key ) {
		const bool enter = key == ui_key::enter || key == ui_key::numpad_enter;
		if( !m_model.video_trial( ) || ( !enter && key != ui_key::escape ) )
			return false;

		if( enter )
			m_model.keep_video( );
		else
			m_model.revert_video( );

		publish( );
		return true;
	}

	// whether a field, a bar, a capture or the search has the keys.
	bool GameOptionsScreen::busy( ) const noexcept {
		if( m_editing || m_model.capturing( ) || m_values.showing( ) )
			return true;

		return m_settings->values( ).showing( ) || m_settings->places( ).showing( ) ||
		       m_settings->search( ).searching( );
	}

	void GameOptionsScreen::row_key( std::int32_t key, bool shift ) {
		switch( key ) {
		case ui_key::up:
			move_focus( -1 );
			break;

		case ui_key::down:
			move_focus( 1 );
			break;

		case ui_key::home:
			move_focus( focus_first );
			break;

		case ui_key::end:
			move_focus( focus_last );
			break;

		case ui_key::left:
		case ui_key::right:
			change( key == ui_key::left ? -1 : 1, shift );
			break;

		case ui_key::enter:
		case ui_key::numpad_enter:
		case ui_key::space:
			activate( shift );
			break;

		case ui_key::del:
			reset_focused( shift );
			break;

		case ui_key::page_up:
			turn( -1 );
			break;

		case ui_key::page_down:
			turn( 1 );
			break;

		default:
			break;
		}
	}

	// Escape ends what is open first, then leaves the page.
	void GameOptionsScreen::escape( ) {
		if( m_model.capturing( ) ) {
			m_model.cancel_capture( );
			publish( );
		}
		else if( m_values.showing( ) ) {
			m_values.close( );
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
		else {
			close( );
		}
	}

	// the page is one list: the focus goes on through its sub-sections. Up or Down first shows where it
	// is after a click or a picked sub-section, as on Settings' list.
	void GameOptionsScreen::move_focus( std::int32_t direction ) {
		const bool step = direction == 1 || direction == -1;
		if( m_focus < 0 || m_focus_shown || !step )
			m_focus = next_focus( m_model.rows( ), *m_model.row_count( ), m_page, -1, m_focus, direction );

		m_focus_shown = true;
		m_highlight   = -1;
		publish( );
	}

	// the focused row's value: a switch off (Left) or on (Right), a number or a list a step down or up
	// (a number ten with Shift).
	void GameOptionsScreen::change( std::int32_t direction, bool shift ) {
		if( m_focus < 0 || client_key( direction < 0 ? ui_key::left : ui_key::right, shift ) )
			return;

		const option_row_t* row = row_of( m_focus );
		if( !row )
			return;

		const auto option = static_cast< std::size_t >( m_focus );
		const auto kind   = static_cast< option_kind_t >( row->m_kind );
		if( kind == option_kind_t::number )
			m_model.step( option, direction * ( shift ? large_steps : 1.0 ) );
		else if( kind == option_kind_t::choice )
			m_model.step( option, direction );
		else if( row->m_on != ( direction > 0 ) )
			m_model.toggle( option );

		m_focus_shown = true;
		publish( );
	}

	// a key row loses its keys, any other goes back to its default.
	void GameOptionsScreen::reset_focused( bool shift ) {
		if( client_key( ui_key::del, shift ) )
			return;

		const auto option = static_cast< std::size_t >( m_focus );
		if( m_focus >= 0 && !m_model.clear_key( option ) )
			m_model.reset( option );

		publish( );
	}

	// -- the mouse on a row --

	void GameOptionsScreen::press_row( std::int32_t option, std::int32_t button ) {
		const bool moved = option != m_focus;
		if( moved ) {
			m_focus       = option;
			m_focus_shown = false;
		}

		// the right button opens a number's Key & conditions.
		settings::value_row_t values{ };
		if( button == 1 && m_model.value_row( static_cast< std::size_t >( option ), values ) )
			m_values.open( values );
		else if( !moved )
			return;

		publish( );
	}

	// -- Enter on the focused row --

	// a switch flips, a list opens, a key row waits for a key; Shift+Enter on a number opens Key &
	// conditions.
	void GameOptionsScreen::activate( bool shift ) {
		if( m_focus < 0 || client_key( ui_key::enter, shift ) )
			return;

		const option_row_t* row = row_of( m_focus );
		if( !row )
			return;

		const auto            option = static_cast< std::size_t >( m_focus );
		settings::value_row_t values{ };
		switch( static_cast< option_kind_t >( row->m_kind ) ) {
		case option_kind_t::toggle:
			m_model.toggle( option );
			break;

		case option_kind_t::choice:
			m_dropdown.open( m_focus );
			break;

		case option_kind_t::key:
		case option_kind_t::bound:
			m_model.begin_capture( option );
			break;

		case option_kind_t::number:
			if( shift && m_model.value_row( option, values ) )
				m_values.open( values );

			break;
		}

		m_focus_shown = true;
		publish( );
	}

	bool GameOptionsScreen::client_key( std::int32_t key, bool shift ) {
		if( m_model.client_setting( m_focus ) < 0 )
			return false;

		// Settings acts on the row, which already has the focus.
		m_focus_shown = true;
		publish( );
		m_settings->page_row_key( key, shift );

		return true;
	}

	void GameOptionsScreen::press_client( setting_id_t setting ) {
		const std::int32_t option = m_model.client_option( static_cast< std::int32_t >( setting ) );
		if( option < 0 || option == m_focus )
			return;

		m_focus       = option;
		m_focus_shown = false;
		publish( );
	}

	// -- the sub-sections and pages --

	std::int32_t GameOptionsScreen::sections_of( std::int32_t page ) const noexcept {
		std::int32_t sections{ };
		for( std::size_t index = 0; index < *m_model.section_count( ); ++index ) {
			if( m_model.sections( )[ index ].m_page == page )
				++sections;
		}

		return sections;
	}

	// the next sub-section scrolls into view; past the page's ends the next page from its first, or the
	// previous from its last, and past these pages' ends Settings' pages around them.
	void GameOptionsScreen::turn( std::int32_t direction ) {
		std::int32_t page    = m_page;
		std::int32_t section = m_settings->subsection( m_handle ) + direction;
		const bool   turned  = section < 0 || section >= sections_of( page );

		if( turned ) {
			page += direction;
			if( page < 0 || page >= static_cast< std::int32_t >( page_count ) ) {
				m_settings->turn_from( page_ids[ m_page ], direction );
				return;
			}

			if( !open( static_cast< page_t >( page ) ) )
				return;

			section = direction > 0 ? 0 : sections_of( page ) - 1;
		}

		m_highlight = -1;
		m_settings->set_subsection( m_handle, section, -1, turned );
		m_focus       = next_focus( m_model.rows( ), *m_model.row_count( ), page, section, -1, focus_first );
		m_focus_shown = true;
		publish( );
	}
}
