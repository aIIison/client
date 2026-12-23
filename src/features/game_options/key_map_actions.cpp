// everything a key can do, beside the chosen key's panel: its filters, picking from it, and a new action.
#include "key_map_screen.h"

#include "settings/settings_keys.h"
#include "text.h"

#include <algorithm>

namespace p2sr::game_options {
	void KeyMapScreen::publish_actions( ) {
		m_actions      = m_map.actions( place( ), static_cast< map_filter_t >( m_filter ) );
		m_filter_focus = m_zone == zone_t::filters;

		for( std::size_t column = 0; column < action_columns; ++column ) {
			const std::vector< action_view_t > rows = action_column( m_actions, column, chosen_code( ) );

			// into the lists the UI reads, which keep their size.
			m_column_counts[ column ] = std::min( rows.size( ), m_columns[ column ].size( ) );
			std::copy_n( rows.begin( ), m_column_counts[ column ], m_columns[ column ].begin( ) );
		}

		const std::string picking = "Pick what " + short_key_name( chosen_code( ) ) + " does";
		copy_text( m_list_title, m_pick == pick_t::none ? std::string{ "Everything a key can do" } : picking );

		// the focused line may be gone.
		std::size_t column{ };
		std::size_t row{ };

		if( m_zone == zone_t::actions && !find_action( column, row ) )
			enter_actions( );
	}

	void KeyMapScreen::set_filter( std::int32_t filter ) {
		if( filter < static_cast< std::int32_t >( map_filter_t::all ) ||
		    filter > static_cast< std::int32_t >( map_filter_t::used_twice ) )
			return;

		m_filter = filter;
		publish( );
	}

	// -- picking --

	void KeyMapScreen::start_pick( pick_t pick, std::size_t job ) {
		m_pick     = pick;
		m_pick_job = job;

		// from what the key does now.
		enter_actions( );
		publish( );
	}

	// while the chosen key asks what to do, it gets the action; else the action asks for a key.
	void KeyMapScreen::click_action( std::size_t index ) {
		if( index == m_actions.size( ) )
			new_action( );
		else if( index > m_actions.size( ) )
			return;
		else if( m_pick != pick_t::none )
			pick_action( m_actions[ index ].m_command );
		else {
			m_wait_command = m_actions[ index ].m_command;
			wait_for( wait_t::action,
			          "Press a key or a mouse button for " + m_actions[ index ].m_name.m_label + ". Esc cancels." );
		}
	}

	void KeyMapScreen::pick_action( const std::string& command ) {
		const std::int32_t code = chosen_code( );
		const pick_t       pick = m_pick;
		m_pick                  = pick_t::none;

		// one job becomes the action, or the key gets it.
		const bool done = pick == pick_t::change ? m_editor.change( code, m_pick_job, command, place( ) )
		                                         : m_editor.give( code, command, place( ), pick == pick_t::beside );

		open_place_job( );
		enter_board( );
		edited( done );
	}

	// a new action of the player's own, on the key that asked for something to do, and its editor.
	void KeyMapScreen::new_action( ) {
		const std::uint32_t action = m_editor.new_action( );

		if( action != 0 && m_pick != pick_t::none )
			pick_action( custom_actions::action_bind( action ) );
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
		// a filter could hide it.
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
