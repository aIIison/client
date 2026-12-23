#include "custom_actions_page.h"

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
		constexpr std::int32_t your_actions{ 0 };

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

		bool row_event( const char* const* arguments, std::size_t count, std::size_t& index ) noexcept {
			std::int32_t value{ };
			if( !argument_number( arguments, count, value ) || value < 0 )
				return false;

			index = static_cast< std::size_t >( value );
			return true;
		}

		CustomActionsPage& page_of( void* context ) noexcept {
			return *static_cast< CustomActionsPage* >( context );
		}

		// "While held · 2 settings and a game action · Only in Coop".
		std::string summary_of( const action_t& action ) {
			std::string summary = mode_label( action.m_mode );
			const auto  remaps  = static_cast< std::size_t >(
                std::count_if( action.m_steps.begin( ), action.m_steps.end( ),
			                     []( const step_t& step ) { return step.m_kind == step_kind_t::key_remap; } ) );
			const auto steps = action.m_steps.size( ) - game_action_count( action ) - remaps;
			summary += " \xC2\xB7 ";
			std::vector< std::string > parts;
			if( steps > 0 )
				parts.push_back( std::to_string( steps ) + ( steps == 1 ? " setting" : " settings" ) );
			if( remaps > 0 )
				parts.push_back( std::to_string( remaps ) + ( remaps == 1 ? " key remap" : " key remaps" ) );
			if( game_action_count( action ) > 0 )
				parts.push_back( "a game action" );
			if( parts.empty( ) )
				summary += "no steps yet";
			for( std::size_t index = 0; index < parts.size( ); ++index )
				summary += std::string{ index == 0                   ? ""
				                        : index + 1 == parts.size( ) ? " and "
				                                                     : ", " } +
				           parts[ index ];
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

	CustomActionsPage::~CustomActionsPage( ) {
		remove( );
	}

	bool CustomActionsPage::install( const page_sources_t& sources ) {
		if( m_model != invalid_model )
			return true;
		if( !sources.m_ui || !sources.m_actions || !sources.m_rows )
			return false;

		m_sources = sources;
		m_rows.assign( CustomActions::max_actions, action_row_t{ } );
		m_steps.assign( CustomActions::max_steps, step_view_t{ } );
		m_picks.assign( max_picks, pick_row_t{ } );
		Ui& ui  = *sources.m_ui;
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		bool bound = ui.bind_list( m_model, "actions", action_fields, std::size( action_fields ), m_rows.data( ),
		                           sizeof( action_row_t ), &m_count ) &&
		             ui.bind_list( m_model, "steps", step_fields, std::size( step_fields ), m_steps.data( ),
		                           sizeof( step_view_t ), &m_step_count ) &&
		             ui.bind_list( m_model, "picks", pick_fields, std::size( pick_fields ), m_picks.data( ),
		                           sizeof( pick_row_t ), &m_pick_count ) &&
		             ui.bind_integer( m_model, "edit_index", &m_edit_index ) &&
		             ui.bind_integer( m_model, "confirm", &m_confirm ) && ui.bind_integer( m_model, "mode", &m_mode ) &&
		             ui.bind_toggle( m_model, "picking", &m_picking ) &&
		             ui.bind_toggle( m_model, "remap_capture", &m_remap_capture ) &&
		             ui.bind_text( m_model, "prompt", m_prompt, sizeof( m_prompt ) ) &&
		             ui.bind_toggle( m_model, "more", &m_more ) && ui.bind_toggle( m_model, "full", &m_full ) &&
		             ui.bind_text( m_model, "name", m_name, sizeof( m_name ) ) &&
		             ui.bind_text( m_model, "where", m_where, sizeof( m_where ) ) &&
		             ui.bind_text( m_model, "keys", m_keys, sizeof( m_keys ) ) &&
		             ui.bind_text( m_model, "note", m_note, sizeof( m_note ) ) &&
		             ui.bind_text( m_model, "pick_query", m_query, sizeof( m_query ) ) &&
		             ui.bind_text( m_model, "status", m_status, sizeof( m_status ) );

		const auto event = [ this, &ui, &bound ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( m_model, name, callback, this );
		};
		event( "add", []( void* context, const char* const*, std::size_t ) { page_of( context ).add( ); } );
		event( "edit", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( row_event( arguments, count, index ) )
				page_of( context ).edit( index );
		} );
		event( "duplicate", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( row_event( arguments, count, index ) )
				page_of( context ).duplicate( index );
		} );
		event( "delete", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( row_event( arguments, count, index ) )
				page_of( context ).ask_delete( index );
		} );
		event( "cancel",
		       []( void* context, const char* const*, std::size_t ) { page_of( context ).cancel_delete( ); } );
		event( "rename", []( void* context, const char* const* arguments, std::size_t count ) {
			page_of( context ).rename( text_argument( arguments, count ) );
		} );
		event( "mode", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t mode{ };
			if( argument_number( arguments, count, mode ) )
				page_of( context ).set_mode( mode );
		} );
		event( "conditions",
		       []( void* context, const char* const*, std::size_t ) { page_of( context ).open_conditions( ); } );
		event( "set_key", []( void* context, const char* const*, std::size_t ) { page_of( context ).set_key( ); } );
		event( "step_toggle", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( row_event( arguments, count, index ) )
				page_of( context ).toggle_step( index );
		} );
		event( "step_step", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( row_event( arguments, count, index ) )
				page_of( context ).step_step( index, argument_steps( arguments, count, 1 ) );
		} );
		event( "step_set", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( row_event( arguments, count, index ) )
				page_of( context ).set_step( index, text_argument( arguments, count, 1 ) );
		} );
		event( "step_remove", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( row_event( arguments, count, index ) )
				page_of( context ).remove_step( index );
		} );
		event( "pick_open",
		       []( void* context, const char* const*, std::size_t ) { page_of( context ).open_picker( ); } );
		event( "pick_close",
		       []( void* context, const char* const*, std::size_t ) { page_of( context ).close_picker( ); } );
		event( "pick_search", []( void* context, const char* const* arguments, std::size_t count ) {
			page_of( context ).search( text_argument( arguments, count ) );
		} );
		event( "pick", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( row_event( arguments, count, index ) )
				page_of( context ).pick( index );
		} );
		event( "remap_captured", []( void* context, const char* const* arguments, std::size_t count ) {
			page_of( context ).remap_captured( settings::key_from_capture( arguments, count ) );
		} );
		event( "key", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			if( argument_number( arguments, count, key ) )
				page_of( context ).key( key );
		} );
		event( "close", []( void* context, const char* const*, std::size_t ) { page_of( context ).close( ); } );
		// the rows' values and the keys, as they are when the page shows
		// (back from Controls with a new key, too).
		event( "opened", []( void* context, const char* const*, std::size_t ) { page_of( context ).refresh( ); } );

		// where the action acts: the rows' own "Only in" picker.
		settings::RowMenu::source_t menu{ };
		menu.m_context = this;
		menu.m_offers  = []( void* context, setting_id_t action ) -> std::uint32_t {
            return page_of( context ).editing( ) == action && action != 0 ? settings::row_offer::conditions : 0;
		};
		menu.m_condition = []( void* context, setting_id_t action ) {
			const action_t* found = page_of( context ).m_sources.m_actions->find( action );
			return found ? found->m_condition : settings::only_in::anywhere;
		};
		menu.m_set_condition = []( void* context, setting_id_t action, settings::condition_t condition ) {
			CustomActionsPage& page = page_of( context );
			const bool         done = page.m_sources.m_actions->set_condition( action, condition );
			page.publish( );
			return done;
		};
		m_menu.set_source( menu );
		bound = bound && m_menu.bind( ui, m_model );

		// the page sits in Settings' navigation and search; the search finds
		// New action and each action by its name.
		if( settings::SettingsScreen* settings = sources.m_settings ) {
			bound = bound && settings->bind_navigation( m_model ) && settings->bind_search( m_model ) &&
			        settings->add_page( page_id, title, screen_id ) &&
			        settings->set_page_sections( page_id, section_count );

			settings::search_source_t search{ };
			search.m_entries = []( void* context, settings::search_add_fn_t add, void* sink ) {
				const CustomActionsPage& page = *static_cast< CustomActionsPage* >( context );
				add( sink, { "New action",
				             "Make your own action out of settings, game options and one game action, then bind it on "
				             "Controls.",
				             title, "custom actions bind", your_actions, -1 } );
				for( std::size_t index = 0; index < page.m_count; ++index )
					add( sink, { page.m_rows[ index ].m_name, page.m_rows[ index ].m_summary, title, nullptr,
					             your_actions, static_cast< std::int32_t >( index ) } );
			};
			search.m_show = []( void* context, std::int32_t section, std::int32_t item ) {
				CustomActionsPage& page  = *static_cast< CustomActionsPage* >( context );
				const std::int32_t index = page.page_index( );
				if( index < 0 || !page.m_sources.m_settings->show( index, section ) )
					return false;
				if( item >= 0 && page.m_edit_index != item )
					page.edit( static_cast< std::size_t >( item ) );
				return true;
			};
			search.m_context = this;
			bound            = bound && settings->add_search_source( page_id, search );
		}

		bound = bound && ui.add_screen( screen_id, document );
		publish( );
		return bound;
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

	const action_t* CustomActionsPage::edited( ) const noexcept {
		return m_editing ? m_sources.m_actions->find( m_editing ) : nullptr;
	}

	const step_row_t* CustomActionsPage::row_of( const step_t& step ) const noexcept {
		return find_row( m_step_rows, step.m_kind, step.m_row );
	}

	void CustomActionsPage::publish( ) {
		if( m_model == invalid_model )
			return;

		const std::vector< action_t >& actions = m_sources.m_actions->actions( );
		if( !edited( ) )
			m_editing = 0;
		m_count      = 0;
		m_edit_index = -1;
		for( const action_t& action : actions ) {
			if( m_count >= m_rows.size( ) )
				break;

			action_row_t& row = m_rows[ m_count ];
			row               = { };
			row.m_index       = static_cast< std::int32_t >( m_count );
			row.m_editing     = action.m_id == m_editing;
			copy_text( row.m_name, action.m_name );
			copy_text( row.m_summary, summary_of( action ) );
			const std::string keys = m_sources.m_keys
			                             ? m_sources.m_keys( m_sources.m_context, action_bind( action.m_id ).c_str( ) )
			                             : std::string{ };
			copy_text( row.m_keys, keys.empty( ) ? "No key" : keys.c_str( ) );
			if( row.m_editing )
				m_edit_index = row.m_index;
			++m_count;
		}
		if( m_confirm >= static_cast< std::int32_t >( m_count ) )
			m_confirm = -1;
		m_full = actions.size( ) >= CustomActions::max_actions;
		std::snprintf( m_status, sizeof( m_status ), actions.size( ) == 1 ? "%zu action" : "%zu actions",
		               actions.size( ) );
		m_serial = m_sources.m_actions->serial( );
		publish_editor( );
		m_sources.m_ui->dirty_all( m_model );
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
		const std::size_t at = static_cast< std::size_t >( m_edit_index );
		copy_text( m_keys, m_edit_index >= 0 ? m_rows[ at ].m_keys : "No key" );

		for( const step_t& step : action->m_steps ) {
			if( m_step_count >= m_steps.size( ) )
				break;

			step_view_t& view = m_steps[ m_step_count ];
			view              = { };
			view.m_index      = static_cast< std::int32_t >( m_step_count );
			if( step.m_kind == step_kind_t::key_remap ) {
				// "Mouse wheel up does Jump": the key as people name it, the action as Controls does.
				const char*       key   = settings::key_display_name( settings::key_named( step.m_row.c_str( ) ) );
				const step_row_t* shown = find_row( m_step_rows, step_kind_t::game_action, step.m_value );
				view.m_kind             = static_cast< std::int32_t >( value_kind_t::key_remap );
				view.m_missing          = !key;
				copy_text( view.m_label, std::string{ key ? key : step.m_row.c_str( ) } + " does " +
				                             ( shown ? shown->m_label : step.m_value ) );
				copy_text( view.m_where, "Key remap while the action is on" );
				++m_step_count;
				continue;
			}
			const step_row_t* row = row_of( step );
			view.m_missing        = !row;
			if( !row ) {
				view.m_kind = static_cast< std::int32_t >(
				    step.m_kind == step_kind_t::game_action ? value_kind_t::game_action : value_kind_t::number );
				copy_text( view.m_label, step.m_row );
				copy_text( view.m_where, "Not here now: this step does nothing" );
				copy_text( view.m_value, step.m_value );
				++m_step_count;
				continue;
			}

			view.m_kind = static_cast< std::int32_t >( row->m_value_kind );
			view.m_on   = step.m_value == "1";
			copy_text( view.m_label, row->m_label );
			copy_text( view.m_where, row->m_where );
			copy_text( view.m_value,
			           row->m_value_kind == value_kind_t::number ? step.m_value : value_label( *row, step.m_value ) );
			if( row->m_value_kind == value_kind_t::number ) {
				double number{ };
				parse_decimal( step.m_value, number );
				view.m_at_minimum = number <= row->m_minimum;
				view.m_at_maximum = number >= row->m_maximum;
				copy_text( view.m_range, range_of( *row ) );
			}
			++m_step_count;
		}
		if( m_picking )
			publish_picks( );
	}

	void CustomActionsPage::publish_picks( ) {
		const action_t* action = edited( );
		m_pick_count           = 0;
		m_more                 = false;
		if( !action )
			return;

		const bool has_game_action = game_action_count( *action ) > 0;
		for( std::size_t index = 0; index < m_step_rows.size( ); ++index ) {
			const step_row_t& row = m_step_rows[ index ];
			// a "Key does..." step's second part: only what the key can do.
			if( m_remap_key != 0 && row.m_kind != step_kind_t::game_action )
				continue;
			if( !contains_without_case( row.m_label.c_str( ), m_query ) &&
			    !contains_without_case( row.m_where.c_str( ), m_query ) )
				continue;
			if( m_pick_count >= m_picks.size( ) ) {
				m_more = true;
				break;
			}

			pick_row_t& pick = m_picks[ m_pick_count++ ];
			pick             = { };
			pick.m_index     = static_cast< std::int32_t >( index );
			pick.m_refused   = ( row.m_kind == step_kind_t::game_action && has_game_action && m_remap_key == 0 ) ||
			                 std::any_of( action->m_steps.begin( ), action->m_steps.end( ),
			                              [ &row ]( const step_t& step ) {
				                              return step.m_kind == row.m_kind && step.m_row == row.m_row;
			                              } );
			copy_text( pick.m_label, row.m_label );
			copy_text( pick.m_where, row.m_where );
		}
	}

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

	bool CustomActionsPage::rename( const char* name ) {
		const bool done = m_editing && m_sources.m_actions->rename( m_editing, name );
		// a refused name (empty) shows the old one again.
		publish( );
		return done;
	}

	bool CustomActionsPage::set_mode( std::int32_t mode ) {
		const bool done = m_editing && m_sources.m_actions->set_mode( m_editing, static_cast< mode_t >( mode ) );
		publish( );
		return done;
	}

	bool CustomActionsPage::open_conditions( ) {
		return m_editing && m_menu.open( m_editing );
	}

	bool CustomActionsPage::set_key( ) {
		return m_editing && m_sources.m_capture &&
		       m_sources.m_capture( m_sources.m_context, action_bind( m_editing ).c_str( ) );
	}

	bool CustomActionsPage::toggle_step( std::size_t index ) {
		const action_t* action = edited( );
		if( !action || index >= action->m_steps.size( ) )
			return false;

		const step_t&     step = action->m_steps[ index ];
		const step_row_t* row  = row_of( step );
		const bool        done = row && row->m_value_kind == value_kind_t::toggle &&
		                  m_sources.m_actions->set_step_value( m_editing, index, step.m_value == "1" ? "0" : "1" );
		publish( );
		return done;
	}

	bool CustomActionsPage::step_step( std::size_t index, double steps ) {
		const action_t* action = edited( );
		if( !action || index >= action->m_steps.size( ) || steps == 0.0 )
			return false;

		const step_t&     step = action->m_steps[ index ];
		const step_row_t* row  = row_of( step );
		const bool        done = row && row->m_value_kind != value_kind_t::game_action &&
		                  m_sources.m_actions->set_step_value( m_editing, index,
		                                                       stepped_value( *row, step.m_value, steps ).c_str( ) );
		publish( );
		return done;
	}

	bool CustomActionsPage::set_step( std::size_t index, const char* text ) {
		const action_t* action = edited( );
		if( !action || index >= action->m_steps.size( ) )
			return false;

		// a typed number kept in the row's range, as the row keeps it.
		const step_row_t* row = row_of( action->m_steps[ index ] );
		double            number{ };
		bool              done{ };
		if( row && row->m_value_kind == value_kind_t::number && parse_decimal( text ? text : "", number ) ) {
			number = std::clamp( number, row->m_minimum, row->m_maximum );
			done   = m_sources.m_actions->set_step_value(
                m_editing, index, settings::value_text( row->m_whole ? std::round( number ) : number ).c_str( ) );
		}
		publish( );
		return done;
	}

	bool CustomActionsPage::remove_step( std::size_t index ) {
		const bool done = m_editing && m_sources.m_actions->remove_step( m_editing, index );
		m_note[ 0 ]     = '\0';
		publish( );
		return done;
	}

	void CustomActionsPage::open_picker( ) {
		if( !edited( ) )
			return;

		m_picking    = true;
		m_query[ 0 ] = '\0';
		m_note[ 0 ]  = '\0';
		publish_picks( );
		m_sources.m_ui->dirty_all( m_model );
	}

	void CustomActionsPage::close_picker( ) {
		end_remap( );
		m_picking   = false;
		m_note[ 0 ] = '\0';
		if( m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	void CustomActionsPage::search( const char* query ) {
		copy_text( m_query, query ? query : "" );
		publish_picks( );
		m_sources.m_ui->dirty( m_model, "picks" );
		m_sources.m_ui->dirty( m_model, "more" );
	}

	bool CustomActionsPage::pick( std::size_t index ) {
		if( !edited( ) || index >= m_step_rows.size( ) )
			return false;

		const step_row_t& row = m_step_rows[ index ];
		const char*       why = nullptr;
		// "Key does...": wait for the key, then list what it can do.
		if( row.m_kind == step_kind_t::key_remap ) {
			m_picking       = false;
			m_remap_capture = true;
			m_remap_key     = 0;
			m_note[ 0 ]     = '\0';
			copy_text( m_prompt, "Press the key, mouse button or wheel to remap. Esc cancels." );
			m_sources.m_ui->dirty_all( m_model );
			return true;
		}

		const step_t step = m_remap_key != 0
		                        ? step_t{ step_kind_t::key_remap, settings::engine_key_name( m_remap_key ), row.m_row }
		                        : step_t{ row.m_kind, row.m_row, row.m_value };
		if( !m_sources.m_actions->add_step( m_editing, step, &why ) ) {
			copy_text( m_note, why ? why : "" );
			m_sources.m_ui->dirty( m_model, "note" );
			return false;
		}

		end_remap( );
		m_picking   = false;
		m_note[ 0 ] = '\0';
		publish( );
		return true;
	}

	// the key a "Key does..." step waited for: Esc ends it, a key the
	// engine can't remap says so, any other opens the search for its action.
	bool CustomActionsPage::remap_captured( std::int32_t code ) {
		if( !m_remap_capture )
			return false;
		if( code == settings::key_escape ) {
			end_remap( );
			m_sources.m_ui->dirty_all( m_model );
			return false;
		}

		const char* name = code != settings::key_none ? settings::key_display_name( code ) : nullptr;
		if( !name )
			return false;

		m_remap_capture = false;
		m_remap_key     = code;
		m_picking       = true;
		m_query[ 0 ]    = '\0';
		m_note[ 0 ]     = '\0';
		copy_text( m_prompt, std::string{ "What should " } + name + " do instead?" );
		publish_picks( );
		m_sources.m_ui->dirty_all( m_model );
		return true;
	}

	void CustomActionsPage::end_remap( ) {
		m_remap_capture = false;
		m_remap_key     = 0;
		m_prompt[ 0 ]   = '\0';
	}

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
			} else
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
