// the key map's document: its data model, the picture of the keys, its places, dragging and waiting for a key.
#include "key_map_screen.h"

#include "callback.h"
#include "settings/keyboard.h"
#include "settings/settings_keys.h"
#include "text.h"

#include <algorithm>
#include <cstring>

namespace p2sr::game_options {
	namespace {
		// room for the lists the UI reads: the picture's keys, a bind's jobs, and a column of actions.
		constexpr std::size_t max_board_keys{ 128 };
		constexpr std::size_t max_jobs{ 32 };
		constexpr std::size_t max_column{ 240 };

		const ui_field_t key_fields[]{
		    { "index", ui_value_t::integer, offsetof( key_view_t, m_index ), 0 },
		    { "part", ui_value_t::integer, offsetof( key_view_t, m_part ), 0 },
		    { "shape", ui_value_t::integer, offsetof( key_view_t, m_shape ), 0 },
		    { "left", ui_value_t::decimal, offsetof( key_view_t, m_left ), 0 },
		    { "top", ui_value_t::decimal, offsetof( key_view_t, m_top ), 0 },
		    { "width", ui_value_t::decimal, offsetof( key_view_t, m_width ), 0 },
		    { "height", ui_value_t::decimal, offsetof( key_view_t, m_height ), 0 },
		    { "known", ui_value_t::toggle, offsetof( key_view_t, m_known ), 0 },
		    { "bound", ui_value_t::toggle, offsetof( key_view_t, m_bound ), 0 },
		    { "lit", ui_value_t::toggle, offsetof( key_view_t, m_lit ), 0 },
		    { "faded", ui_value_t::toggle, offsetof( key_view_t, m_faded ), 0 },
		    { "warning", ui_value_t::toggle, offsetof( key_view_t, m_warning ), 0 },
		    { "turned", ui_value_t::toggle, offsetof( key_view_t, m_turned ), 0 },
		    { "dimmed", ui_value_t::toggle, offsetof( key_view_t, m_dimmed ), 0 },
		    { "flash", ui_value_t::integer, offsetof( key_view_t, m_flash ), 0 },
		    { "label", ui_value_t::text, offsetof( key_view_t, m_label ), sizeof( key_view_t::m_label ) },
		    { "job", ui_value_t::text, offsetof( key_view_t, m_job ), sizeof( key_view_t::m_job ) },
		    { "tag", ui_value_t::text, offsetof( key_view_t, m_tag ), sizeof( key_view_t::m_tag ) },
		    { "colour", ui_value_t::text, offsetof( key_view_t, m_colour ), sizeof( key_view_t::m_colour ) },
		};

		const ui_field_t place_fields[]{
		    { "index", ui_value_t::integer, offsetof( place_tab_t, m_index ), 0 },
		    { "count", ui_value_t::integer, offsetof( place_tab_t, m_count ), 0 },
		    { "label", ui_value_t::text, offsetof( place_tab_t, m_label ), sizeof( place_tab_t::m_label ) },
		};

		const ui_field_t kind_fields[]{
		    { "label", ui_value_t::text, offsetof( kind_view_t, m_label ), sizeof( kind_view_t::m_label ) },
		    { "colour", ui_value_t::text, offsetof( kind_view_t, m_colour ), sizeof( kind_view_t::m_colour ) },
		};

		const ui_field_t job_fields[]{
		    { "base", ui_value_t::integer, offsetof( job_view_t, m_base ), 0 },
		    { "open", ui_value_t::toggle, offsetof( job_view_t, m_open ), 0 },
		    { "more", ui_value_t::toggle, offsetof( job_view_t, m_more ), 0 },
		    { "remove", ui_value_t::toggle, offsetof( job_view_t, m_remove ), 0 },
		    { "go_to", ui_value_t::toggle, offsetof( job_view_t, m_go_to ), 0 },
		    { "edit", ui_value_t::toggle, offsetof( job_view_t, m_edit ), 0 },
		    { "mode", ui_value_t::integer, offsetof( job_view_t, m_mode ), 0 },
		    { "press", ui_value_t::toggle, offsetof( job_view_t, m_press ), 0 },
		    { "runs_too", ui_value_t::integer, offsetof( job_view_t, m_runs_too ), 0 },
		    { "name", ui_value_t::text, offsetof( job_view_t, m_name ), sizeof( job_view_t::m_name ) },
		    { "place", ui_value_t::text, offsetof( job_view_t, m_place ), sizeof( job_view_t::m_place ) },
		    { "detail", ui_value_t::text, offsetof( job_view_t, m_detail ), sizeof( job_view_t::m_detail ) },
		    { "maps", ui_value_t::text, offsetof( job_view_t, m_maps ), sizeof( job_view_t::m_maps ) },
		    { "usual", ui_value_t::text, offsetof( job_view_t, m_usual ), sizeof( job_view_t::m_usual ) },
		};

		const ui_field_t chip_fields[]{
		    { "index", ui_value_t::integer, offsetof( chip_t, m_index ), 0 },
		    { "on", ui_value_t::toggle, offsetof( chip_t, m_on ), 0 },
		    { "label", ui_value_t::text, offsetof( chip_t, m_label ), sizeof( chip_t::m_label ) },
		};

		const ui_field_t action_fields[]{
		    { "index", ui_value_t::integer, offsetof( action_view_t, m_index ), 0 },
		    { "heading", ui_value_t::toggle, offsetof( action_view_t, m_heading ), 0 },
		    { "added", ui_value_t::toggle, offsetof( action_view_t, m_new ), 0 },
		    { "lit", ui_value_t::toggle, offsetof( action_view_t, m_lit ), 0 },
		    { "waiting", ui_value_t::toggle, offsetof( action_view_t, m_waiting ), 0 },
		    { "label", ui_value_t::text, offsetof( action_view_t, m_label ), sizeof( action_view_t::m_label ) },
		    { "colour", ui_value_t::text, offsetof( action_view_t, m_colour ), sizeof( action_view_t::m_colour ) },
		    { "key", ui_value_t::text, offsetof( action_view_t, m_key ), sizeof( action_view_t::m_key ) },
		    { "second_key", ui_value_t::text, offsetof( action_view_t, m_second_key ),
		      sizeof( action_view_t::m_second_key ) },
		    { "more", ui_value_t::text, offsetof( action_view_t, m_more ), sizeof( action_view_t::m_more ) },
		};
	}

	// -- the data model --

	bool KeyMapScreen::install( Ui& ui, const page_t& page ) {
		m_ui     = &ui;
		m_page   = page;
		m_handle = ui.create_model( model_name );
		if( m_handle == invalid_model )
			return false;

		make_rows( );

		model_binder_t bind{ ui, m_handle, this };
		bind_board( bind );
		bind_panel( bind );
		bind_actions( bind );

		return bind.m_bound;
	}

	void KeyMapScreen::remove( ) {
		if( m_handle == invalid_model )
			return;

		m_ui->destroy_model( m_handle );
		m_handle = invalid_model;
	}

	void KeyMapScreen::make_board( std::int32_t chosen_code ) {
		m_board = board_keys( );

		// the list keeps its place in memory: a European keyboard has one key more than a US one.
		m_board.resize( std::min( m_board.size( ), max_board_keys ) );
		m_keys.reserve( max_board_keys );
		m_keys.clear( );

		for( std::size_t index = 0; index < m_board.size( ); ++index )
			m_keys.push_back( place_key( m_board[ index ], index ) );

		m_key_count   = m_board.size( );
		m_shown_place = -1;

		const std::size_t chosen_index = board_index( chosen_code );
		m_chosen                       = chosen_index < m_board.size( ) ? static_cast< std::int32_t >( chosen_index ) : -1;
	}

	void KeyMapScreen::make_rows( ) {
		make_board( settings::key_none );

		for( std::size_t index = 0; index < map_place_count; ++index ) {
			m_places[ index ].m_index = static_cast< std::int32_t >( index );
			copy_text( m_places[ index ].m_label, map_place_label( static_cast< map_place_t >( index ) ) );
		}

		for( std::size_t index = 0; index < job_kind_count; ++index ) {
			const auto kind = static_cast< job_kind_t >( index );
			copy_text( m_kinds[ index ].m_label, kind_label( kind ) );
			copy_text( m_kinds[ index ].m_colour, kind_colour( kind ) );
		}

		// room for the lists that change.
		m_jobs.assign( max_jobs, job_view_t{ } );

		for( std::vector< action_view_t >& column : m_columns )
			column.assign( max_column, action_view_t{ } );
	}

	void KeyMapScreen::bind_board( model_binder_t& bind ) {
		// the picture, and the places over it.
		bind.list( "keys", key_fields, m_keys.data( ), m_key_count );
		bind.list( "places", place_fields, m_places.data( ), m_place_count );
		bind.list( "kinds", kind_fields, m_kinds.data( ), m_kind_count );
		bind.value( "place", m_place );
		bind.value( "chosen", m_chosen );
		bind.value( "pad", m_pad );
		bind.value( "sensitivity", m_sensitivity );

		bind.event< &KeyMapScreen::set_place >( "set_place" );
		bind.event< &KeyMapScreen::show_pad >( "show_pad" );
		bind.event< &KeyMapScreen::show_list >( "show_list" );

		// the mouse on it.
		bind.event< &KeyMapScreen::click_key >( "click_key" );
		bind.event< &KeyMapScreen::press_button >( "press_button" );
		bind.event< &KeyMapScreen::turn_wheel >( "turn_wheel" );
		bind.event< &KeyMapScreen::drag_key >( "drag_key" );
		bind.event< &KeyMapScreen::drag_action >( "drag_action" );
		bind.event< &KeyMapScreen::drop >( "drop" );
		bind.event< &KeyMapScreen::end_drag >( "end_drag" );

		// the picture takes every press while the map waits for a key.
		bind.value( "waiting", m_waiting );
		bind.event( "captured", member_callback< &KeyMapScreen::on_captured > );
	}

	void KeyMapScreen::bind_panel( model_binder_t& bind ) {
		// the chosen key and its jobs.
		bind.value( "key_name", m_key_name );
		bind.value( "title", m_title );
		bind.value( "help", m_help );
		bind.value( "note", m_note );
		bind.value( "warns", m_warns );
		bind.list( "jobs", job_fields, m_jobs.data( ), m_job_count );
		bind.list( "chips", chip_fields, m_chips.data( ), m_chip_count );
		bind.value( "control", m_control );

		// the map search.
		bind.value( "choosing_maps", m_choosing_maps );
		bind.value( "map_query", m_map_query );
		m_map_search.bind( bind, "maps" );

		// Add another.
		bind.value( "can_add", m_can_add );
		bind.value( "adding", m_adding );

		bind.event< &KeyMapScreen::act >( "act" );
		bind.event< &KeyMapScreen::search_maps >( "search_maps" );
		bind.event< &KeyMapScreen::field_key >( "field_key" );
	}

	void KeyMapScreen::bind_actions( model_binder_t& bind ) {
		bind.list( "actions0", action_fields, m_columns[ 0 ].data( ), m_column_counts[ 0 ] );
		bind.list( "actions1", action_fields, m_columns[ 1 ].data( ), m_column_counts[ 1 ] );
		bind.list( "actions2", action_fields, m_columns[ 2 ].data( ), m_column_counts[ 2 ] );
		bind.value( "list_title", m_list_title );
		bind.value( "filter", m_filter );
		bind.value( "filter_focus", m_filter_focus );
		bind.value( "action_focus", m_action_focus );
		bind.value( "action_query", m_action_query );
		bind.value( "found_any", m_found_any );

		bind.event< &KeyMapScreen::set_filter >( "set_filter" );
		bind.event< &KeyMapScreen::search_actions >( "search_actions" );
		bind.event< &KeyMapScreen::action_field_key >( "action_field_key" );
		bind.event< &KeyMapScreen::click_action >( "click_action" );
		bind.event< &KeyMapScreen::ask_key >( "ask_key" );
	}

	// -- what shows --

	void KeyMapScreen::opened( ) {
		m_wait              = wait_t::none;
		m_adding            = false;
		m_place             = 0;
		m_open              = -1;
		m_refused           = false;
		m_action_query[ 0 ] = '\0';

		// the player's layout is known only once the game's window is there.
		make_board( chosen_code( ) );
		enter_board( );
	}

	void KeyMapScreen::left( ) {
		m_chosen = -1;
	}

	void KeyMapScreen::publish( ) {
		if( m_handle == invalid_model )
			return;

		m_waiting = waiting( );
		publish_panel( );
		publish_actions( );
		publish_board( );

		// it may be about an action of the list.
		copy_text( m_help, help_text( ) );

		m_ui->dirty_all( m_handle );
	}

	// whether one of the listed actions is on the key: what the search found.
	bool KeyMapScreen::listed_on( std::int32_t code ) const {
		for( const map_action_t& action : m_actions ) {
			if( std::find( action.m_keys.begin( ), action.m_keys.end( ), code ) != action.m_keys.end( ) )
				return true;
		}

		return false;
	}

	void KeyMapScreen::publish_board( ) {
		for( std::size_t index = 0; index < m_board.size( ); ++index ) {
			key_view_t& key    = m_keys[ index ];
			const bool  turned = key.m_turned;

			show_face( m_map, m_board[ index ], place( ), key );
			key.m_dimmed = m_action_query[ 0 ] && !listed_on( m_board[ index ].m_code );

			// it does something else now, and not because another place shows.
			if( key.m_turned != turned && m_shown_place == m_place )
				key.m_flash = key.m_flash == 1 ? 2 : 1;
		}

		m_shown_place = m_place;

		for( std::size_t index = 0; index < map_place_count; ++index ) {
			const std::size_t count   = m_map.differing( static_cast< map_place_t >( index ) );
			m_places[ index ].m_count = static_cast< std::int32_t >( count );
		}

		// the sensitivity, on the mouse.
		std::size_t option{ };
		std::string text;

		if( m_model.find_row( "sensitivity", option ) && m_model.row_text( option, text ) )
			copy_text( m_sensitivity, text );
	}

	void KeyMapScreen::show_list( ) {
		m_page.m_show_list( m_page.m_context );
	}

	// -- the places --

	void KeyMapScreen::set_place( std::int32_t place ) {
		if( place < 0 || place >= static_cast< std::int32_t >( map_place_count ) )
			return;

		m_place   = place;
		m_adding  = false;
		m_refused = false;

		open_job( -1 );
		enter_board( );
		publish( );
	}

	// -- the chosen key --

	std::size_t KeyMapScreen::board_index( std::int32_t code ) const noexcept {
		for( std::size_t index = 0; index < m_board.size( ); ++index ) {
			if( code != settings::key_none && m_board[ index ].m_code == code )
				return index;
		}

		return m_board.size( );
	}

	void KeyMapScreen::choose( std::size_t index ) {
		if( index >= m_board.size( ) || !m_keys[ index ].m_known )
			return;

		m_chosen          = static_cast< std::int32_t >( index );
		m_before_modifier = -1;
		m_adding          = false;
		m_refused         = false;

		// the part it is on shows.
		if( m_board[ index ].m_part != board_part_t::keyboard )
			m_pad = m_board[ index ].m_part == board_part_t::number_pad;

		open_job( -1 );
		enter_board( );
		publish( );
	}

	void KeyMapScreen::select_key( std::int32_t code ) {
		choose( board_index( code ) );
	}

	bool KeyMapScreen::takes_action( ) const noexcept {
		return chosen_code( ) != settings::key_none && chosen_code( ) != settings::key_escape;
	}

	// a key on the picture is the answer while the map waits for one.
	void KeyMapScreen::click_key( std::size_t index ) {
		if( waiting( ) && index < m_board.size( ) )
			captured( m_board[ index ].m_code );
		else
			choose( index );
	}

	// the mouse's other buttons and its wheel go to their own keys; the left one clicks.
	void KeyMapScreen::press_button( std::int32_t button ) {
		if( button <= 0 )
			return;

		const std::int32_t code = settings::key_from_mouse_button( button );

		if( waiting( ) )
			captured( code );
		else
			select_key( code );
	}

	void KeyMapScreen::turn_wheel( float delta ) {
		select_key( delta < 0.0f ? settings::key_wheel_up : settings::key_wheel_down );
	}

	void KeyMapScreen::show_pad( bool pad ) {
		m_pad = pad;

		// the chosen key went out of sight with its part.
		const board_part_t hidden = pad ? board_part_t::mouse : board_part_t::number_pad;
		if( chosen( ) < m_board.size( ) && m_board[ chosen( ) ].m_part == hidden )
			m_chosen = -1;

		publish( );
	}

	// -- edits --

	void KeyMapScreen::edited( bool done ) {
		m_refused = !done;
		m_page.m_changed( m_page.m_context );
	}

	// -- waiting for a key --

	void KeyMapScreen::wait_for( wait_t wait ) {
		m_wait    = wait;
		m_adding  = false;
		m_refused = false;
		publish( );
	}

	void KeyMapScreen::stop_waiting( ) {
		m_wait = wait_t::none;
		publish( );
	}

	// a click beside the picture means none of them: the left button is on the picture too.
	void KeyMapScreen::on_captured( const char* const* arguments, std::size_t count ) {
		const std::int32_t code = settings::key_from_capture( arguments, count );
		captured( code == settings::key_mouse_1 ? settings::key_none : code );
	}

	void KeyMapScreen::captured( std::int32_t code ) {
		const wait_t wait = m_wait;
		m_wait            = wait_t::none;

		// Esc cancels.
		if( code == settings::key_none || code == settings::key_escape ) {
			publish( );
			return;
		}

		const std::int32_t from = chosen_code( );
		const bool         done = wait == wait_t::swap ? m_editor.swap( from, code, place( ) )
		                                               : m_editor.give( code, m_wait_command, place( ), false );

		// the map goes where the job went.
		if( done )
			select_key( code );

		edited( done );
	}

	// -- dragging --

	void KeyMapScreen::drag_action( std::size_t index ) {
		m_dragged_action = static_cast< std::int32_t >( index );
	}

	void KeyMapScreen::drag_key( std::size_t index ) {
		m_dragged_key = static_cast< std::int32_t >( index );
	}

	void KeyMapScreen::end_drag( ) {
		m_dragged_action = -1;
		m_dragged_key    = -1;
	}

	// a key on another swaps them; an action on a key is what it does now.
	void KeyMapScreen::drop( std::size_t index ) {
		if( index >= m_board.size( ) || !m_keys[ index ].m_known )
			return;

		const std::int32_t code = m_board[ index ].m_code;

		if( m_dragged_action >= 0 ) {
			give_dragged( code );
		}
		else if( m_dragged_key >= 0 && m_dragged_key != static_cast< std::int32_t >( index ) ) {
			const std::int32_t from = m_board[ static_cast< std::size_t >( m_dragged_key ) ].m_code;
			const bool         done = m_editor.swap( from, code, place( ) );

			choose( index );
			edited( done );
		}

		end_drag( );
	}
}
