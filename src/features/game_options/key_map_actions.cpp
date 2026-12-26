// everything a key can do, beside the chosen key's panel: its search and filters, putting an action on a key, and a
// new action.
#include "key_map_screen.h"

#include "screen_input.h"
#include "settings/settings_keys.h"
#include "text.h"

#include <algorithm>

namespace p2sr::game_options {
	void KeyMapScreen::publish_actions( ) {
		m_actions      = m_map.actions( place( ), static_cast< map_filter_t >( m_filter ), m_action_query );
		m_filter_focus = m_zone == zone_t::filters;

		for( std::size_t column = 0; column < action_columns; ++column ) {
			std::vector< action_view_t > rows = action_column( m_actions, column, chosen_code( ), m_action_query[ 0 ] );

			// the one that asks for a key.
			for( action_view_t& row : rows ) {
				const auto index = static_cast< std::size_t >( row.m_index );
				row.m_waiting    = m_wait == wait_t::action && index < m_actions.size( ) &&
				                m_actions[ index ].m_command == m_wait_command;
			}

			// into the lists the UI reads, which keep their size.
			m_column_counts[ column ] = std::min( rows.size( ), m_columns[ column ].size( ) );
			std::copy_n( rows.begin( ), m_column_counts[ column ], m_columns[ column ].begin( ) );
		}

		copy_text( m_list_title, list_title( ) );
		m_found_any = !m_actions.empty( ) || !m_action_query[ 0 ];

		// the focused line may be gone.
		std::size_t column{ };
		std::size_t row{ };

		if( m_zone == zone_t::actions && !find_action( column, row ) )
			enter_actions( );
	}

	// what a click in the list does now.
	std::string KeyMapScreen::list_title( ) const {
		if( m_wait == wait_t::action )
			return "Press a key for " + m_map.name_of( m_wait_command ).m_label + ", or click it above";

		if( !takes_action( ) )
			return "Everything a key can do";

		const std::string where = place( ) == map_place_t::everywhere ? "" : " " + in_place( place( ) );
		const std::string what  = m_adding ? "Pick what else " : "Pick what ";

		return what + short_key_name( chosen_code( ) ) + " does" + where;
	}

	// what the action that waits for its key does, or the one the keyboard is on; empty for neither.
	const char* KeyMapScreen::action_text( ) const noexcept {
		const bool asked   = m_wait == wait_t::action;
		const bool focused = m_zone == zone_t::actions;

		for( std::size_t index = 0; index < m_actions.size( ); ++index ) {
			const bool here = static_cast< std::int32_t >( index ) == m_action_focus;

			if( asked ? m_actions[ index ].m_command == m_wait_command : focused && here )
				return m_actions[ index ].m_description;
		}

		return "";
	}

	void KeyMapScreen::search_actions( const char* query ) {
		copy_text( m_action_query, query );
		publish( );
	}

	// Enter in the search takes the first one it found.
	void KeyMapScreen::action_field_key( std::int32_t key ) {
		field_key( key );

		const bool enter = key == ui_key::enter || key == ui_key::numpad_enter;
		if( enter && m_action_query[ 0 ] && !m_actions.empty( ) )
			click_action( 0 );
	}

	void KeyMapScreen::set_filter( std::int32_t filter ) {
		if( filter < static_cast< std::int32_t >( map_filter_t::all ) ||
		    filter > static_cast< std::int32_t >( map_filter_t::used_twice ) )
			return;

		m_filter = filter;
		publish( );
	}

	// -- putting an action on a key --

	// Add another: the next action goes beside what the key does. pressed again, it doesn't.
	void KeyMapScreen::start_adding( ) {
		m_adding = !m_adding;

		if( m_adding )
			enter_actions( );
		else
			enter_board( );

		publish( );
	}

	void KeyMapScreen::click_action( std::size_t index ) {
		if( index == m_actions.size( ) )
			new_action( );
		else if( index < m_actions.size( ) && takes_action( ) )
			put_on_key( map_action_t{ m_actions[ index ] } );
		else
			ask_key( index );
	}

	void KeyMapScreen::ask_key( std::size_t index ) {
		if( index >= m_actions.size( ) )
			return;

		m_wait_command = m_actions[ index ].m_command;
		wait_for( wait_t::action );
	}

	void KeyMapScreen::put_on_key( const map_action_t& action ) {
		const std::vector< std::int32_t >& keys = action.m_keys;

		const bool has    = std::find( keys.begin( ), keys.end( ), chosen_code( ) ) != keys.end( );
		const bool placed = m_map.face( chosen_code( ), place( ) ).m_lit && place( ) != map_place_t::everywhere;

		// nothing changes for a key that does it already; one with its own job in this place gets its usual one back.
		if( has && ( m_adding || !placed ) ) {
			m_adding = false;
			enter_board( );
			publish( );
			return;
		}

		put_on_key( action.m_command );
	}

	// instead of what the key does here, or beside it.
	void KeyMapScreen::put_on_key( const std::string& command ) {
		const bool done = m_editor.give( chosen_code( ), command, place( ), m_adding );

		m_adding = false;
		open_job( -1 );
		enter_board( );
		edited( done );
	}

	// a new action of the player's own, on the chosen key, and its editor.
	void KeyMapScreen::new_action( ) {
		const std::uint32_t action = m_editor.new_action( );

		if( action != 0 && takes_action( ) )
			put_on_key( custom_actions::action_bind( action ) );
		else
			edited( action != 0 );

		if( action != 0 )
			m_page.m_edit_action( m_page.m_context, action );
	}

	void KeyMapScreen::give_dragged( std::int32_t code ) {
		const auto index = static_cast< std::size_t >( m_dragged_action );
		if( index >= m_actions.size( ) )
			return;

		const bool done = m_editor.give( code, m_actions[ index ].m_command, place( ), false );

		select_key( code );
		edited( done );
	}

	void KeyMapScreen::select_command( const char* command ) {
		// a filter or a search could hide it.
		m_action_query[ 0 ] = '\0';
		set_filter( static_cast< std::int32_t >( map_filter_t::all ) );

		for( std::size_t index = 0; index < m_actions.size( ); ++index ) {
			const map_action_t& action = m_actions[ index ];
			if( action.m_command != command )
				continue;

			// its first key, or its line.
			if( !action.m_keys.empty( ) ) {
				select_key( action.m_keys[ 0 ] );
				return;
			}

			m_zone         = zone_t::actions;
			m_action_focus = static_cast< std::int32_t >( index );
			publish( );
			return;
		}
	}

	// -- the keyboard's line --

	bool KeyMapScreen::find_action( std::size_t& column, std::size_t& row ) const noexcept {
		for( column = 0; column < action_columns; ++column ) {
			for( row = 0; row < m_column_counts[ column ]; ++row ) {
				const action_view_t& view = m_columns[ column ][ row ];

				if( !view.m_heading && view.m_index == m_action_focus )
					return true;
			}
		}

		return false;
	}

	// the line at a place of a column, or the next one that way that isn't a heading.
	bool KeyMapScreen::focus_action( std::size_t column, std::size_t row, std::int32_t down ) {
		const std::size_t count = m_column_counts[ column ];

		while( row < count && m_columns[ column ][ row ].m_heading )
			row += static_cast< std::size_t >( down );

		// past an end, which a row under 0 is too.
		if( row >= count )
			return false;

		m_action_focus = m_columns[ column ][ row ].m_index;

		return true;
	}

	// from what the chosen key does, or the first line.
	void KeyMapScreen::enter_actions( ) {
		m_zone    = zone_t::actions;
		m_control = map_control::none;

		for( std::size_t column = 0; column < action_columns; ++column ) {
			for( std::size_t row = 0; row < m_column_counts[ column ]; ++row ) {
				if( m_columns[ column ][ row ].m_lit && focus_action( column, row, 1 ) )
					return;
			}
		}

		for( std::size_t column = 0; column < action_columns; ++column ) {
			if( focus_action( column, 0, 1 ) )
				return;
		}
	}
}
