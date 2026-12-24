#include "trigger_tools.h"

#include "callback.h"
#include "hud/share_code.h"
#include "screen_input.h"
#include "settings/keyboard.h"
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

		// the mouse's place from the panel's events, in whole pixels.
		bool argument_point( const char* const* arguments, std::size_t count, float& x, float& y ) noexcept {
			std::int32_t across{ }, down{ };
			if( !argument_number( arguments, count, across, 0 ) || !argument_number( arguments, count, down, 1 ) )
				return false;

			x = static_cast< float >( across );
			y = static_cast< float >( down );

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

		// the rows stay where they are from now on: the UI keeps pointers to them.
		m_rule_rows.assign( Matcher::max_rules, editor_rule_row_t{ } );
		m_input_rows.assign( InputLog::capacity, editor_input_row_t{ } );

		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		model_binder_t bind{ ui, m_model, this };

		// the set, its rules and the inputs that fired.
		bind.list( "rules", rule_fields, m_rule_rows.data( ), m_rule_count );
		bind.list( "inputs", input_fields, m_input_rows.data( ), m_input_count );
		bind.value( "title", m_title );
		bind.value( "origin", m_origin );
		bind.value( "message", m_message );
		bind.value( "inputs_reason", m_inputs_reason );
		bind.value( "input_total", m_input_total );
		bind.value( "dirty", m_dirty );
		bind.value( "can_pick", m_can_pick );
		bind.value( "can_undo", m_can_undo );

		// the selected rule.
		bind.value( "has_selection", m_has_selection );
		bind.value( "selected_name", m_selected_name );
		bind.value( "selected_kind", m_selected_kind );
		bind.value( "selected_action", m_selected_action );
		bind.value( "selected_zone", m_selected_zone );
		bind.value( "zone_text", m_zone_text );
		bind.value( "zone_centre", m_zone_centre );
		bind.value( "zone_size", m_zone_size );
		bind.value( "zone_turn", m_zone_turn );

		// how the panel shows.
		bind.value( "inputs_open", m_inputs_open );
		bind.value( "stop_prompt", m_stop_prompt );
		bind.value( "panel_left", m_panel_left );
		bind.value( "collapsed", m_collapsed );
		bind_events( bind );

		// the Share panel on it.
		share::SharePanel::sources_t sources{ };
		sources.m_ui        = &ui;
		sources.m_model     = m_model;
		sources.m_kind      = share::kind_t::trigger_set;
		sources.m_version   = format_version;
		sources.m_user_data = m_sources.m_user_data;

		sources.m_actions.m_name    = member_callback< &TriggerTools::share_name >;
		sources.m_actions.m_export  = member_callback< &TriggerTools::share_export >;
		sources.m_actions.m_preview = member_callback< &TriggerTools::share_preview >;
		sources.m_actions.m_keep    = member_callback< &TriggerTools::share_keep >;
		sources.m_actions.m_drop    = member_callback< &TriggerTools::share_drop >;
		sources.m_actions.m_context = this;

		bind.also( m_share.bind( sources ) );

		return bind.m_bound && ui.add_screen( screen_id, document );
	}

	void TriggerTools::bind_events( model_binder_t& bind ) {
		// the list of rules.
		bind.event< &TriggerTools::on_select >( "select" );
		bind.event< &TriggerTools::on_up >( "up" );
		bind.event< &TriggerTools::on_down >( "down" );
		bind.event< &TriggerTools::remove_selected >( "remove" );

		// the selected rule.
		bind.event( "rename", member_callback< &TriggerTools::on_rename > );
		bind.event< &TriggerTools::on_action >( "action" );
		bind.event< &TriggerTools::on_rotate >( "rotate" );

		// new rules.
		bind.event< &TriggerTools::drop_zone >( "drop" );
		bind.event< &TriggerTools::add_crouch_fly >( "crouch_fly" );
		bind.event< &TriggerTools::on_pick >( "pick" );
		bind.event< &TriggerTools::on_inputs >( "inputs" );

		// Stop editing, and its prompt's answers.
		bind.event< &TriggerTools::save >( "save" );
		bind.event< &TriggerTools::undo >( "undo" );
		bind.event< &TriggerTools::request_stop >( "stop" );
		bind.event< &TriggerTools::on_save_stop >( "save_stop" );
		bind.event< &TriggerTools::on_discard >( "discard" );
		bind.event< &TriggerTools::on_cancel >( "cancel" );

		// the panel itself.
		bind.event< &TriggerTools::on_side >( "side" );
		bind.event< &TriggerTools::on_collapse >( "collapse" );
		bind.event< &TriggerTools::close >( "close" );

		// the mouse in the world, and the keys.
		bind.event( "press", member_callback< &TriggerTools::on_press > );
		bind.event( "drag", member_callback< &TriggerTools::on_drag > );
		bind.event< &TriggerTools::release >( "release" );
		bind.event( "key", member_callback< &TriggerTools::on_key > );
	}

	// ---- its buttons ----------------------------------------------------------------

	void TriggerTools::on_select( std::int32_t index ) {
		if( !m_editor.select( index ) )
			return;

		m_editor.seal( );
		quiet( );
		redraw( );
		publish( );
	}

	void TriggerTools::on_up( ) {
		reorder( -1 );
	}

	void TriggerTools::on_down( ) {
		reorder( 1 );
	}

	void TriggerTools::on_rename( const char* const* arguments, std::size_t count ) {
		if( count > 0 && arguments[ 0 ] )
			rename( arguments[ 0 ] );
	}

	void TriggerTools::on_action( std::int32_t action ) {
		if( action >= 0 && action < static_cast< std::int32_t >( action_t::count ) )
			set_action( static_cast< action_t >( action ) );
	}

	void TriggerTools::on_rotate( std::int32_t direction ) {
		if( direction != 0 )
			rotate( direction > 0 ? rotate_step : -rotate_step );
	}

	void TriggerTools::on_pick( std::int32_t index ) {
		if( index >= 0 )
			pick_input( static_cast< std::size_t >( index ) );
	}

	void TriggerTools::on_inputs( ) {
		show_inputs( !m_inputs_open );
	}

	void TriggerTools::on_save_stop( ) {
		answer_stop( stop_answer_t::save );
	}

	void TriggerTools::on_discard( ) {
		answer_stop( stop_answer_t::discard );
	}

	void TriggerTools::on_cancel( ) {
		answer_stop( stop_answer_t::cancel );
	}

	void TriggerTools::on_side( ) {
		set_panel_left( !m_panel_left );
	}

	void TriggerTools::on_collapse( ) {
		set_collapsed( !m_collapsed );
	}

	void TriggerTools::on_press( const char* const* arguments, std::size_t count ) {
		float x{ }, y{ };
		if( argument_point( arguments, count, x, y ) )
			press( x, y );
	}

	void TriggerTools::on_drag( const char* const* arguments, std::size_t count ) {
		float x{ }, y{ };
		if( argument_point( arguments, count, x, y ) )
			drag( x, y );
	}

	void TriggerTools::on_key( const char* const* arguments, std::size_t count ) {
		std::int32_t pressed{ }, control{ };
		argument_number( arguments, count, control, 1 );

		if( argument_number( arguments, count, pressed ) )
			key( pressed, control != 0 );
	}

	// Escape closes one thing at a time: Stop editing's prompt (Cancel), the
	// inputs' panel, then the editor's. the keys bound to p2sr_trigger edit and
	// zone work in the panel too.
	void TriggerTools::key( std::int32_t key, bool control ) {
		// the Share panel's name field takes the keys; Escape closes it.
		if( m_share.key( key ) )
			return;

		// what is the key bound to in the game?
		const std::int32_t code    = settings::typed_key( settings::key_from_ui( key ) );
		const char*        binding = nullptr;
		if( m_sources.m_binding && code != settings::key_none )
			binding = m_sources.m_binding( m_sources.m_context, code );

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

	// ---- opening it and how it shows ---------------------------------------------------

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
		dirty( "panel_left" );
	}

	void TriggerTools::set_collapsed( bool collapsed ) {
		m_collapsed = collapsed;
		update_shade( );
		dirty( "collapsed" );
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

	// ---- what it shows ----------------------------------------------------------------

	void TriggerTools::dirty( const char* name ) {
		if( m_model != invalid_model )
			m_sources.m_ui->dirty( m_model, name );
	}

	void TriggerTools::quiet( ) {
		if( !m_message[ 0 ] )
			return;

		m_message[ 0 ] = '\0';
		dirty( "message" );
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
		m_has_selection = m_editor.selected( ) >= 0;
		m_selected_zone = m_editor.selected_zone( ) != nullptr;

		// nothing, until it is known what is selected.
		copy_text( m_selected_kind, "Nothing selected" );
		m_selected_name[ 0 ] = '\0';
		m_selected_action    = 0;
		m_zone_text[ 0 ]     = '\0';
		m_zone_centre[ 0 ]   = '\0';
		m_zone_size[ 0 ]     = '\0';
		m_zone_turn[ 0 ]     = '\0';

		if( m_has_selection )
			publish_rule( m_editor.set( ).m_rules[ static_cast< std::size_t >( m_editor.selected( ) ) ] );
		else if( m_clicked >= 0 && static_cast< std::size_t >( m_clicked ) < m_entities.m_entities.size( ) )
			publish_map_trigger( m_entities.m_entities[ static_cast< std::size_t >( m_clicked ) ] );

		m_dirty    = m_editor.dirty( );
		m_can_undo = m_editor.can_undo( );

		dirty( "zone_text" );
		dirty( "zone_centre" );
		dirty( "zone_size" );
		dirty( "zone_turn" );
		dirty( "dirty" );
		dirty( "can_undo" );
	}

	void TriggerTools::publish_rule( const rule_t& rule ) {
		copy_text( m_selected_name, rule.m_name.c_str( ) );
		std::snprintf( m_selected_kind, sizeof( m_selected_kind ), "Selected  \xC2\xB7  %s",
		               kind_label( rule.m_kind ) );

		// a forced start is a start to the player.
		const action_t action = action_of( m_editor.set( ), rule );
		m_selected_action     = static_cast< std::int32_t >( action == action_t::force_start ? action_t::start : action );

		// where its zone is, or which input it waits for.
		if( m_selected_zone ) {
			const vector_t& centre = rule.m_zone.m_center;
			const vector_t& size   = rule.m_zone.m_size;
			std::snprintf( m_zone_centre, sizeof( m_zone_centre ), "%.0f %.0f %.0f", centre.m_x, centre.m_y,
			               centre.m_z );
			std::snprintf( m_zone_size, sizeof( m_zone_size ), "%.0f \xC3\x97 %.0f \xC3\x97 %.0f", size.m_x, size.m_y,
			               size.m_z );
			std::snprintf( m_zone_turn, sizeof( m_zone_turn ), "%.0f\xC2\xB0", rule.m_zone.m_angle );
		}
		else if( rule.m_kind == rule_kind_t::entity ) {
			const std::string& entity = rule.m_target_name.empty( ) ? rule.m_class_name : rule.m_target_name;
			std::snprintf( m_zone_text, sizeof( m_zone_text ), "%s %s", entity.c_str( ), rule.m_input_name.c_str( ) );
		}
	}

	// a map trigger no rule is tied to: what it is, and what it sends.
	void TriggerTools::publish_map_trigger( const map_entity_t& entity ) {
		copy_text( m_selected_kind, "Map trigger" );

		const char* separator = "";
		const char* target    = "";
		const char* input     = "";

		if( entity.m_output_count != 0 && entity.m_first_output < m_entities.m_outputs.size( ) ) {
			const map_output_t& sent = m_entities.m_outputs[ entity.m_first_output ];
			separator                = "  \xC2\xB7  ";
			target                   = sent.m_target;
			input                    = sent.m_input;
		}

		std::snprintf( m_zone_text, sizeof( m_zone_text ), "%s %s%s%s %s", entity.m_target_name, entity.m_class_name,
		               separator, target, input );
	}

	void TriggerTools::publish( ) {
		const trigger_set_t& set = m_editor.set( );

		// a row for each rule; none before the panel is there.
		m_rule_count = 0;

		for( std::size_t index = 0; index < set.m_rules.size( ) && index < m_rule_rows.size( ); ++index ) {
			const rule_t&      rule = set.m_rules[ index ];
			editor_rule_row_t& row  = m_rule_rows[ index ];

			row.m_index    = static_cast< std::int32_t >( index );
			row.m_selected = row.m_index == m_editor.selected( );
			row.m_zone     = uses_zone( rule.m_kind );
			row.m_missing  = m_entities_read && missing_from_map( rule, m_entities );
			copy_text( row.m_name, rule.m_name.c_str( ) );
			copy_text( row.m_kind, kind_label( rule.m_kind ) );
			copy_text( row.m_action, action_label( rule.m_action, set.m_default_action ) );
			++m_rule_count;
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

		// where the set came from.
		if( m_editor.previewing( ) )
			copy_text( m_origin, "An import, shown until you import or cancel it" );
		else if( m_editor.origin( ) == set_origin_t::user )
			copy_text( m_origin, "Your own set" );
		else if( m_editor.origin( ) == set_origin_t::base )
			copy_text( m_origin, "The community set: saving makes it your own" );
		else
			copy_text( m_origin, "A new set: drop a zone or pick an input" );

		publish_selection( );

		if( m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	void TriggerTools::publish_inputs( ) {
		// can inputs be seen at all?
		const char* reason{ };
		m_can_pick = inputs_available( reason );
		copy_text( m_inputs_reason, reason );
		m_input_total = static_cast< std::int32_t >( m_inputs.count( ) );

		// closed, the rows stay as they are while the panel fades.
		if( !m_inputs_open )
			return;

		// the newest first.
		m_input_count = 0;

		for( std::size_t index = 0; index < m_inputs.count( ) && index < m_input_rows.size( ); ++index ) {
			const logged_input_t& input = m_inputs.newest( index );
			editor_input_row_t&   row   = m_input_rows[ index ];
			const char*           name  = input.m_target_name[ 0 ] ? input.m_target_name : input.m_class_name;
			const char*           gap   = input.m_parameter[ 0 ] ? "  \xC2\xB7  " : "";

			row.m_index = static_cast< std::int32_t >( index );
			std::snprintf( row.m_name, sizeof( row.m_name ), "%s %s", name, input.m_input_name );
			std::snprintf( row.m_detail, sizeof( row.m_detail ), "%s%s%s", input.m_class_name, gap, input.m_parameter );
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

	namespace {
		std::string counted( std::size_t count, const char* one, const char* many ) {
			return std::to_string( count ) + ( count == 1 ? one : many );
		}

		// why the set can't be used on this map; empty when it can.
		std::string import_problem( const trigger_set_t& set, const std::string& map ) {
			if( set.m_rules.size( ) > Matcher::max_rules )
				return "This trigger set has more than " + std::to_string( Matcher::max_rules ) +
				       " rules, more than the client matches.";

			if( std::find( set.m_maps.begin( ), set.m_maps.end( ), map ) != set.m_maps.end( ) )
				return { };

			std::string maps;
			for( const std::string& other : set.m_maps )
				maps += ( maps.empty( ) ? "" : ", " ) + other;

			return "This set is for " + maps + ", not " + map + ". Load that map to import it.";
		}
	}

	void TriggerTools::share_name( std::string& name ) const {
		name = m_editor.set( ).m_name;
	}

	bool TriggerTools::share_export( const std::string& name, std::string& payload, std::string& error ) const {
		if( !m_editor.editing( ) ) {
			error = "Nothing is being edited.";
			return false;
		}

		trigger_set_t set = m_editor.set( );
		set.m_name        = name;
		payload           = write_set( set );

		return true;
	}

	bool TriggerTools::share_preview( const std::string& payload, std::string& name, std::string& summary,
	                                  std::string& error ) {
		if( !m_editor.editing( ) ) {
			error = "Nothing is being edited.";
			return false;
		}

		// as practice only as making a set by hand: Run mode refuses it the same way.
		if( !allowed( ) ) {
			error = m_message;
			return false;
		}

		// can this set be used here?
		trigger_set_t set;
		std::string   reason;

		if( !read_set( payload.data( ), payload.size( ), set, reason ) ) {
			error = "This trigger set can't be read: " + reason + ".";
			return false;
		}

		const std::string& map     = m_editor.map( );
		const std::string  problem = import_problem( set, map );
		if( !problem.empty( ) ) {
			error = problem;
			return false;
		}

		// show it.
		quiet( );
		m_editor.preview_import( set );
		redraw( );
		publish( );

		// say what it holds, and what Import does with it.
		std::size_t splits{ };
		for( const rule_t& rule : set.m_rules )
			splits += action_of( set, rule ) == action_t::split ? 1 : 0;

		const bool  replaces = m_editor.origin( ) == set_origin_t::user;
		const char* outcome  = replaces ? "Import replaces your own set for this map."
		                                : "Import saves it as your own set for this map.";

		name    = set.m_name;
		summary = counted( set.m_rules.size( ), " rule", " rules" ) + " for " + map + ", " +
		          counted( splits, " split", " splits" ) + ". " + outcome;

		return true;
	}

	bool TriggerTools::share_keep( const std::string& name, std::string& error ) {
		if( !allowed( ) || !m_editor.set_name( name.c_str( ) ) || !save_set( ) ) {
			error = m_message;
			return false;
		}

		return true;
	}

	void TriggerTools::share_drop( ) {
		quiet( );
		m_editor.drop_import( );
		redraw( );
		publish( );
	}
}
