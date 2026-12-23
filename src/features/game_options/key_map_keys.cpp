// the keyboard on the key map: the arrows go over the keys, down into the chosen key's panel and the actions beside it,
// and any key that has nothing to do here goes to itself.
#include "key_map_screen.h"

#include "screen_input.h"
#include "settings/keyboard.h"
#include "settings/settings_keys.h"
#include "text.h"

#include <algorithm>
#include <cstring>
#include <iterator>

namespace p2sr::game_options {
	namespace {
		// Ctrl, Shift and Alt, which a shortcut starts with.
		bool modifier( std::int32_t code ) noexcept {
			constexpr const char* modifiers[]{ "SHIFT", "RSHIFT", "CTRL", "RCTRL", "ALT", "RALT" };

			const char* const name = settings::engine_key_name( code );
			const auto        same = [ name ]( const char* other ) { return std::strcmp( name, other ) == 0; };

			return name && std::any_of( std::begin( modifiers ), std::end( modifiers ), same );
		}
	}

	bool KeyMapScreen::key( std::int32_t key, bool shift, bool control ) {
		// a search field had it.
		if( key == m_field_key ) {
			m_field_key = -1;
			return true;
		}

		// a shortcut is the page's. its Ctrl went to its own key first, which wasn't meant.
		if( control && !modifier( settings::key_from_ui( key ) ) ) {
			if( m_before_modifier >= 0 )
				choose( static_cast< std::size_t >( m_before_modifier ) );

			return false;
		}

		if( m_choosing_maps && m_zone == zone_t::panel && type_map( key ) )
			return true;

		switch( key ) {
		case ui_key::page_up:
		case ui_key::page_down:
			return false;

		case ui_key::tab:
			turn_place( shift ? -1 : 1 );
			return true;

		case ui_key::left:
		case ui_key::right:
			move( key == ui_key::left ? -1 : 1, 0 );
			return true;

		case ui_key::up:
		case ui_key::down:
			move( 0, key == ui_key::up ? -1 : 1 );
			return true;

		case ui_key::enter:
		case ui_key::numpad_enter:
			press( );
			return true;

		case ui_key::del:
			clear( );
			return true;

		default:
			jump_to_key( key );
			return true;
		}
	}

	bool KeyMapScreen::escape( ) {
		if( waiting( ) ) {
			stop_waiting( );
			return true;
		}

		if( m_choosing_maps ) {
			m_choosing_maps = false;
		}
		else if( m_adding || m_zone != zone_t::board ) {
			m_adding = false;
			enter_board( );
		}
		else if( m_action_query[ 0 ] ) {
			m_action_query[ 0 ] = '\0';
		}
		else {
			return false;
		}

		publish( );

		return true;
	}

	// -- going to a key --

	void KeyMapScreen::jump_to_key( std::int32_t key ) {
		const std::int32_t code   = settings::typed_key( settings::key_from_ui( key ) );
		const std::int32_t before = m_before_modifier >= 0 ? m_before_modifier : m_chosen;

		select_key( code );

		// a shortcut may follow: then the key chosen before is the one meant.
		if( modifier( code ) )
			m_before_modifier = before;
	}

	void KeyMapScreen::turn_place( std::int32_t direction ) {
		if( m_before_modifier >= 0 )
			choose( static_cast< std::size_t >( m_before_modifier ) );

		constexpr auto count = static_cast< std::int32_t >( map_place_count );
		set_place( ( m_place + direction + count ) % count );
	}

	// -- what Enter and Delete do --

	void KeyMapScreen::press( ) {
		if( m_zone == zone_t::board ) {
			// to the list, from what the key does now.
			if( takes_action( ) ) {
				enter_actions( );
				publish( );
			}
		}
		else if( m_zone == zone_t::panel ) {
			act( m_control );
		}
		else if( m_action_focus >= 0 ) {
			click_action( static_cast< std::size_t >( m_action_focus ) );
		}
	}

	// the job the keyboard is on, or all the key does here.
	void KeyMapScreen::clear( ) {
		const std::int32_t code = chosen_code( );
		const bool         job  = m_zone == zone_t::panel && m_control >= map_control::job_stride &&
		                 m_control < map_control::map_row;

		if( job ) {
			act_on_job( static_cast< std::size_t >( m_control / map_control::job_stride - 1 ), map_control::remove );
			return;
		}

		if( m_zone == zone_t::actions || !takes_action( ) || m_job_count == 0 )
			return;

		const bool done = m_editor.clear( code, place( ) );

		open_job( -1 );
		edited( done );
	}

	// -- the arrows --

	void KeyMapScreen::enter_board( ) {
		m_zone         = zone_t::board;
		m_control      = map_control::none;
		m_action_focus = -1;
	}

	void KeyMapScreen::enter_panel( ) {
		m_zone         = zone_t::panel;
		m_action_focus = -1;
		m_control      = m_lines.empty( ) ? map_control::none : m_lines[ 0 ][ 0 ];
	}

	void KeyMapScreen::move( std::int32_t across, std::int32_t down ) {
		m_before_modifier = -1;

		if( m_zone == zone_t::board )
			move_on_board( across, down );
		else if( m_zone == zone_t::panel )
			move_in_panel( across, down );
		else if( m_zone == zone_t::filters )
			move_in_filters( across, down );
		else
			move_in_actions( across, down );

		publish( );
	}

	void KeyMapScreen::move_on_board( std::int32_t across, std::int32_t down ) {
		// without a key it starts on W.
		if( chosen( ) >= m_board.size( ) ) {
			select_key( settings::key_named( "w" ) );
			return;
		}

		const board_part_t hidden = m_pad ? board_part_t::mouse : board_part_t::number_pad;
		const std::size_t  next   = next_key( m_board, chosen( ), across, down, hidden );

		if( next != chosen( ) ) {
			choose( next );
			return;
		}

		// down from the last row, to what is under it.
		if( down <= 0 )
			return;

		const board_key_t& key  = m_board[ chosen( ) ];
		const bool         left = key.m_left + key.m_width / 2.0f < board_width / 2.0f;

		if( left && !m_lines.empty( ) )
			enter_panel( );
		else
			enter_actions( );
	}

	void KeyMapScreen::move_in_panel( std::int32_t across, std::int32_t down ) {
		// where it is.
		std::size_t row{ };
		std::size_t place{ };

		for( std::size_t index = 0; index < m_lines.size( ); ++index ) {
			const auto found = std::find( m_lines[ index ].begin( ), m_lines[ index ].end( ), m_control );
			if( found == m_lines[ index ].end( ) )
				continue;

			row   = index;
			place = static_cast< std::size_t >( found - m_lines[ index ].begin( ) );
		}

		// up from the first line is the board again.
		if( down < 0 && row == 0 ) {
			enter_board( );
			return;
		}

		if( m_lines.empty( ) )
			return;

		if( down != 0 )
			row = std::min( row + static_cast< std::size_t >( down ), m_lines.size( ) - 1 );

		// right from the end of a line is the list beside it.
		const std::vector< std::int32_t >& line = m_lines[ row ];

		if( across > 0 && place + 1 >= line.size( ) ) {
			enter_actions( );
			return;
		}

		if( across < 0 && place == 0 )
			return;

		m_control = line[ std::min( place + static_cast< std::size_t >( across ), line.size( ) - 1 ) ];
	}

	void KeyMapScreen::enter_filters( ) {
		m_zone         = zone_t::filters;
		m_control      = map_control::none;
		m_action_focus = -1;
	}

	// left and right change the filter, and up is the board again.
	void KeyMapScreen::move_in_filters( std::int32_t across, std::int32_t down ) {
		if( across != 0 )
			set_filter( m_filter + across );
		else if( down > 0 )
			enter_actions( );
		else
			enter_board( );
	}

	void KeyMapScreen::move_in_actions( std::int32_t across, std::int32_t down ) {
		std::size_t column{ };
		std::size_t row{ };
		if( !find_action( column, row ) ) {
			enter_actions( );
			return;
		}

		if( down != 0 ) {
			// up from the first line are the filters.
			const bool moved = focus_action( column, row + static_cast< std::size_t >( down ), down );
			if( !moved && down < 0 )
				enter_filters( );

			return;
		}

		// left from the first column is the panel.
		if( across < 0 && column == 0 ) {
			enter_panel( );
			return;
		}

		column += static_cast< std::size_t >( across );
		if( column >= action_columns || m_column_counts[ column ] == 0 )
			return;

		// the same height, or the column's last line.
		row = std::min( row, m_column_counts[ column ] - 1 );
		focus_action( column, row, 1 );
	}

	// -- the map search --

	// letters find a map while the keyboard is in the panel; the arrows and Enter pick it.
	bool KeyMapScreen::type_map( std::int32_t key ) {
		std::string query = m_map_query;

		if( key == ui_key::backspace && !query.empty( ) )
			query.pop_back( );
		else if( key == ui_key::space )
			query += ' ';
		else if( const char letter = ui_key::character( key ) )
			query += letter;
		else
			return key == ui_key::backspace;

		search_maps( query.c_str( ) );

		// on the first one found, for Enter.
		if( m_map_search.count( ) > 0 )
			m_control = map_control::map_row + m_map_search.rows( )[ 0 ].m_index;

		publish( );

		return true;
	}
}
