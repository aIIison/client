// the Custom actions page: its list, what its editor shows, opening and keys.
#include "custom_actions_page.h"

#include "callback.h"
#include "elements/number_steps.h"
#include "screen_input.h"
#include "settings/settings_keys.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <iterator>

namespace p2sr::custom_actions {
	namespace {
		// the sub-section the search's results are in.
		constexpr std::int32_t your_actions{ 0 };

		// the tables as the screen reads them.
		const ui_field_t action_fields[]{
		    { "index", ui_value_t::integer, offsetof( action_row_t, m_index ), 0 },
		    { "editing", ui_value_t::toggle, offsetof( action_row_t, m_editing ), 0 },
		    { "name", ui_value_t::text, offsetof( action_row_t, m_name ), sizeof( action_row_t::m_name ) },
		    { "summary", ui_value_t::text, offsetof( action_row_t, m_summary ), sizeof( action_row_t::m_summary ) },
		    { "keys", ui_value_t::text, offsetof( action_row_t, m_keys ), sizeof( action_row_t::m_keys ) },
		};

		const ui_field_t step_fields[]{
		    { "index", ui_value_t::integer, offsetof( step_view_t, m_index ), 0 },
		    { "kind", ui_value_t::integer, offsetof( step_view_t, m_kind ), 0 },
		    { "on", ui_value_t::toggle, offsetof( step_view_t, m_on ), 0 },
		    { "missing", ui_value_t::toggle, offsetof( step_view_t, m_missing ), 0 },
		    { "at_minimum", ui_value_t::toggle, offsetof( step_view_t, m_at_minimum ), 0 },
		    { "at_maximum", ui_value_t::toggle, offsetof( step_view_t, m_at_maximum ), 0 },
		    { "label", ui_value_t::text, offsetof( step_view_t, m_label ), sizeof( step_view_t::m_label ) },
		    { "where", ui_value_t::text, offsetof( step_view_t, m_where ), sizeof( step_view_t::m_where ) },
		    { "value", ui_value_t::text, offsetof( step_view_t, m_value ), sizeof( step_view_t::m_value ) },
		    { "range", ui_value_t::text, offsetof( step_view_t, m_range ), sizeof( step_view_t::m_range ) },
		};

		const ui_field_t pick_fields[]{
		    { "index", ui_value_t::integer, offsetof( pick_row_t, m_index ), 0 },
		    { "refused", ui_value_t::toggle, offsetof( pick_row_t, m_refused ), 0 },
		    { "label", ui_value_t::text, offsetof( pick_row_t, m_label ), sizeof( pick_row_t::m_label ) },
		    { "where", ui_value_t::text, offsetof( pick_row_t, m_where ), sizeof( pick_row_t::m_where ) },
		};

		// "2 settings", "1 setting".
		std::string counted( std::size_t count, const char* one, const char* more ) {
			return std::to_string( count ) + ( count == 1 ? one : more );
		}

		// "2 settings, 1 key remap and a game action".
		std::string steps_text( const action_t& action ) {
			const std::size_t actions = game_action_count( action );
			std::size_t       remaps{ };
			for( const step_t& step : action.m_steps ) {
				if( step.m_kind == step_kind_t::key_remap )
					++remaps;
			}

			std::vector< std::string > parts;
			const std::size_t          settings = action.m_steps.size( ) - actions - remaps;
			if( settings > 0 )
				parts.push_back( counted( settings, " setting", " settings" ) );
			if( remaps > 0 )
				parts.push_back( counted( remaps, " key remap", " key remaps" ) );
			if( actions > 0 )
				parts.push_back( "a game action" );
			if( parts.empty( ) )
				return "no steps yet";

			// "and" before the last one, a comma before the others.
			std::string text = parts[ 0 ];
			for( std::size_t index = 1; index < parts.size( ); ++index ) {
				text += index + 1 == parts.size( ) ? " and " : ", ";
				text += parts[ index ];
			}

			return text;
		}

		// "While held · 2 settings and a game action · Only in Coop".
		std::string summary_of( const action_t& action ) {
			std::string summary = std::string{ mode_label( action.m_mode ) } + " \xC2\xB7 " + steps_text( action );

			char tag[ 96 ]{ };
			settings::condition_tag( action.m_condition, tag, sizeof( tag ) );
			if( tag[ 0 ] )
				summary += std::string{ " \xC2\xB7 Only in " } + tag;

			return summary;
		}

		// a number's range, as Settings' rows show it: "45 to 140".
		std::string range_of( const step_row_t& row ) {
			return settings::value_text( row.m_minimum ) + " to " + settings::value_text( row.m_maximum );
		}
	}

	// -- installing --

	CustomActionsPage::~CustomActionsPage( ) {
		remove( );
	}

	bool CustomActionsPage::install( const page_sources_t& sources ) {
		if( m_model != invalid_model )
			return true;
		if( !sources.m_ui || !sources.m_actions || !sources.m_rows )
			return false;

		m_sources = sources;

		// the tables the UI points at, at their full size.
		m_rows.assign( CustomActions::max_actions, action_row_t{ } );
		m_steps.assign( CustomActions::max_steps, step_view_t{ } );
		m_picks.assign( max_picks, pick_row_t{ } );

		Ui& ui  = *sources.m_ui;
		m_model = ui.create_model( model_name );

		if( m_model == invalid_model )
			return false;

		bool bound = bind_model( );
		if( sources.m_settings )
			bound = bound && add_to_settings( *sources.m_settings );

		bound = bound && ui.add_screen( screen_id, document );
		publish( );

		return bound;
	}

	bool CustomActionsPage::bind_model( ) {
		Ui&            ui = *m_sources.m_ui;
		model_binder_t bind{ ui, m_model, this };

		// the lists.
		bind.list( "actions", action_fields, m_rows.data( ), m_count );
		bind.list( "steps", step_fields, m_steps.data( ), m_step_count );
		bind.list( "picks", pick_fields, m_picks.data( ), m_pick_count );

		// the page's own values.
		bind.value( "edit_index", m_edit_index );
		bind.value( "confirm", m_confirm );
		bind.value( "mode", m_mode );
		bind.value( "picking", m_picking );
		bind.value( "remap_capture", m_remap_capture );
		bind.value( "prompt", m_prompt );
		bind.value( "more", m_more );
		bind.value( "full", m_full );
		bind.value( "name", m_name );
		bind.value( "where", m_where );
		bind.value( "keys", m_keys );
		bind.value( "note", m_note );
		bind.value( "pick_query", m_query );
		bind.value( "status", m_status );
		bind_events( bind );

		set_menu_source( );
		bind.also( m_menu.bind( ui, m_model ) );

		return bind.m_bound;
	}

	void CustomActionsPage::bind_events( model_binder_t& bind ) {
		// the list's buttons.
		bind.event< &CustomActionsPage::add >( "add" );
		bind.event< &CustomActionsPage::edit >( "edit" );
		bind.event< &CustomActionsPage::duplicate >( "duplicate" );
		bind.event< &CustomActionsPage::ask_delete >( "delete" );
		bind.event< &CustomActionsPage::cancel_delete >( "cancel" );

		// the editor's controls.
		bind.event< &CustomActionsPage::rename >( "rename" );
		bind.event< &CustomActionsPage::set_mode >( "mode" );
		bind.event< &CustomActionsPage::open_conditions >( "conditions" );
		bind.event< &CustomActionsPage::set_key >( "set_key" );
		bind.event< &CustomActionsPage::toggle_step >( "step_toggle" );
		bind.event< &CustomActionsPage::step_step >( "step_step" );
		bind.event< &CustomActionsPage::set_step >( "step_set" );
		bind.event< &CustomActionsPage::remove_step >( "step_remove" );

		// the step search.
		bind.event< &CustomActionsPage::open_picker >( "pick_open" );
		bind.event< &CustomActionsPage::close_picker >( "pick_close" );
		bind.event< &CustomActionsPage::search >( "pick_search" );
		bind.event< &CustomActionsPage::pick >( "pick" );
		bind.event( "remap_captured", member_callback< &CustomActionsPage::captured > );

		bind.event< &CustomActionsPage::key >( "key" );
		bind.event< &CustomActionsPage::close >( "close" );

		// the rows' values and the keys, as they are when the page shows (back from Controls with a new
		// key, too).
		bind.event< &CustomActionsPage::refresh >( "opened" );
	}

	void CustomActionsPage::captured( const char* const* arguments, std::size_t count ) {
		remap_captured( settings::key_from_capture( arguments, count ) );
	}

	// -- where an action acts --

	void CustomActionsPage::set_menu_source( ) {
		settings::RowMenu::source_t menu{ };
		menu.m_context       = this;
		menu.m_offers        = member_callback< &CustomActionsPage::offers_of >;
		menu.m_condition     = member_callback< &CustomActionsPage::condition_of >;
		menu.m_set_condition = member_callback< &CustomActionsPage::set_condition >;
		m_menu.set_source( menu );
	}

	std::uint32_t CustomActionsPage::offers_of( setting_id_t action ) const {
		return m_editing == action && action != 0 ? settings::row_offer::conditions : 0;
	}

	settings::condition_t CustomActionsPage::condition_of( setting_id_t action ) const {
		const action_t* found = m_sources.m_actions->find( action );
		return found ? found->m_condition : settings::only_in::anywhere;
	}

	bool CustomActionsPage::set_condition( setting_id_t action, settings::condition_t condition ) {
		const bool done = m_sources.m_actions->set_condition( action, condition );
		publish( );

		return done;
	}

	// -- in Settings' navigation and search --

	bool CustomActionsPage::add_to_settings( settings::SettingsScreen& settings ) {
		if( !settings.bind_navigation( m_model ) || !settings.bind_search( m_model ) )
			return false;
		if( !settings.add_page( page_id, title, screen_id ) || !settings.set_page_sections( page_id, section_count ) )
			return false;

		settings::search_source_t search{ };
		search.m_entries = member_callback< &CustomActionsPage::search_entries >;
		search.m_show    = member_callback< &CustomActionsPage::show_result >;
		search.m_context = this;

		return settings.add_search_source( page_id, search );
	}

	// the search finds New action and each action by its name.
	void CustomActionsPage::search_entries( settings::search_add_fn_t add, void* sink ) const {
		settings::search_entry_t making{ };

		// the button that makes one, then every action.
		making.m_label = "New action";
		making.m_description =
		    "Make your own action out of settings, game options and one game action, then bind it on "
		    "Controls.";
		making.m_section       = title;
		making.m_keywords      = "custom actions bind";
		making.m_section_index = your_actions;
		making.m_item          = -1;
		add( sink, making );

		for( std::size_t index = 0; index < m_count; ++index ) {
			settings::search_entry_t entry{ };
			entry.m_label         = m_rows[ index ].m_name;
			entry.m_description   = m_rows[ index ].m_summary;
			entry.m_section       = title;
			entry.m_section_index = your_actions;
			entry.m_item          = static_cast< std::int32_t >( index );
			add( sink, entry );
		}
	}

	bool CustomActionsPage::show_result( std::int32_t section, std::int32_t item ) {
		const std::int32_t index = page_index( );
		if( index < 0 || !m_sources.m_settings->show( index, section ) )
			return false;
		if( item >= 0 && m_edit_index != item )
			edit( static_cast< std::size_t >( item ) );

		return true;
	}

	void CustomActionsPage::remove( ) {
		if( m_model != invalid_model ) {
			if( m_sources.m_settings )
				m_sources.m_settings->unbind_navigation( m_model );

			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}

		m_model   = invalid_model;
		m_count   = 0;
		m_editing = 0;
	}

	void CustomActionsPage::refresh( ) {
		if( m_model == invalid_model )
			return;

		m_step_rows = m_sources.m_rows( m_sources.m_context );
		publish( );
	}

	// -- showing the list and the editor --

	const action_t* CustomActionsPage::edited( ) const noexcept {
		return m_editing ? m_sources.m_actions->find( m_editing ) : nullptr;
	}

	const step_row_t* CustomActionsPage::row_of( const step_t& step ) const noexcept {
		return find_row( m_step_rows, step.m_kind, step.m_row );
	}

	void CustomActionsPage::publish( ) {
		if( m_model == invalid_model )
			return;

		// an action that was removed is no longer edited.

		const std::vector< action_t >& actions = m_sources.m_actions->actions( );
		if( !edited( ) )
			m_editing = 0;

		m_count = 0;

		// its rows.
		m_edit_index = -1;

		for( const action_t& action : actions ) {
			if( m_count >= m_rows.size( ) )
				break;

			action_row_t& row = m_rows[ m_count ];
			row               = { };
			row.m_index       = static_cast< std::int32_t >( m_count );
			show_row( action, row );

			if( row.m_editing )
				m_edit_index = row.m_index;

			++m_count;
		}

		// a question about a row that is gone goes too.
		if( m_confirm >= static_cast< std::int32_t >( m_count ) )
			m_confirm = -1;

		m_full = actions.size( ) >= CustomActions::max_actions;

		const std::size_t count = actions.size( );

		// the page's own texts.
		std::snprintf( m_status, sizeof( m_status ), count == 1 ? "%zu action" : "%zu actions", count );
		m_serial = m_sources.m_actions->serial( );
		publish_editor( );
		m_sources.m_ui->dirty_all( m_model );
	}

	void CustomActionsPage::show_row( const action_t& action, action_row_t& row ) const {
		row.m_editing = action.m_id == m_editing;
		copy_text( row.m_name, action.m_name );
		copy_text( row.m_summary, summary_of( action ) );

		std::string keys;
		if( m_sources.m_keys )
			keys = m_sources.m_keys( m_sources.m_context, action_bind( action.m_id ).c_str( ) );

		copy_text( row.m_keys, keys.empty( ) ? "No key" : keys.c_str( ) );
	}

	void CustomActionsPage::publish_editor( ) {
		const action_t* action = edited( );
		m_step_count           = 0;
		if( !action ) {
			end_remap( );
			m_picking   = false;
			m_name[ 0 ] = '\0';

			return;
		}

		copy_text( m_name, action->m_name );
		m_mode = static_cast< std::int32_t >( action->m_mode );
		settings::condition_tag( action->m_condition, m_where, sizeof( m_where ) );

		if( !m_where[ 0 ] )
			copy_text( m_where, "Anywhere" );

		copy_text( m_keys, m_edit_index >= 0 ? m_rows[ static_cast< std::size_t >( m_edit_index ) ].m_keys : "No key" );

		// its steps, and the search when it is open.
		for( const step_t& step : action->m_steps ) {
			if( m_step_count >= m_steps.size( ) )
				break;

			step_view_t& view = m_steps[ m_step_count ];
			view              = { };
			view.m_index      = static_cast< std::int32_t >( m_step_count++ );
			show_step( step, view );
		}

		if( m_picking )
			publish_picks( );
	}

	// "Mouse wheel up does Jump": the key as people name it, the action as Controls does.
	void CustomActionsPage::show_remap( const step_t& step, step_view_t& view ) const {
		const char*       key   = settings::key_display_name( settings::key_named( step.m_row.c_str( ) ) );
		const step_row_t* shown = find_row( m_step_rows, step_kind_t::game_action, step.m_value );
		const std::string name  = key ? key : step.m_row;
		const std::string does  = shown ? shown->m_label : step.m_value;

		view.m_kind    = static_cast< std::int32_t >( value_kind_t::key_remap );
		view.m_missing = !key;
		copy_text( view.m_label, name + " does " + does );
		copy_text( view.m_where, "Key remap while the action is on" );
	}

	void CustomActionsPage::show_step( const step_t& step, step_view_t& view ) const {
		if( step.m_kind == step_kind_t::key_remap ) {
			show_remap( step, view );
			return;
		}

		// a row that is gone, a mod's that isn't loaded.
		const step_row_t* row = row_of( step );
		view.m_missing        = !row;
		if( !row ) {
			const bool action = step.m_kind == step_kind_t::game_action;
			view.m_kind = static_cast< std::int32_t >( action ? value_kind_t::game_action : value_kind_t::number );
			copy_text( view.m_label, step.m_row );
			copy_text( view.m_where, "Not here now: this step does nothing" );
			copy_text( view.m_value, step.m_value );

			return;
		}

		const bool number = row->m_value_kind == value_kind_t::number;
		view.m_kind       = static_cast< std::int32_t >( row->m_value_kind );
		view.m_on         = step.m_value == "1";
		copy_text( view.m_label, row->m_label );
		copy_text( view.m_where, row->m_where );
		copy_text( view.m_value, number ? step.m_value : value_label( *row, step.m_value ) );
		if( !number )
			return;

		// where it is in its range, for the - and + buttons.
		double value{ };
		parse_decimal( step.m_value, value );
		view.m_at_minimum = value <= row->m_minimum;
		view.m_at_maximum = value >= row->m_maximum;
		copy_text( view.m_range, range_of( *row ) );
	}

	// -- the step search's list --

	// what the search lists: a "Key does..." step's second part only what the key can do.
	bool CustomActionsPage::matches( const step_row_t& row ) const {
		if( m_remap_key != 0 && row.m_kind != step_kind_t::game_action )
			return false;

		return contains_without_case( row.m_label.c_str( ), m_query ) ||
		       contains_without_case( row.m_where.c_str( ), m_query );
	}

	void CustomActionsPage::publish_picks( ) {
		const action_t* action = edited( );
		m_pick_count           = 0;
		m_more                 = false;

		if( !action )
			return;

		// an action holds one game action; a key's remap may do any.
		const bool full = m_remap_key == 0 && game_action_count( *action ) > 0;
		for( std::size_t index = 0; index < m_step_rows.size( ); ++index ) {
			const step_row_t& row = m_step_rows[ index ];
			if( !matches( row ) )
				continue;
			if( m_pick_count >= m_picks.size( ) ) {
				m_more = true;
				break;
			}

			pick_row_t& pick = m_picks[ m_pick_count++ ];
			pick             = { };
			pick.m_index     = static_cast< std::int32_t >( index );
			pick.m_refused   = ( full && row.m_kind == step_kind_t::game_action ) ||
			                 contains_step( *action, row.m_kind, row.m_row );

			copy_text( pick.m_label, row.m_label );
			copy_text( pick.m_where, row.m_where );
		}
	}

	// -- the list's buttons --

	bool CustomActionsPage::add( ) {
		CustomActions&      actions = *m_sources.m_actions;
		const std::uint32_t id      = actions.add( actions.free_name( "New action" ).c_str( ) );
		if( !id )
			return false;

		m_editing   = id;
		m_confirm   = -1;
		m_note[ 0 ] = '\0';
		publish( );

		return true;
	}

	bool CustomActionsPage::edit( std::size_t index ) {
		const std::vector< action_t >& actions = m_sources.m_actions->actions( );
		if( index >= actions.size( ) )
			return false;

		m_editing = m_editing == actions[ index ].m_id ? 0 : actions[ index ].m_id;
		end_remap( );
		m_picking   = false;
		m_confirm   = -1;
		m_note[ 0 ] = '\0';
		m_menu.close( );
		publish( );

		return true;
	}

	bool CustomActionsPage::duplicate( std::size_t index ) {
		const std::vector< action_t >& actions = m_sources.m_actions->actions( );
		if( index >= actions.size( ) )
			return false;

		const std::uint32_t id = m_sources.m_actions->duplicate( actions[ index ].m_id );
		if( id )
			m_editing = id;

		m_confirm = -1;
		publish( );

		return id != 0;
	}

	bool CustomActionsPage::ask_delete( std::size_t index ) {
		const std::vector< action_t >& actions = m_sources.m_actions->actions( );
		if( index >= actions.size( ) )
			return false;

		// the first press asks, the second deletes the action and its keys.
		if( m_confirm != static_cast< std::int32_t >( index ) ) {
			m_confirm = static_cast< std::int32_t >( index );
			m_sources.m_ui->dirty( m_model, "confirm" );

			return false;
		}

		const std::uint32_t id = actions[ index ].m_id;
		if( m_sources.m_unbind )
			m_sources.m_unbind( m_sources.m_context, action_bind( id ).c_str( ) );

		const bool done = m_sources.m_actions->erase( id );
		m_confirm       = -1;
		publish( );

		return done;
	}

	void CustomActionsPage::cancel_delete( ) {
		m_confirm = -1;
		if( m_model != invalid_model )
			m_sources.m_ui->dirty( m_model, "confirm" );
	}

	// -- opening, closing and keys --

	bool CustomActionsPage::open( ) {
		if( m_model == invalid_model || !m_sources.m_settings )
			return false;

		const std::int32_t index = page_index( );
		return index >= 0 && m_sources.m_settings->show( index );
	}

	bool CustomActionsPage::show_action( std::uint32_t id ) {
		const std::vector< action_t >& actions = m_sources.m_actions->actions( );
		std::size_t                    index{ };

		while( index < actions.size( ) && actions[ index ].m_id != id )
			++index;

		if( index >= actions.size( ) || !open( ) )
			return false;

		return m_editing == id || edit( index );
	}

	void CustomActionsPage::close( ) {
		m_menu.close( );
		end_remap( );
		m_picking = false;
		m_confirm = -1;

		if( m_model != invalid_model )
			m_sources.m_ui->close( screen_id );
	}

	void CustomActionsPage::key( std::int32_t key ) {
		settings::SettingsScreen* settings = m_sources.m_settings;
		if( key == ui_key::escape ) {
			if( settings && settings->search( ).searching( ) )
				settings->end_search( );
			else if( m_picking || m_remap_capture )
				close_picker( );
			else if( m_confirm >= 0 )
				cancel_delete( );
			else if( m_editing ) {
				m_editing = 0;
				publish( );
			}
			else
				close( );

			return;
		}

		if( key == ui_key::page_up || key == ui_key::page_down )
			turn( key == ui_key::page_up ? -1 : 1 );
	}

	std::int32_t CustomActionsPage::page_index( ) const noexcept {
		const settings::SettingsScreen* settings = m_sources.m_settings;
		for( std::size_t index = 0; settings && index < settings->page_count( ); ++index ) {
			if( std::strcmp( settings->pages( )[ index ].m_id, page_id ) == 0 )
				return static_cast< std::int32_t >( index );
		}

		return -1;
	}

	void CustomActionsPage::turn( std::int32_t direction ) {
		settings::SettingsScreen* settings = m_sources.m_settings;
		if( !settings )
			return;

		const std::int32_t section = settings->subsection( m_model ) + direction;
		if( section >= 0 && section < section_count ) {
			settings->set_subsection( m_model, section );
			return;
		}

		settings->turn_from( page_id, direction );
	}
}
