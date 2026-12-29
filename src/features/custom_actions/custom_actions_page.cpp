#include "custom_actions_page.h"

#include "callback.h"
#include "elements/number_steps.h"
#include "game_options/game_options_screen.h"
#include "settings/settings_keys.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>

// Custom actions on Keys & mouse: the list, what its editor shows, and Escape.
namespace p2sr::custom_actions {
	namespace {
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

		// a number's range, as Settings' rows show it: "45 to 140".
		std::string range_of( const step_row_t& row ) {
			return settings::value_text( row.m_minimum ) + " to " + settings::value_text( row.m_maximum );
		}
	}

	// -- installing --

	CustomActionsPage::CustomActionsPage( ) : SelfAdding{ "custom_actions_page", stage_t::menus } {
		needs< game_options::GameOptionsScreen >( );
	}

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

		const bool bound = bind_model( );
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
		return found ? found->m_place.m_where : settings::only_in::anywhere;
	}

	bool CustomActionsPage::set_condition( setting_id_t action, settings::condition_t condition ) {
		const bool done = m_sources.m_set_condition( m_sources.m_context, action, condition );
		publish( );

		return done;
	}

	// -- in Settings' search --

	void CustomActionsPage::search_entries( std::int32_t section, settings::search_add_fn_t add, void* sink ) const {
		settings::search_entry_t entry{ };
		entry.m_section       = "Custom actions";
		entry.m_section_index = section;

		// the button that makes one, then every action.
		entry.m_label       = "New action";
		entry.m_description = "Changes settings, holds a game action or remaps a key, with one key.";
		entry.m_keywords    = "custom actions bind";
		add( sink, entry );

		entry.m_keywords = nullptr;
		for( std::size_t index = 0; index < m_count; ++index ) {
			entry.m_label       = m_rows[ index ].m_name;
			entry.m_description = m_rows[ index ].m_summary;
			entry.m_item        = static_cast< std::int32_t >( m_sources.m_actions->actions( )[ index ].m_id );
			add( sink, entry );
		}
	}

	void CustomActionsPage::remove( ) {
		if( m_model != invalid_model )
			m_sources.m_ui->destroy_model( m_model );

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

		m_full   = actions.size( ) >= CustomActions::max_actions;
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

		copy_text( row.m_keys, keys.empty( ) ? "Not bound" : keys.c_str( ) );
	}

	std::string CustomActionsPage::steps_text( std::uint32_t id ) const {
		const action_t* const action = m_sources.m_actions->find( id );
		return action ? steps_of( *action ) : std::string{ };
	}

	// "Field of view 60, Sensitivity 0.2, Duck"
	std::string CustomActionsPage::steps_of( const action_t& action ) const {
		std::string summary;
		for( const step_t& step : action.m_steps ) {
			step_view_t view{ };
			show_step( step, view );

			// a switch says its state, a number or a choice its value; a game action and a remap their names.
			const auto kind = static_cast< value_kind_t >( view.m_kind );
			const bool held = kind == value_kind_t::game_action || kind == value_kind_t::key_remap;

			summary += summary.empty( ) ? "" : ", ";
			summary += view.m_label;
			if( !held )
				summary += std::string{ " " } + view.m_value;
		}

		return summary.empty( ) ? "No steps yet" : summary;
	}

	// "Field of view 60, Sensitivity 0.2, Duck. While held, only in Coop."
	std::string CustomActionsPage::summary_of( const action_t& action ) const {
		std::string summary = steps_of( action );
		summary += std::string{ ". " } + mode_label( action.m_mode );

		const std::string where = settings::place_label( action.m_place );
		if( !where.empty( ) )
			summary += std::string{ ", only in " } + where;

		return summary + ".";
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
		copy_text( m_where, settings::place_label( action->m_place ) );

		if( !m_where[ 0 ] )
			copy_text( m_where, "Anywhere" );

		copy_text( m_keys, m_edit_index >= 0 ? m_rows[ static_cast< std::size_t >( m_edit_index ) ].m_keys : "Not bound" );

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

	// "Mouse wheel up does Jump": the key as people name it, the action as its row does.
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
			view.m_kind       = static_cast< std::int32_t >( action ? value_kind_t::game_action : value_kind_t::number );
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
		       contains_without_case( row.m_where.c_str( ), m_query ) ||
		       contains_without_case( row.m_description.c_str( ), m_query );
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

	// -- opening an action, and Escape --

	bool CustomActionsPage::show_action( std::int32_t id ) {
		const std::vector< action_t >& actions = m_sources.m_actions->actions( );
		const auto                     wanted  = static_cast< std::uint32_t >( id );
		if( id == 0 || m_editing == wanted )
			return true;

		for( std::size_t index = 0; index < actions.size( ); ++index ) {
			if( actions[ index ].m_id == wanted )
				return edit( index );
		}

		return false;
	}

	bool CustomActionsPage::escape( ) {
		if( m_menu.showing( ) )
			m_menu.close( );
		else if( m_picking || m_remap_capture )
			close_picker( );
		else if( m_confirm >= 0 )
			cancel_delete( );
		else if( m_editing ) {
			m_editing = 0;
			publish( );
		}
		else
			return false;

		return true;
	}
}
