#include "trigger_tools.h"

#include "hud/share_code.h"
#include "screen_input.h"
#include "settings/settings_keys.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <string>

// the trigger editor's panel: its values and events, its keys, what it says and its Share panel.
// What its buttons do to the set is in trigger_tools.cpp.
namespace p2sr::triggers {
	namespace {
		const ui_field_t rule_fields[]{
		    { "index", ui_value_t::integer, offsetof( editor_rule_row_t, m_index ), 0 },
		    { "selected", ui_value_t::toggle, offsetof( editor_rule_row_t, m_selected ), 0 },
		    { "zone", ui_value_t::toggle, offsetof( editor_rule_row_t, m_zone ), 0 },
		    { "missing", ui_value_t::toggle, offsetof( editor_rule_row_t, m_missing ), 0 },
		    { "name", ui_value_t::text, offsetof( editor_rule_row_t, m_name ), sizeof( editor_rule_row_t::m_name ) },
		    { "kind", ui_value_t::text, offsetof( editor_rule_row_t, m_kind ), sizeof( editor_rule_row_t::m_kind ) },
		    { "action", ui_value_t::text, offsetof( editor_rule_row_t, m_action ),
		      sizeof( editor_rule_row_t::m_action ) },
		};

		const ui_field_t input_fields[]{
		    { "index", ui_value_t::integer, offsetof( editor_input_row_t, m_index ), 0 },
		    { "name", ui_value_t::text, offsetof( editor_input_row_t, m_name ), sizeof( editor_input_row_t::m_name ) },
		    { "detail", ui_value_t::text, offsetof( editor_input_row_t, m_detail ),
		      sizeof( editor_input_row_t::m_detail ) },
		};

		const char* kind_label( rule_kind_t kind ) noexcept {
			switch( kind ) {
			case rule_kind_t::zone:
				return "Zone";
			case rule_kind_t::portal:
				return "Portal";
			case rule_kind_t::jump:
				return "Jump";
			case rule_kind_t::entity:
				return "Input";
			case rule_kind_t::load:
				return "Load";
			case rule_kind_t::flags:
				return "Flags";
			case rule_kind_t::end:
				return "End";
			default:
				return "Fly";
			}
		}

		// a number from the panel's mouse events (whole pixels).
		bool argument_float( const char* const* arguments, std::size_t count, std::size_t index,
		                     float& value ) noexcept {
			std::int32_t number{ };
			if( !argument_number( arguments, count, number, index ) )
				return false;

			value = static_cast< float >( number );
			return true;
		}
	}

	// an action as the panel shows it; inherit is the set's default.
	const char* action_label( action_t action, action_t fallback ) noexcept {
		switch( action == action_t::inherit ? fallback : action ) {
		case action_t::start:
		case action_t::force_start:
			return "Start";
		case action_t::stop:
			return "Stop";
		case action_t::pause:
			return "Pause";
		case action_t::resume:
			return "Resume";
		default:
			return "Split";
		}
	}

	bool TriggerTools::bind_panel( ) {
		Ui& ui = *m_sources.m_ui;
		m_rule_rows.assign( Matcher::max_rules, editor_rule_row_t{ } );
		m_input_rows.assign( InputLog::capacity, editor_input_row_t{ } );

		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		model_binder_t bind{ ui, m_model, this };
		bind.list( "rules", rule_fields, m_rule_rows.data( ), m_rule_count );
		bind.list( "inputs", input_fields, m_input_rows.data( ), m_input_count );
		bind.value( "title", m_title );
		bind.value( "origin", m_origin );
		bind.value( "message", m_message );
		bind.value( "inputs_reason", m_inputs_reason );
		bind.value( "selected_name", m_selected_name );
		bind.value( "selected_kind", m_selected_kind );
		bind.value( "zone_text", m_zone_text );
		bind.value( "selected_action", m_selected_action );
		bind.value( "dirty", m_dirty );
		bind.value( "has_selection", m_has_selection );
		bind.value( "selected_zone", m_selected_zone );
		bind.value( "can_pick", m_can_pick );
		bind.value( "input_total", m_input_total );
		bind.value( "inputs_open", m_inputs_open );
		bind.value( "zone_centre", m_zone_centre );
		bind.value( "zone_size", m_zone_size );
		bind.value( "zone_turn", m_zone_turn );
		bind.value( "can_undo", m_can_undo );
		bind.value( "stop_prompt", m_stop_prompt );
		bind.value( "panel_left", m_panel_left );
		bind.value( "collapsed", m_collapsed );
		bind_events( bind );

		const share::SharePanel::sources_t share_sources{
		    &ui,
		    m_model,
		    share::kind_t::trigger_set,
		    format_version,
		    m_sources.m_user_data,
		    nullptr,
		    nullptr,
		    nullptr,
		    { share_name, share_export, share_preview, share_keep, share_drop, nullptr, this } };
		bind.also( m_share.bind( share_sources ) );

		return bind.m_bound && ui.add_screen( screen_id, document );
	}

	void TriggerTools::bind_events( model_binder_t& bind ) {
		bind.event( "select", []( void* context, const char* const* arguments, std::size_t count ) {
			auto&        tools = *static_cast< TriggerTools* >( context );
			std::int32_t index{ -1 };
			if( argument_number( arguments, count, index ) && tools.m_editor.select( index ) ) {
				tools.m_editor.seal( );
				tools.quiet( );
				tools.redraw( );
				tools.publish( );
			}
		} );
		bind.event( "up", []( void* context, const char* const*, std::size_t ) {
			static_cast< TriggerTools* >( context )->reorder( -1 );
		} );
		bind.event( "down", []( void* context, const char* const*, std::size_t ) {
			static_cast< TriggerTools* >( context )->reorder( 1 );
		} );
		bind.event< &TriggerTools::remove_selected >( "remove" );
		bind.event( "rename", []( void* context, const char* const* arguments, std::size_t count ) {
			if( count > 0 && arguments[ 0 ] )
				static_cast< TriggerTools* >( context )->rename( arguments[ 0 ] );
		} );
		bind.event( "action", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t action{ -1 };
			if( argument_number( arguments, count, action ) && action >= 0 &&
			    action < static_cast< std::int32_t >( action_t::count ) )
				static_cast< TriggerTools* >( context )->set_action( static_cast< action_t >( action ) );
		} );
		bind.event( "rotate", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t direction{ };
			if( argument_number( arguments, count, direction ) && direction != 0 )
				static_cast< TriggerTools* >( context )->rotate( direction > 0 ? rotate_step : -rotate_step );
		} );
		bind.event< &TriggerTools::drop_zone >( "drop" );
		bind.event< &TriggerTools::add_crouch_fly >( "crouch_fly" );
		bind.event( "pick", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t index{ -1 };
			if( argument_number( arguments, count, index ) && index >= 0 )
				static_cast< TriggerTools* >( context )->pick_input( static_cast< std::size_t >( index ) );
		} );
		bind.event( "inputs", []( void* context, const char* const*, std::size_t ) {
			auto& tools = *static_cast< TriggerTools* >( context );
			tools.show_inputs( !tools.m_inputs_open );
		} );
		bind.event< &TriggerTools::save >( "save" );
		bind.event< &TriggerTools::undo >( "undo" );

		// Stop editing, and its prompt's answers.
		bind.event< &TriggerTools::request_stop >( "stop" );
		bind.event( "save_stop", []( void* context, const char* const*, std::size_t ) {
			static_cast< TriggerTools* >( context )->answer_stop( stop_answer_t::save );
		} );
		bind.event( "discard", []( void* context, const char* const*, std::size_t ) {
			static_cast< TriggerTools* >( context )->answer_stop( stop_answer_t::discard );
		} );
		bind.event( "cancel", []( void* context, const char* const*, std::size_t ) {
			static_cast< TriggerTools* >( context )->answer_stop( stop_answer_t::cancel );
		} );
		bind.event( "side", []( void* context, const char* const*, std::size_t ) {
			auto& tools = *static_cast< TriggerTools* >( context );
			tools.set_panel_left( !tools.m_panel_left );
		} );
		bind.event( "collapse", []( void* context, const char* const*, std::size_t ) {
			auto& tools = *static_cast< TriggerTools* >( context );
			tools.set_collapsed( !tools.m_collapsed );
		} );
		bind.event< &TriggerTools::close >( "close" );
		bind.event( "press", []( void* context, const char* const* arguments, std::size_t count ) {
			float x{ };
			float y{ };
			if( argument_float( arguments, count, 0, x ) && argument_float( arguments, count, 1, y ) )
				static_cast< TriggerTools* >( context )->press( x, y );
		} );
		bind.event( "drag", []( void* context, const char* const* arguments, std::size_t count ) {
			float x{ };
			float y{ };
			if( argument_float( arguments, count, 0, x ) && argument_float( arguments, count, 1, y ) )
				static_cast< TriggerTools* >( context )->drag( x, y );
		} );
		bind.event< &TriggerTools::release >( "release" );
		bind.event( "key", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			std::int32_t control{ };
			argument_number( arguments, count, control, 1 );

			if( argument_number( arguments, count, key ) )
				static_cast< TriggerTools* >( context )->key( key, control != 0 );
		} );
	}

	// Ctrl+Z undoes. Escape answers Stop editing's prompt with Cancel
	// first, then closes the inputs' panel, then the editor's; a key bound
	// to p2sr_trigger edit closes the editor's, and one bound to
	// p2sr_trigger zone works in it too.
	void TriggerTools::key( std::int32_t key, bool control ) {
		const std::int32_t code    = settings::key_from_ui( key );
		const char*        binding = m_sources.m_binding && code != settings::key_none
		                                 ? m_sources.m_binding( m_sources.m_context, code )
		                                 : nullptr;

		// the Share panel's name field takes the keys; Escape closes it.
		if( m_share.key( key ) )
			return;

		if( control && key == ui_key::z )
			undo( );
		else if( key == ui_key::escape && m_stop_prompt )
			answer_stop( stop_answer_t::cancel );
		else if( key == ui_key::escape && m_inputs_open )
			show_inputs( false );
		else if( key == ui_key::escape || settings::bind_has( binding, "p2sr_trigger edit" ) )
			close( );
		else if( settings::bind_has( binding, "p2sr_trigger zone" ) )
			drop_zone( );
	}

	bool TriggerTools::open( ) {
		if( m_model == invalid_model || !m_editor.editing( ) )
			return false;

		m_collapsed = false;
		publish( );
		m_open = m_sources.m_ui->open( screen_id );
		update_shade( );

		return m_open;
	}

	void TriggerTools::close( ) {
		m_share.close( );
		m_drag        = handle_t::count;
		m_stop_prompt = false;
		m_open        = false;
		update_shade( );

		if( m_model != invalid_model )
			m_sources.m_ui->close( screen_id );
	}

	void TriggerTools::set_panel_left( bool left ) {
		m_panel_left = left;
		update_shade( );

		if( m_model != invalid_model )
			m_sources.m_ui->dirty( m_model, "panel_left" );
	}

	void TriggerTools::set_collapsed( bool collapsed ) {
		m_collapsed = collapsed;
		update_shade( );

		if( m_model != invalid_model )
			m_sources.m_ui->dirty( m_model, "collapsed" );
	}

	void TriggerTools::update_shade( ) {
		if( !m_sources.m_draw )
			return;

		const bool   shown = m_open && !m_collapsed && m_editor.editing( );
		shade_side_t side  = m_panel_left ? shade_side_t::left : shade_side_t::right;

		if( !shown )
			side = shade_side_t::none;

		m_sources.m_draw->set_label_shade( side, panel_cover );
	}

	void TriggerTools::quiet( ) {
		if( !m_message[ 0 ] )
			return;

		m_message[ 0 ] = '\0';

		if( m_model != invalid_model )
			m_sources.m_ui->dirty( m_model, "message" );
	}

	void TriggerTools::say( const char* text ) {
		copy_text( m_message, text );

		if( m_model == invalid_model )
			return;

		m_sources.m_ui->dirty( m_model, "message" );

		// from a key or the console the panel may be closed: a toast says it then.
		if( !m_sources.m_ui->showing( screen_id ) )
			m_sources.m_ui->toast( text, toast_t::info );
	}

	void TriggerTools::publish_selection( ) {
		const trigger_set_t& set      = m_editor.set( );
		const std::int32_t   selected = m_editor.selected( );
		m_has_selection               = selected >= 0;
		m_selected_zone               = m_editor.selected_zone( ) != nullptr;
		m_zone_text[ 0 ]              = '\0';
		m_zone_centre[ 0 ]            = '\0';
		m_zone_size[ 0 ]              = '\0';
		m_zone_turn[ 0 ]              = '\0';
		m_selected_name[ 0 ]          = '\0';
		m_selected_action             = 0;
		copy_text( m_selected_kind, "Nothing selected" );

		if( m_has_selection ) {
			const rule_t&  rule   = set.m_rules[ static_cast< std::size_t >( selected ) ];
			const action_t action = rule.m_action == action_t::inherit ? set.m_default_action : rule.m_action;
			m_selected_action     = static_cast< std::int32_t >( action == action_t::force_start ? action_t::start
			                                                                                     : action );
			copy_text( m_selected_name, rule.m_name.c_str( ) );
			std::snprintf( m_selected_kind, sizeof( m_selected_kind ), "Selected  \xC2\xB7  %s",
			               kind_label( rule.m_kind ) );

			if( m_selected_zone ) {
				const zone_t& zone = rule.m_zone;
				std::snprintf( m_zone_centre, sizeof( m_zone_centre ), "%.0f %.0f %.0f", zone.m_center.m_x,
				               zone.m_center.m_y, zone.m_center.m_z );
				std::snprintf( m_zone_size, sizeof( m_zone_size ), "%.0f \xC3\x97 %.0f \xC3\x97 %.0f", zone.m_size.m_x,
				               zone.m_size.m_y, zone.m_size.m_z );
				std::snprintf( m_zone_turn, sizeof( m_zone_turn ), "%.0f\xC2\xB0", zone.m_angle );
			}
			else if( rule.m_kind == rule_kind_t::entity )
				std::snprintf( m_zone_text, sizeof( m_zone_text ), "%s %s",
				               rule.m_target_name.empty( ) ? rule.m_class_name.c_str( ) : rule.m_target_name.c_str( ),
				               rule.m_input_name.c_str( ) );
		}
		else if( m_clicked >= 0 && static_cast< std::size_t >( m_clicked ) < m_entities.m_entities.size( ) ) {
			// a map trigger no rule is tied to: what it is, and what it sends.
			const map_entity_t& entity = m_entities.m_entities[ static_cast< std::size_t >( m_clicked ) ];
			const bool sends = entity.m_output_count != 0 && entity.m_first_output < m_entities.m_outputs.size( );
			copy_text( m_selected_kind, "Map trigger" );
			std::snprintf( m_zone_text, sizeof( m_zone_text ), "%s %s%s%s %s", entity.m_target_name,
			               entity.m_class_name, sends ? "  \xC2\xB7  " : "",
			               sends ? m_entities.m_outputs[ entity.m_first_output ].m_target : "",
			               sends ? m_entities.m_outputs[ entity.m_first_output ].m_input : "" );
		}

		m_dirty    = m_editor.dirty( );
		m_can_undo = m_editor.can_undo( );

		if( m_model == invalid_model )
			return;

		m_sources.m_ui->dirty( m_model, "zone_text" );
		m_sources.m_ui->dirty( m_model, "zone_centre" );
		m_sources.m_ui->dirty( m_model, "zone_size" );
		m_sources.m_ui->dirty( m_model, "zone_turn" );
		m_sources.m_ui->dirty( m_model, "dirty" );
		m_sources.m_ui->dirty( m_model, "can_undo" );
	}

	void TriggerTools::publish( ) {
		const trigger_set_t& set = m_editor.set( );
		m_rule_count             = 0;

		if( !m_rule_rows.empty( ) ) {
			for( std::size_t index = 0; index < set.m_rules.size( ) && index < m_rule_rows.size( ); ++index ) {
				const rule_t&      rule = set.m_rules[ index ];
				editor_rule_row_t& row  = m_rule_rows[ index ];
				row.m_index             = static_cast< std::int32_t >( index );
				row.m_selected          = static_cast< std::int32_t >( index ) == m_editor.selected( );
				row.m_zone              = has_zone( rule.m_kind );
				row.m_missing           = m_entities_read && missing_from_map( rule, m_entities );
				copy_text( row.m_name, rule.m_name.c_str( ) );
				copy_text( row.m_kind, kind_label( rule.m_kind ) );
				copy_text( row.m_action, action_label( rule.m_action, set.m_default_action ) );
				++m_rule_count;
			}
		}

		publish_inputs( );

		// a workshop set is named after its map: the name once.
		if( m_editor.editing( ) && set.m_name != m_editor.map( ) )
			std::snprintf( m_title, sizeof( m_title ), "%s  \xC2\xB7  %s", set.m_name.c_str( ),
			               m_editor.map( ).c_str( ) );
		else if( m_editor.editing( ) )
			copy_text( m_title, m_editor.map( ).c_str( ) );
		else
			m_title[ 0 ] = '\0';

		switch( m_editor.origin( ) ) {
		case set_origin_t::user:
			copy_text( m_origin, "Your own set" );
			break;
		case set_origin_t::base:
			copy_text( m_origin, "The base set: saving makes it your own" );
			break;
		default:
			copy_text( m_origin, "A new set: drop a zone or pick an input" );
			break;
		}

		publish_selection( );

		if( m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	void TriggerTools::publish_inputs( ) {
		const char* reason{ };
		m_can_pick = inputs_available( reason );
		copy_text( m_inputs_reason, reason );
		m_input_total = static_cast< std::int32_t >( m_inputs.count( ) );

		// closed, the rows stay as they are while the panel fades.
		if( !m_inputs_open )
			return;

		m_input_count = 0;

		for( std::size_t index = 0; index < m_inputs.count( ) && index < m_input_rows.size( ); ++index ) {
			const logged_input_t& input = m_inputs.newest( index );
			editor_input_row_t&   row   = m_input_rows[ index ];
			row.m_index                 = static_cast< std::int32_t >( index );
			std::snprintf( row.m_name, sizeof( row.m_name ), "%s %s",
			               input.m_target_name[ 0 ] ? input.m_target_name : input.m_class_name, input.m_input_name );
			std::snprintf( row.m_detail, sizeof( row.m_detail ), "%s%s%s", input.m_class_name,
			               input.m_parameter[ 0 ] ? "  \xC2\xB7  " : "", input.m_parameter );
			++m_input_count;
		}
	}

	void TriggerTools::show_inputs( bool open ) {
		m_inputs_open = open;
		publish_inputs( );

		if( m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	// ---- the Share panel ----------------------------------------------------------

	void TriggerTools::share_name( void* context, std::string& name ) {
		name = static_cast< const TriggerTools* >( context )->m_editor.set( ).m_name;
	}

	bool TriggerTools::share_export( void* context, const std::string& name, std::string& payload,
	                                 std::string& error ) {
		const auto& tools = *static_cast< const TriggerTools* >( context );
		if( !tools.m_editor.editing( ) ) {
			error = "Nothing is being edited.";
			return false;
		}

		trigger_set_t set = tools.m_editor.set( );
		set.m_name        = name;
		payload           = write_set( set );

		return true;
	}

	bool TriggerTools::share_preview( void* context, const std::string& payload, std::string& name,
	                                  std::string& summary, std::string& error ) {
		auto& tools = *static_cast< TriggerTools* >( context );

		// as practice only as making a set by hand: Run mode refuses it the same way.
		if( !tools.m_editor.editing( ) || !tools.allowed( ) ) {
			error = tools.m_editor.editing( ) ? tools.m_message : "Nothing is being edited.";
			return false;
		}

		trigger_set_t set;
		std::string   reason;

		if( !read_set( payload.data( ), payload.size( ), set, reason ) ) {
			error = "This trigger set can't be read: " + reason + ".";
			return false;
		}

		if( set.m_rules.size( ) > Matcher::max_rules ) {
			error = "This trigger set has more than " + std::to_string( Matcher::max_rules ) +
			        " rules, more than the client matches.";

			return false;
		}

		const std::string& map = tools.m_editor.map( );
		if( std::find( set.m_maps.begin( ), set.m_maps.end( ), map ) == set.m_maps.end( ) ) {
			std::string maps;

			for( const std::string& other : set.m_maps )
				maps += ( maps.empty( ) ? "" : ", " ) + other;

			error = "This set is for " + maps + ", not " + map + ". Load that map to import it.";
			return false;
		}

		// what Cancel in the panel puts back; the last action's message is stale.
		tools.quiet( );
		tools.m_before       = tools.m_editor.set( );
		tools.m_before_dirty = tools.m_editor.dirty( );
		tools.m_editor.replace( set, true );
		tools.redraw( );
		tools.publish( );

		std::size_t splits{ };

		for( const rule_t& rule : set.m_rules )
			splits += ( rule.m_action == action_t::inherit ? set.m_default_action : rule.m_action ) == action_t::split
			              ? 1
			              : 0;

		name    = set.m_name;
		summary = std::to_string( set.m_rules.size( ) ) + ( set.m_rules.size( ) == 1 ? " rule" : " rules" ) + " for " +
		          map + ", " + std::to_string( splits ) + ( splits == 1 ? " split" : " splits" ) +
		          ". Import saves it as your own set for this map.";

		return true;
	}

	bool TriggerTools::share_keep( void* context, const std::string& name, std::string& error ) {
		auto& tools = *static_cast< TriggerTools* >( context );
		if( !tools.allowed( ) || !tools.m_editor.set_name( name.c_str( ) ) || !tools.save( ) ) {
			error = tools.m_message;
			return false;
		}

		tools.m_before = { };
		return true;
	}

	void TriggerTools::share_drop( void* context ) {
		auto& tools = *static_cast< TriggerTools* >( context );
		if( tools.m_editor.editing( ) )
			tools.m_editor.replace( tools.m_before, tools.m_before_dirty );

		tools.m_before = { };
		tools.redraw( );
		tools.publish( );
	}
}
