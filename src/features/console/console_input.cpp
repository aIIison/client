#include "console.h"

#include "text.h"

#include <algorithm>
#include <cstring>

// what the player does in the console: the mouse, the keys, selections, completion and history.
namespace p2sr::console {
	// -- the mouse --

	void Console::wheel( float notches ) {
		scroll( notches * ui_mouse::wheel_lines );
	}

	void Console::release( ) {
		{
			const std::lock_guard lock{ m_mutex };
			m_drag = drag_t::none;
		}

		resize_release( );
	}

	void Console::edge_press( float y, float screen, float dp, std::int32_t button ) {
		if( button == ui_mouse::left )
			resize_press( y, screen, dp );
	}

	// the left button puts the caret under the mouse (Shift selects to it) and starts a drag; the right one pastes.
	void Console::press_field( std::int32_t field, std::optional< std::size_t > offset, std::int32_t button,
	                           bool shift ) {
		const std::lock_guard lock{ m_mutex };
		const bool            on_filter = field == 1;
		m_field                         = on_filter ? field_t::filter : field_t::input;
		m_output_focus                  = false;
		m_menu                          = false;

		// past the text there is no offset: the caret goes to the end.
		if( button == ui_mouse::right )
			m_paste = true;
		else if( button == ui_mouse::left ) {
			editor( ).place( offset.value_or( LineEditor::capacity ), shift );
			m_drag = on_filter ? drag_t::filter : drag_t::input;
		}

		++m_state_revision;
	}

	// the mouse moving over a field during a drag that started in it.
	void Console::drag_field( std::int32_t field, std::size_t offset ) {
		const std::lock_guard lock{ m_mutex };
		if( m_drag != ( field == 1 ? drag_t::filter : drag_t::input ) )
			return;

		editor( ).place( offset, true );
		++m_state_revision;
	}

	// a shown line: the left button starts a selection there (Shift extends the one there is), the right
	// one opens the menu at the mouse.
	void Console::press_row( std::size_t row, std::optional< std::size_t > offset, std::int32_t button, bool shift,
	                         std::int32_t x, std::int32_t y ) {
		const std::lock_guard lock{ m_mutex };
		m_output_focus = true;
		m_menu         = button == ui_mouse::right;

		if( button == ui_mouse::right ) {
			m_menu_x = x;
			m_menu_y = y;
		}
		else if( button == ui_mouse::left ) {
			m_shown.press( row, offset.value_or( 0 ), shift );
			m_drag = drag_t::output;
		}

		++m_state_revision;
	}

	void Console::drag_row( std::size_t row, std::size_t offset ) {
		const std::lock_guard lock{ m_mutex };

		if( m_drag == drag_t::output && m_shown.press( row, offset, true ) )
			++m_state_revision;
	}

	void Console::fold( std::size_t row, float y, float dp ) {
		const std::lock_guard lock{ m_mutex };
		if( row >= m_shown.m_count || m_folds[ row ].m_more == 0 || dp <= 0.0f )
			return;

		// the rows above it.
		const float above = ( y / dp - console_header_dp ) / console_line_dp;
		const auto  room  = static_cast< std::size_t >( std::max( above, 0.0f ) );
		m_shown.m_scroll  = fold_scroll( m_shown.m_scroll, m_folds[ row ], row, room );

		// a second click takes the first one back.
		const std::uint64_t message = m_shown.m_lines[ row ];
		const auto          at      = std::find( m_toggled.begin( ), m_toggled.end( ), message );

		if( at == m_toggled.end( ) )
			m_toggled.push_back( message );
		else
			m_toggled.erase( at );

		++m_state_revision;
	}

	// a clicked suggestion goes into the line.
	void Console::complete( std::size_t index ) {
		if( index >= m_suggestion_count )
			return;

		std::string line;
		{
			const std::lock_guard lock{ m_mutex };
			line = completed_line( typed_line( ), m_suggestions[ index ].m_name );
		}

		set_input( line.c_str( ) );
	}

	void Console::action( const char* action ) {
		const std::lock_guard lock{ m_mutex };
		m_menu = false;

		if( std::strcmp( action, "copy" ) == 0 )
			m_copy = true;
		else if( std::strcmp( action, "select_all" ) == 0 ) {
			m_shown.m_selection.select_all( );
			m_output_focus = true;
		}
		else if( std::strcmp( action, "paste" ) == 0 )
			m_paste = true;
		else if( std::strcmp( action, "clear" ) == 0 )
			m_clear = true;
		else if( std::strcmp( action, "close" ) == 0 )
			m_close = true;
		else if( std::strcmp( action, "newest" ) == 0 )
			m_shown.m_scroll = 0;

		++m_state_revision;
	}

	// -- the keys --

	// the line changed: what was browsed and completed is over.
	void Console::input_changed( ) {
		m_history.reset( );
		m_cycling  = false;
		m_selected = -1;
		++m_state_revision;
	}

	void Console::key( std::int32_t key, bool control, bool shift ) {
		const std::lock_guard lock{ m_mutex };
		m_swallow_text.store( false, std::memory_order_relaxed );

		const bool menu = m_menu;
		m_menu          = false;

		// with Ctrl.
		if( control ) {
			control_key( key, shift );
			++m_state_revision;

			return;
		}

		// Shift+Insert pastes.
		if( shift && key == ui_key::insert ) {
			m_paste = true;
			++m_state_revision;

			return;
		}

		// Escape closes the menu first.
		if( menu && key == ui_key::escape ) {
			++m_state_revision;
			return;
		}

		// the keys that edit go to the fields again, as typing does.
		if( key != ui_key::page_up && key != ui_key::page_down )
			m_output_focus = false;

		switch( key ) {
		case ui_key::enter:
		case ui_key::numpad_enter:
			submit_line( );
			break;

		case ui_key::escape:
			leave_field( );
			break;

		case ui_key::tab:
			if( m_field == field_t::input )
				cycle( shift );

			break;

		// the arrows walk the suggestions while there are any, as Tab does; otherwise they browse the
		// history.
		case ui_key::up:
		case ui_key::down:
			if( m_field != field_t::input )
				break;

			if( suggesting( ) )
				cycle( key == ui_key::up );
			else
				browse( key == ui_key::up );

			break;

		case ui_key::page_up:
			scroll_by( static_cast< std::ptrdiff_t >( page_lines ) );
			break;

		case ui_key::page_down:
			scroll_by( -static_cast< std::ptrdiff_t >( page_lines ) );
			break;

		default:
			if( !edit_key( key, shift ) )
				return;

			break;
		}

		++m_state_revision;
	}

	// the keys that move in the field or take a character out; false for any other key.
	bool Console::edit_key( std::int32_t key, bool shift ) {
		LineEditor& field = editor( );
		switch( key ) {
		case ui_key::left:
			field.left( shift );
			break;

		case ui_key::right:
			field.right( shift );
			break;

		case ui_key::home:
			field.home( shift );
			break;

		case ui_key::end:
			field.end( shift );
			break;

		case ui_key::backspace:
			if( field.backspace( ) && m_field == field_t::input )
				input_changed( );

			break;

		case ui_key::del:
			if( field.erase( ) && m_field == field_t::input )
				input_changed( );

			break;

		default:
			return false;
		}

		return true;
	}

	// the keys with Ctrl.
	void Console::control_key( std::int32_t key, bool shift ) {
		LineEditor& field = editor( );

		// Ctrl+A and Ctrl+C act on the output after a press in it, else on the field; Ctrl+C with nothing
		// selected there copies the output.
		if( key == ui_key::a && m_output_focus )
			m_shown.m_selection.select_all( );
		else if( key == ui_key::a )
			field.select_all( );
		else if( key == ui_key::c && !m_output_focus && field.selected( ) )
			copy_field( false );
		else if( key == ui_key::c )
			m_copy = true;
		else if( key == ui_key::x )
			copy_field( true );
		else if( key == ui_key::l )
			m_clear = true;
		else if( key == ui_key::v )
			m_paste = true;
		else if( key == ui_key::f )
			m_field = field_t::filter;

		// by words.
		else if( key == ui_key::left )
			field.word_left( shift );
		else if( key == ui_key::right )
			field.word_right( shift );
	}

	// Enter.
	void Console::submit_line( ) {
		// in the filter it only goes back to the line.
		if( m_field == field_t::filter ) {
			m_field = field_t::input;
			return;
		}

		// a blank line runs nothing, as in the stock console.
		if( !trim( m_input.text( ) ).empty( ) ) {
			m_pending.emplace_back( m_input.text( ) );
			m_history.add( m_input.text( ) );
			m_history_dirty = true;
		}

		m_input.clear( );
		m_draft.clear( );
		m_shown.m_scroll = 0;
		input_changed( );
	}

	// Escape: one step back at a time.
	void Console::leave_field( ) {
		if( m_field == field_t::filter ) {
			// a first Escape empties the filter, a second goes back to the line.
			if( m_filter.length( ) > 0 )
				m_filter.clear( );
			else
				m_field = field_t::input;

			m_shown.m_scroll = 0;
		}
		else if( m_cycling ) {
			m_input.set( m_cycle_prefix.c_str( ) );
			input_changed( );
		}
		else
			m_close = true;
	}

	void Console::text( const char* text ) {
		if( !text || !text[ 0 ] )
			return;

		// the console key's own character, typed as it opened or closed the console.
		const bool from_the_key = m_swallow_text.exchange( false, std::memory_order_relaxed );
		const bool key_text     = std::strcmp( text, "`" ) == 0 || std::strcmp( text, "~" ) == 0;
		if( from_the_key && key_text )
			return;

		insert( text );
	}

	// typed or pasted text goes in at the field's caret.
	void Console::insert( const char* text ) {
		const std::lock_guard lock{ m_mutex };
		m_output_focus = false;
		if( !editor( ).insert( text ) )
			return;

		if( m_field == field_t::input ) {
			input_changed( );
			return;
		}

		// the filter shows other lines now: from the newest.
		m_shown.m_scroll = 0;
		++m_state_revision;
	}

	void Console::scroll( float lines ) {
		const std::lock_guard lock{ m_mutex };

		// the wheel's delta is positive towards the user: down, to newer lines.
		scroll_by( static_cast< std::ptrdiff_t >( -lines ) );
	}

	void Console::scroll_by( std::ptrdiff_t lines ) {
		m_shown.scroll_by( lines );
		++m_state_revision;
	}

	void Console::set_input( const char* text ) {
		const std::lock_guard lock{ m_mutex };
		m_input.set( text );
		m_field = field_t::input;
		input_changed( );
	}

	void Console::set_filter( const char* text ) {
		const std::lock_guard lock{ m_mutex };
		m_filter.set( text );
		m_shown.m_scroll = 0;
		++m_state_revision;
	}

	void Console::submit( ) {
		key( ui_key::enter, false, false );
	}

	// -- selections --

	// a field's selection goes on the clipboard at the next frame, the game thread's; a cut takes it
	// out now.
	void Console::copy_field( bool cut ) {
		LineEditor& field = editor( );
		if( !field.selected( ) )
			return;

		m_clipboard     = field.selection( );
		m_put_clipboard = true;

		if( cut && field.erase_selection( ) && m_field == field_t::input )
			input_changed( );
	}

	void Console::select_output( std::size_t from_row, std::size_t from_offset, std::size_t to_row,
	                             std::size_t to_offset ) {
		const std::lock_guard lock{ m_mutex };
		m_shown.press( from_row, from_offset, false );
		m_shown.press( to_row, to_offset, true );

		m_output_focus = true;
		++m_state_revision;
	}

	void Console::select_input( std::size_t from, std::size_t to ) {
		const std::lock_guard lock{ m_mutex };
		m_field        = field_t::input;
		m_output_focus = false;
		m_input.place( from, false );
		m_input.place( to, true );
		++m_state_revision;
	}

	std::string Console::input( ) const {
		const std::lock_guard lock{ m_mutex };
		return m_input.text( );
	}

	bool Console::input_selection( std::size_t& start, std::size_t& end ) const {
		const std::lock_guard lock{ m_mutex };
		start = m_input.selection_start( );
		end   = m_input.selection_end( );

		return m_input.selected( );
	}

	// -- suggestions and history --

	// Tab: the next of all the matches (Shift+Tab the one before) goes into the line. after a command's name and a
	// space, the matches are what the command's own completion offers, or a bind's keys, once the frame has them. the
	// list stays the one for what was typed until something else is.
	void Console::cycle( bool back ) {
		if( !m_cycling ) {
			m_cycle_prefix = m_input.text( );
			m_cycling      = true;
			m_selected     = -1;
			m_first_shown  = 0;
		}

		// how many matches are there?
		const char*       prefix    = m_cycle_prefix.c_str( );
		const char*       name      = typed_name( prefix );
		const bool        arguments = completing( prefix ).m_kind != completes_t::command;
		const std::size_t total     = arguments ? argument_count( prefix ) : m_completions.total( name );

		if( total == 0 ) {
			m_cycling = false;
			return;
		}

		// the next one, and the part of the list that shows it.
		m_selected    = cycle_index( m_selected, total, back );
		m_first_shown = shown_first( m_first_shown, m_selected, suggestion_capacity );

		const auto             chosen = static_cast< std::size_t >( m_selected );
		const command_entry_t* match[ 1 ]{ };

		if( arguments )
			match[ 0 ] = &m_arguments[ chosen ];
		else
			m_completions.match( name, match, 1, chosen );

		if( !match[ 0 ] ) {
			m_cycling = false;
			return;
		}

		m_input.set( completed_line( prefix, match[ 0 ]->m_name ).c_str( ) );
		m_history.reset( );
		++m_state_revision;
	}

	std::size_t Console::argument_count( const char* typed ) const {
		return argument_list( typed ) ? m_arguments.size( ) : 0;
	}

	bool Console::argument_list( const char* typed ) const {
		return m_arguments_known && !m_arguments.empty( ) && m_arguments_for == typed;
	}

	// whether the suggestion list is up: something typed matches a command, and the line isn't one
	// browsed from the history.
	bool Console::suggesting( ) const {
		if( m_history.browsing( ) )
			return false;

		const char* typed = typed_line( );
		if( argument_list( typed ) )
			return true;

		const command_entry_t* match[ 1 ]{ };
		return m_completions.match( typed_name( typed ), match, 1 ) > 0;
	}

	// Up and Down: the history, the line typed so far kept as a draft.
	void Console::browse( bool older ) {
		if( !m_history.browsing( ) )
			m_draft = m_input.text( );

		const char* line = older ? m_history.older( ) : m_history.newer( );
		if( line )
			m_input.set( line );
		else if( !older )
			m_input.set( m_draft.c_str( ) );
		else
			return;

		m_cycling  = false;
		m_selected = -1;
		++m_state_revision;
	}
}
