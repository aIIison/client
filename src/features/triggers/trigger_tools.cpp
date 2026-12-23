#include "trigger_tools.h"

#include "run/run_mode.h"
#include "hud/share_code.h"
#include "screen_input.h"
#include "settings/settings_keys.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <system_error>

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

		// what the practice-only message calls the tools.
		constexpr const char* editor_tool{ "the trigger editor" };
		constexpr const char* view_tool{ "the trigger view" };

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

		// whether a label standing on point covers the screen point x, y: its
		// pill as the UI draws it (world_labels.cpp) when nothing pushes it up,
		// its text's width estimated. depth is the point's.
		bool label_covers( const vector_t& point, const char* text, const view_matrix_t& view, float width,
		                   float height, float x, float y, float& depth ) noexcept {
			float label_x{ };
			float label_y{ };
			if( !world_to_screen( view, point, width, height, label_x, label_y, depth ) )
				return false;

			const float dp   = height / 900.0f;
			const float half = ( 34.0f + 7.0f * static_cast< float >( std::strlen( text ) ) ) * dp / 2.0f;
			return x >= label_x - half && x <= label_x + half && y >= label_y - 32.0f * dp && y <= label_y - 6.0f * dp;
		}

		// a map entity's box as a zone.
		zone_t entity_zone( const map_entity_t& entity ) noexcept {
			return { entity.m_center, entity.m_size, entity.m_yaw };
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

	TriggerTools::~TriggerTools( ) {
		remove( );
	}

	bool TriggerTools::install( const tools_sources_t& sources ) {
		remove( );
		if( !sources.m_events || !sources.m_state || !sources.m_user_data )
			return false;

		m_sources = sources;
		bool ok   = sources.m_events->add_listener< map_loaded_event_t >( &on_map_loaded, this ) &&
		          sources.m_events->add_listener< level_start_event_t >( &on_level_start, this ) &&
		          sources.m_events->add_listener< level_end_event_t >( &on_level_end, this );
		if( Config* config = sources.m_config ) {
			m_every_setting = config->find( every_trigger_setting );
			if( m_every_setting == invalid_setting ) {
				setting_info_t info{ };
				info.m_name        = every_trigger_setting;
				info.m_owner       = "client";
				info.m_section     = "Triggers";
				info.m_label       = "Show every map trigger";
				info.m_description = "Show triggers also draws every other trigger of the map, in grey, not only the "
				                     "ones your splits are tied to (Practice mode).";
				info.m_type        = setting_type_t::toggle;
				m_every_setting    = config->add( info );
			}
			m_every     = m_every_setting != invalid_setting && config->toggle( m_every_setting );
			m_listening = config->add_listener( &on_setting, this );
			ok          = ok && m_every_setting != invalid_setting && m_listening;
		}
		if( sources.m_ui )
			ok = ok && bind_panel( );

		m_installed = true;
		if( !ok )
			remove( );

		return ok;
	}

	bool TriggerTools::bind_panel( ) {
		Ui& ui = *m_sources.m_ui;
		m_rule_rows.assign( Matcher::max_rules, editor_rule_row_t{ } );
		m_input_rows.assign( InputLog::capacity, editor_input_row_t{ } );
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		bool bound = ui.bind_list( m_model, "rules", rule_fields, sizeof( rule_fields ) / sizeof( rule_fields[ 0 ] ),
		                           m_rule_rows.data( ), sizeof( editor_rule_row_t ), &m_rule_count ) &&
		             ui.bind_list( m_model, "inputs", input_fields,
		                           sizeof( input_fields ) / sizeof( input_fields[ 0 ] ), m_input_rows.data( ),
		                           sizeof( editor_input_row_t ), &m_input_count ) &&
		             ui.bind_text( m_model, "title", m_title, sizeof( m_title ) ) &&
		             ui.bind_text( m_model, "origin", m_origin, sizeof( m_origin ) ) &&
		             ui.bind_text( m_model, "message", m_message, sizeof( m_message ) ) &&
		             ui.bind_text( m_model, "inputs_reason", m_inputs_reason, sizeof( m_inputs_reason ) ) &&
		             ui.bind_text( m_model, "selected_name", m_selected_name, sizeof( m_selected_name ) ) &&
		             ui.bind_text( m_model, "selected_kind", m_selected_kind, sizeof( m_selected_kind ) ) &&
		             ui.bind_text( m_model, "zone_text", m_zone_text, sizeof( m_zone_text ) ) &&
		             ui.bind_integer( m_model, "selected_action", &m_selected_action ) &&
		             ui.bind_toggle( m_model, "dirty", &m_dirty ) &&
		             ui.bind_toggle( m_model, "has_selection", &m_has_selection ) &&
		             ui.bind_toggle( m_model, "selected_zone", &m_selected_zone ) &&
		             ui.bind_toggle( m_model, "can_pick", &m_can_pick ) &&
		             ui.bind_integer( m_model, "input_total", &m_input_total ) &&
		             ui.bind_toggle( m_model, "inputs_open", &m_inputs_open ) &&
		             ui.bind_text( m_model, "zone_centre", m_zone_centre, sizeof( m_zone_centre ) ) &&
		             ui.bind_text( m_model, "zone_size", m_zone_size, sizeof( m_zone_size ) ) &&
		             ui.bind_text( m_model, "zone_turn", m_zone_turn, sizeof( m_zone_turn ) ) &&
		             ui.bind_toggle( m_model, "can_undo", &m_can_undo ) &&
		             ui.bind_toggle( m_model, "stop_prompt", &m_stop_prompt ) &&
		             ui.bind_toggle( m_model, "panel_left", &m_panel_left ) &&
		             ui.bind_toggle( m_model, "collapsed", &m_collapsed );

		const auto event = [ this, &ui, &bound ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( m_model, name, callback, this );
		};
		event( "select", []( void* context, const char* const* arguments, std::size_t count ) {
			auto&        tools = *static_cast< TriggerTools* >( context );
			std::int32_t index{ -1 };
			if( argument_number( arguments, count, index ) && tools.m_editor.select( index ) ) {
				tools.m_editor.seal( );
				tools.quiet( );
				tools.redraw( );
				tools.publish( );
			}
		} );
		event( "up", []( void* context, const char* const*, std::size_t ) {
			static_cast< TriggerTools* >( context )->reorder( -1 );
		} );
		event( "down", []( void* context, const char* const*, std::size_t ) {
			static_cast< TriggerTools* >( context )->reorder( 1 );
		} );
		event( "remove", []( void* context, const char* const*, std::size_t ) {
			static_cast< TriggerTools* >( context )->remove_selected( );
		} );
		event( "rename", []( void* context, const char* const* arguments, std::size_t count ) {
			if( count > 0 && arguments[ 0 ] )
				static_cast< TriggerTools* >( context )->rename( arguments[ 0 ] );
		} );
		event( "action", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t action{ -1 };
			if( argument_number( arguments, count, action ) && action >= 0 &&
			    action < static_cast< std::int32_t >( action_t::count ) )
				static_cast< TriggerTools* >( context )->set_action( static_cast< action_t >( action ) );
		} );
		event( "rotate", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t direction{ };
			if( argument_number( arguments, count, direction ) && direction != 0 )
				static_cast< TriggerTools* >( context )->rotate( direction > 0 ? rotate_step : -rotate_step );
		} );
		event( "drop", []( void* context, const char* const*, std::size_t ) {
			static_cast< TriggerTools* >( context )->drop_zone( );
		} );
		event( "crouch_fly", []( void* context, const char* const*, std::size_t ) {
			static_cast< TriggerTools* >( context )->add_crouch_fly( );
		} );
		event( "pick", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t index{ -1 };
			if( argument_number( arguments, count, index ) && index >= 0 )
				static_cast< TriggerTools* >( context )->pick_input( static_cast< std::size_t >( index ) );
		} );
		event( "inputs", []( void* context, const char* const*, std::size_t ) {
			auto& tools = *static_cast< TriggerTools* >( context );
			tools.show_inputs( !tools.m_inputs_open );
		} );
		event( "save", []( void* context, const char* const*, std::size_t ) {
			static_cast< TriggerTools* >( context )->save( );
		} );
		event( "undo", []( void* context, const char* const*, std::size_t ) {
			static_cast< TriggerTools* >( context )->undo( );
		} );
		// Stop editing, and its prompt's answers.
		event( "stop", []( void* context, const char* const*, std::size_t ) {
			static_cast< TriggerTools* >( context )->request_stop( );
		} );
		event( "save_stop", []( void* context, const char* const*, std::size_t ) {
			static_cast< TriggerTools* >( context )->answer_stop( stop_answer_t::save );
		} );
		event( "discard", []( void* context, const char* const*, std::size_t ) {
			static_cast< TriggerTools* >( context )->answer_stop( stop_answer_t::discard );
		} );
		event( "cancel", []( void* context, const char* const*, std::size_t ) {
			static_cast< TriggerTools* >( context )->answer_stop( stop_answer_t::cancel );
		} );
		event( "side", []( void* context, const char* const*, std::size_t ) {
			auto& tools = *static_cast< TriggerTools* >( context );
			tools.set_panel_left( !tools.m_panel_left );
		} );
		event( "collapse", []( void* context, const char* const*, std::size_t ) {
			auto& tools = *static_cast< TriggerTools* >( context );
			tools.set_collapsed( !tools.m_collapsed );
		} );
		event( "close", []( void* context, const char* const*, std::size_t ) {
			static_cast< TriggerTools* >( context )->close( );
		} );
		event( "press", []( void* context, const char* const* arguments, std::size_t count ) {
			float x{ };
			float y{ };
			if( argument_float( arguments, count, 0, x ) && argument_float( arguments, count, 1, y ) )
				static_cast< TriggerTools* >( context )->press( x, y );
		} );
		event( "drag", []( void* context, const char* const* arguments, std::size_t count ) {
			float x{ };
			float y{ };
			if( argument_float( arguments, count, 0, x ) && argument_float( arguments, count, 1, y ) )
				static_cast< TriggerTools* >( context )->drag( x, y );
		} );
		event( "release", []( void* context, const char* const*, std::size_t ) {
			static_cast< TriggerTools* >( context )->release( );
		} );
		// Ctrl+Z undoes. Escape answers Stop editing's prompt with Cancel
		// first, then closes the inputs' panel, then the editor's; a key bound
		// to p2sr_trigger edit closes the editor's, and one bound to
		// p2sr_trigger zone works in it too.
		event( "key", []( void* context, const char* const* arguments, std::size_t count ) {
			auto&        tools = *static_cast< TriggerTools* >( context );
			std::int32_t key{ };
			std::int32_t control{ };
			argument_number( arguments, count, control, 1 );
			if( !argument_number( arguments, count, key ) )
				return;

			const std::int32_t code    = settings::key_from_ui( key );
			const char*        binding = tools.m_sources.m_binding && code != settings::key_none
			                                 ? tools.m_sources.m_binding( tools.m_sources.m_context, code )
			                                 : nullptr;
			// the Share panel's name field takes the keys; Escape closes it.
			if( tools.m_share.key( key ) )
				return;
			if( control != 0 && key == ui_key::z )
				tools.undo( );
			else if( key == ui_key::escape && tools.m_stop_prompt )
				tools.answer_stop( stop_answer_t::cancel );
			else if( key == ui_key::escape && tools.m_inputs_open )
				tools.show_inputs( false );
			else if( key == ui_key::escape || settings::bind_has( binding, "p2sr_trigger edit" ) )
				tools.close( );
			else if( settings::bind_has( binding, "p2sr_trigger zone" ) )
				tools.drop_zone( );
		} );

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
		bound = bound && m_share.bind( share_sources );

		return bound && ui.add_screen( screen_id, document );
	}

	void TriggerTools::remove( ) {
		if( !m_installed )
			return;

		if( m_logging )
			m_sources.m_events->remove_listener< entity_input_event_t >( &on_entity_input, this );
		m_sources.m_events->remove_listener< map_loaded_event_t >( &on_map_loaded, this );
		m_sources.m_events->remove_listener< level_start_event_t >( &on_level_start, this );
		m_sources.m_events->remove_listener< level_end_event_t >( &on_level_end, this );
		if( m_listening && m_sources.m_config )
			m_sources.m_config->remove_listener( &on_setting, this );
		if( m_drawn && m_sources.m_draw )
			m_sources.m_draw->clear( draw_layer_t::triggers );
		if( m_sources.m_draw )
			m_sources.m_draw->set_label_shade( shade_side_t::none, 0.0f );
		m_share.unbind( );
		if( m_model != invalid_model ) {
			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}
		m_editor.end( );
		m_inputs.clear( );
		forget_entities( );
		m_every_setting = invalid_setting;
		m_listening     = false;
		m_level_running = false;
		m_view_set      = { };
		m_view_loaded   = false;
		m_logging       = false;
		m_drawn         = false;
		m_open          = false;
		m_stop_prompt   = false;
		m_model         = invalid_model;
		m_installed     = false;
	}

	void TriggerTools::set_editor_enabled( bool enabled ) {
		m_editor_enabled.store( enabled, std::memory_order_relaxed );
		if( enabled || !m_editor.editing( ) )
			return;

		const bool dirty = m_editor.dirty( );
		stop( );
		if( dirty )
			say( "The trigger editor was switched off: unsaved trigger edits were dropped." );
	}

	void TriggerTools::set_view_enabled( bool enabled ) {
		if( m_view_enabled.exchange( enabled, std::memory_order_relaxed ) == enabled )
			return;

		load_view( );
		load_entities( );
		redraw( );
	}

	// ---- the session ----------------------------------------------------------------

	bool TriggerTools::allowed( ) {
		if( !m_installed )
			return false;
		if( m_editor_enabled.load( std::memory_order_relaxed ) )
			return true;

		const run_mode_t mode = m_sources.m_mode ? m_sources.m_mode( m_sources.m_context ) : run_mode_t::practice;
		if( !run_mode::require_practice( mode, editor_tool ) )
			say( "The trigger editor is a practice tool: switch to Practice mode to use it." );
		else
			say( "The trigger editor is switched off." );

		return false;
	}

	bool TriggerTools::begin( ) {
		if( m_editor.editing( ) )
			return true;
		if( !allowed( ) )
			return false;
		if( !m_map[ 0 ] ) {
			say( "Load a map to edit its split triggers." );
			return false;
		}

		// the set the matcher would use: the user's file, else the base set.
		trigger_set_t   set;
		std::string     error;
		std::error_code exists_error;
		if( load_for_map( m_sources.m_user_data, m_map, set, error ) ) {
			const bool user = std::filesystem::is_regular_file(
			    std::filesystem::u8path( user_path( m_sources.m_user_data, m_map ) ), exists_error );
			m_editor.begin( m_map, &set, user ? set_origin_t::user : set_origin_t::base );
		} else if( error.empty( ) )
			m_editor.begin( m_map, nullptr, set_origin_t::none );
		else {
			// a broken file is shown rather than replaced by an empty set.
			say( ( "Your set for this map can't be read; fix it or revert it on the Triggers page: " + error )
			         .c_str( ) );
			return false;
		}

		// the map's own triggers, when the level runs already: read again, as
		// one can have removed itself since the level started.
		load_entities( );

		// the inputs that fire from now on can become splits.
		if( !m_logging )
			m_logging = m_sources.m_events->add_listener< entity_input_event_t >( &on_entity_input, this );
		m_message[ 0 ] = '\0';
		redraw( );
		publish( );
		return true;
	}

	bool TriggerTools::edit( ) {
		const bool editing = m_editor.editing( );
		if( !begin( ) )
			return false;
		if( editing ) {
			load_entities( );
			redraw( );
		}

		return open( );
	}

	void TriggerTools::stop( ) {
		m_stop_prompt = false;
		m_share.close( );
		if( m_logging )
			m_sources.m_events->remove_listener< entity_input_event_t >( &on_entity_input, this );
		m_logging = false;
		m_drag    = handle_t::count;
		m_editor.end( );
		close( );
		redraw( );
		publish( );
	}

	bool TriggerTools::request_stop( ) {
		if( !m_editor.dirty( ) ) {
			stop( );
			return true;
		}

		// the prompt takes the place of the panel's buttons.
		m_share.close( );
		m_stop_prompt = true;
		if( m_model != invalid_model )
			m_sources.m_ui->dirty( m_model, "stop_prompt" );
		return false;
	}

	void TriggerTools::answer_stop( stop_answer_t answer ) {
		if( !m_stop_prompt )
			return;

		m_stop_prompt = false;
		if( m_model != invalid_model )
			m_sources.m_ui->dirty( m_model, "stop_prompt" );
		// a save that fails says why and keeps the edit.
		if( answer == stop_answer_t::save && save( ) ) {
			stop( );
			if( m_model != invalid_model )
				m_sources.m_ui->toast( "Trigger set saved; the next attempt uses it.", toast_t::info );
		} else if( answer == stop_answer_t::discard )
			stop( );
	}

	bool TriggerTools::undo( ) {
		if( !m_editor.editing( ) || m_share.showing( ) || !m_editor.can_undo( ) )
			return false;

		// "Removed Split 2" reads "Undone: removed Split 2."
		std::string label = m_editor.undo_label( );
		if( !label.empty( ) && label[ 0 ] >= 'A' && label[ 0 ] <= 'Z' )
			label[ 0 ] = static_cast< char >( label[ 0 ] - 'A' + 'a' );
		m_editor.undo( );
		m_drag    = handle_t::count;
		m_clicked = -1;
		say( ( "Undone: " + label + "." ).c_str( ) );
		redraw( );
		publish( );
		return true;
	}

	bool TriggerTools::drop_zone( ) {
		if( !begin( ) )
			return false;
		if( !m_editor.add_zone( m_sources.m_state->m_player.m_position ) ) {
			say( "The set is full; remove a rule first." );
			return false;
		}

		show_added( " where you stand" );
		return true;
	}

	bool TriggerTools::add_crouch_fly( ) {
		if( !begin( ) )
			return false;
		if( !m_editor.add_crouch_fly( ) ) {
			say( "The set is full; remove a rule first." );
			return false;
		}

		show_added( "" );
		return true;
	}

	void TriggerTools::show_added( const char* where ) {
		char text[ 128 ];
		std::snprintf( text, sizeof( text ), "Added %s%s. Save to use it.",
		               m_editor.set( ).m_rules.back( ).m_name.c_str( ), where );
		say( text );
		redraw( );
		publish( );
	}

	bool TriggerTools::rename( const char* name ) {
		const std::int32_t selected = m_editor.selected( );
		if( selected < 0 || !m_editor.rename( static_cast< std::size_t >( selected ), name ) )
			return false;

		// the name field keeps what is typed; the list and the label follow.
		redraw( );
		publish( );
		return true;
	}

	bool TriggerTools::set_action( action_t action ) {
		const std::int32_t selected = m_editor.selected( );
		if( selected < 0 || !m_editor.set_action( static_cast< std::size_t >( selected ), action ) )
			return false;

		publish( );
		return true;
	}

	bool TriggerTools::rotate( float degrees ) {
		const std::int32_t selected = m_editor.selected( );
		if( selected < 0 || !m_editor.rotate_zone( static_cast< std::size_t >( selected ), degrees ) )
			return false;

		redraw( );
		publish_selection( );
		return true;
	}

	bool TriggerTools::reorder( std::int32_t by ) {
		const std::int32_t selected = m_editor.selected( );
		if( selected < 0 || !m_editor.reorder( static_cast< std::size_t >( selected ), by ) )
			return false;

		redraw( );
		publish( );
		return true;
	}

	bool TriggerTools::remove_selected( ) {
		const std::int32_t selected = m_editor.selected( );
		if( selected < 0 || static_cast< std::size_t >( selected ) >= m_editor.set( ).m_rules.size( ) )
			return false;

		const std::string name = m_editor.set( ).m_rules[ static_cast< std::size_t >( selected ) ].m_name;
		if( !m_editor.remove( static_cast< std::size_t >( selected ) ) )
			return false;

		say( ( "Removed " + name + ". Undo or Ctrl+Z puts it back." ).c_str( ) );
		redraw( );
		publish( );
		return true;
	}

	bool TriggerTools::inputs_available( const char*& reason ) const noexcept {
		reason = "";
		if( m_sources.m_events && m_sources.m_events->available( event_t::entity_input ) )
			return true;

		// docs/re/coop.md: entity inputs run only in the host's server.dll.
		if( m_sources.m_state && m_sources.m_state->m_coop_role == coop_role_t::guest )
			reason = "As a coop guest, entity inputs run only on the host's server, so they can't be picked here. "
			         "Zones still work.";
		else
			reason = "Entity inputs can't be seen in this game session. Zones still work.";

		return false;
	}

	bool TriggerTools::pick_input( std::size_t index ) {
		const char* reason{ };
		if( !inputs_available( reason ) ) {
			say( reason );
			return false;
		}
		if( !m_editor.editing( ) || index >= m_inputs.count( ) || !m_editor.add_input( m_inputs.newest( index ) ) ) {
			say( "That input can't become a split (the set may be full)." );
			return false;
		}

		show_added( "" );
		return true;
	}

	bool TriggerTools::save( ) {
		std::string error;
		if( !m_editor.editing( ) || !m_editor.save( m_sources.m_user_data, error ) ) {
			say( error.empty( ) ? "Nothing is being edited." : ( "Not saved: " + error ).c_str( ) );
			return false;
		}

		// test at once: the matcher and the view read the saved file again.
		if( m_sources.m_reload )
			m_sources.m_reload( m_sources.m_context );
		load_view( );
		say( "Saved to your own set; the next attempt uses it." );
		publish( );
		return true;
	}

	// ---- the Share panel -----------------------------------------------------------------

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

	// ---- the mouse in the world ---------------------------------------------------------

	void TriggerTools::press( float x, float y ) {
		m_drag = handle_t::count;
		// the zones hold still while the Share panel shows.
		if( m_share.showing( ) )
			return;

		view_matrix_t view{ };
		float         width{ };
		float         height{ };
		if( !m_editor.editing( ) || !m_sources.m_view || !m_sources.m_view( m_sources.m_context, view, width, height ) )
			return;

		// a handle of the selected zone first, else what is there is selected.
		if( const zone_t* zone = m_editor.selected_zone( ) )
			m_drag = pick_handle( *zone, view, width, height, x, y, handle_pick_radius );
		if( m_drag != handle_t::count )
			return;

		m_editor.seal( );
		quiet( );
		select_at( view, width, height, x, y );
		// on the zone's centre, the same press moves it.
		const zone_t* zone = m_editor.selected_zone( );
		if( zone && pick_handle( *zone, view, width, height, x, y, handle_pick_radius ) == handle_t::centre )
			m_drag = handle_t::centre;
		redraw( );
		publish( );
	}

	void TriggerTools::select_at( const view_matrix_t& view, float width, float height, float x, float y ) {
		vector_t     origin{ };
		vector_t     direction{ };
		const bool   ray = screen_ray( view, x, y, width, height, origin, direction );
		std::int32_t rule{ -1 };
		std::int32_t clicked{ -1 };
		float        nearest{ 1e9f };
		bool         on_label{ };
		// labels are drawn over the boxes, so one there wins; then the nearer.
		const auto consider = [ & ]( const zone_t& box, const char* label, std::int32_t its_rule,
		                             std::int32_t entity ) {
			const vector_t top{ box.m_center.m_x, box.m_center.m_y, box.m_center.m_z + box.m_size.m_z / 2.0f };
			float          distance{ -1.0f };
			const bool     labelled = label && label_covers( top, label, view, width, height, x, y, distance );
			if( !labelled )
				distance = ray ? zone_distance( box, origin, direction ) : -1.0f;
			if( distance < 0.0f || ( on_label && !labelled ) || ( on_label == labelled && distance >= nearest ) )
				return;

			on_label = labelled;
			nearest  = distance;
			rule     = its_rule;
			clicked  = entity;
		};

		const trigger_set_t& set = m_editor.set( );
		for( std::size_t index = 0; index < set.m_rules.size( ); ++index ) {
			const rule_t& candidate = set.m_rules[ index ];
			if( has_zone( candidate.m_kind ) )
				consider( candidate.m_zone, candidate.m_name.c_str( ), static_cast< std::int32_t >( index ), -1 );
		}
		for( const map_pick_t& pick : m_picks ) {
			const bool tied = pick.m_rule >= 0 && static_cast< std::size_t >( pick.m_rule ) < set.m_rules.size( );
			if( pick.m_entity < m_entities.m_entities.size( ) )
				consider( entity_zone( m_entities.m_entities[ pick.m_entity ] ),
				          tied ? set.m_rules[ static_cast< std::size_t >( pick.m_rule ) ].m_name.c_str( ) : nullptr,
				          tied ? pick.m_rule : -1, tied ? -1 : static_cast< std::int32_t >( pick.m_entity ) );
		}

		m_editor.select( rule );
		m_clicked = clicked;
	}

	void TriggerTools::drag( float x, float y ) {
		const zone_t* current = m_editor.selected_zone( );
		view_matrix_t view{ };
		float         width{ };
		float         height{ };
		if( m_drag == handle_t::count || !current || !m_sources.m_view ||
		    !m_sources.m_view( m_sources.m_context, view, width, height ) )
			return;

		vector_t origin{ };
		vector_t direction{ };
		zone_t   zone = *current;
		if( !screen_ray( view, x, y, width, height, origin, direction ) ||
		    !drag_handle( zone, m_drag, origin, direction ) )
			return;

		m_editor.set_zone( static_cast< std::size_t >( m_editor.selected( ) ), zone );
		redraw( );
		publish_selection( );
	}

	// a drag ends: the next one is an undo step of its own.
	void TriggerTools::release( ) noexcept {
		m_drag = handle_t::count;
		m_editor.seal( );
	}

	bool TriggerTools::handle_on_screen( const char* name, float& x, float& y ) const {
		constexpr const char* names[]{ "right", "left", "front", "back", "top", "bottom", "centre" };
		static_assert( sizeof( names ) / sizeof( names[ 0 ] ) == static_cast< std::size_t >( handle_t::count ) );
		const zone_t* zone = m_editor.selected_zone( );
		view_matrix_t view{ };
		float         width{ };
		float         height{ };
		if( !zone || !name || !m_sources.m_view || !m_sources.m_view( m_sources.m_context, view, width, height ) )
			return false;

		for( std::size_t index = 0; index < static_cast< std::size_t >( handle_t::count ); ++index ) {
			if( std::strcmp( name, names[ index ] ) == 0 )
				return world_to_screen( view, handle_point( *zone, static_cast< handle_t >( index ) ), width, height, x,
				                        y );
		}

		return false;
	}

	// ---- the panel and the overlay ----------------------------------------------------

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

	void TriggerTools::refresh_view( ) {
		load_view( );
		redraw( );
	}

	void TriggerTools::load_view( ) {
		m_view_set    = { };
		m_view_loaded = false;
		if( !m_view_enabled.load( std::memory_order_relaxed ) || !m_map[ 0 ] )
			return;

		std::string error;
		m_view_loaded = load_for_map( m_sources.m_user_data, m_map, m_view_set, error );
	}

	void TriggerTools::load_entities( ) {
		if( !m_sources.m_map_entities || ( !m_view_enabled.load( std::memory_order_relaxed ) && !m_editor.editing( ) ) )
			return;

		const char* reason{ "" };
		m_clicked         = -1;
		m_entities_read   = m_sources.m_map_entities( m_sources.m_context, m_entities, reason );
		m_entities_reason = reason ? reason : "";

		// the level can start before the server ran its first frame: read
		// again once it has. until then a frame listener checks one flag.
		const bool server_runs = !m_sources.m_state || m_sources.m_state->m_server_visible;
		if( !m_entities_read && m_level_running && !server_runs && !m_waiting )
			m_waiting = m_sources.m_events->add_listener< frame_event_t >( &on_frame, this );
	}

	void TriggerTools::stop_waiting( ) {
		if( m_waiting )
			m_sources.m_events->remove_listener< frame_event_t >( &on_frame, this );
		m_waiting = false;
	}

	void TriggerTools::forget_entities( ) {
		stop_waiting( );
		m_entities.m_entities.clear( );
		m_entities.m_outputs.clear( );
		m_picks.clear( );
		m_clicked         = -1;
		m_entities_read   = false;
		m_entities_reason = "";
	}

	void TriggerTools::redraw( ) {
		WorldDraw* draw = m_sources.m_draw;
		if( !draw )
			return;

		// every map trigger shows on a map without a set too.
		const bool editing = m_editor.editing( );
		const bool viewing = m_view_enabled.load( std::memory_order_relaxed ) &&
		                     ( m_view_loaded || ( m_every && m_entities_read ) );
		// off: the overlay is cleared once and then left alone.
		if( !editing && !viewing ) {
			if( m_drawn )
				draw->clear( draw_layer_t::triggers );
			m_drawn = false;
			return;
		}

		// the zones first, then the map triggers the rules are tied to, then
		// the rest: a full overlay leaves out the least useful.
		draw->clear( draw_layer_t::triggers );
		const trigger_set_t& set      = editing ? m_editor.set( ) : m_view_set;
		const std::int32_t   selected = editing ? m_editor.selected( ) : -1;
		draw_set( *draw, set, selected, editing );
		m_picks.clear( );
		if( m_entities_read ) {
			pick_map_triggers( set, m_entities, m_every, m_picks );
			draw_map_triggers( *draw, set, m_entities, m_picks, selected );
		}
		m_drawn = true;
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
			} else if( rule.m_kind == rule_kind_t::entity )
				std::snprintf( m_zone_text, sizeof( m_zone_text ), "%s %s",
				               rule.m_target_name.empty( ) ? rule.m_class_name.c_str( ) : rule.m_target_name.c_str( ),
				               rule.m_input_name.c_str( ) );
		} else if( m_clicked >= 0 && static_cast< std::size_t >( m_clicked ) < m_entities.m_entities.size( ) ) {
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

	// ---- events and keys ------------------------------------------------------------

	void TriggerTools::on_map_loaded( void* context, const map_loaded_event_t& event ) {
		auto&       tools = *static_cast< TriggerTools* >( context );
		const char* map   = event.m_map ? event.m_map : "";
		const bool  same  = std::strcmp( map, tools.m_map ) == 0;
		copy_text( tools.m_map, map );

		// a restart keeps the edit; another map ends it.
		if( tools.m_editor.editing( ) && !same ) {
			const bool dirty = tools.m_editor.dirty( );
			tools.stop( );
			if( dirty )
				tools.say( "The map changed: unsaved trigger edits were dropped." );
		}
		if( !same )
			tools.m_inputs.clear( );
		// the entities are read again once the level starts.
		tools.forget_entities( );
		tools.load_view( );
		tools.redraw( );
	}

	void TriggerTools::on_level_start( void* context, const level_start_event_t& ) {
		// the server runs the level now, so its entities can be read (a
		// restart made them anew). nothing is read while the view and the
		// editor are off.
		auto& tools           = *static_cast< TriggerTools* >( context );
		tools.m_level_running = true;
		if( !tools.m_view_enabled.load( std::memory_order_relaxed ) && !tools.m_editor.editing( ) )
			return;

		tools.load_entities( );
		tools.redraw( );
	}

	void TriggerTools::on_frame( void* context, const frame_event_t& event ) {
		// only while a read waits for the server's first frame of the level.
		auto& tools = *static_cast< TriggerTools* >( context );
		if( !event.m_state->m_server_visible )
			return;

		tools.stop_waiting( );
		tools.load_entities( );
		tools.redraw( );
	}

	void TriggerTools::on_setting( void* context, setting_id_t setting ) {
		auto& tools = *static_cast< TriggerTools* >( context );
		if( setting != tools.m_every_setting || !tools.m_sources.m_config )
			return;

		tools.m_every = tools.m_sources.m_config->toggle( setting );
		if( !tools.m_entities_read )
			tools.load_entities( );
		tools.redraw( );
	}

	void TriggerTools::on_level_end( void* context, const level_end_event_t& ) {
		// the overlay's shapes would stay over the menu, the loading screen
		// and the next map until its load: the next map_loaded draws again.
		auto& tools = *static_cast< TriggerTools* >( context );
		if( tools.m_drawn && tools.m_sources.m_draw )
			tools.m_sources.m_draw->clear( draw_layer_t::triggers );
		tools.m_drawn         = false;
		tools.m_level_running = false;
		tools.forget_entities( );
	}

	void TriggerTools::on_entity_input( void* context, const entity_input_event_t& event ) {
		auto& tools = *static_cast< TriggerTools* >( context );
		tools.m_inputs.add( event );
		// the panel follows only while it shows, and the rows with theirs.
		if( tools.m_model == invalid_model || !tools.m_sources.m_ui->showing( screen_id ) )
			return;

		tools.publish_inputs( );
		tools.m_sources.m_ui->dirty( tools.m_model, "input_total" );
		if( tools.m_inputs_open )
			tools.m_sources.m_ui->dirty( tools.m_model, "inputs" );
	}

	// ---- p2sr_trigger ---------------------------------------------------------------

	void TriggerTools::command( int arguments, const char* const* argument, print_fn_t print, void* context ) {
		if( !print )
			return;

		char        line[ 320 ];
		const char* verb  = arguments > 1 && argument[ 1 ] ? argument[ 1 ] : "";
		const char* value = arguments > 2 && argument[ 2 ] ? argument[ 2 ] : "";
		const auto  done  = [ & ]( bool ok ) {
            std::snprintf( line, sizeof( line ), "[p2sr] trigger editor: %s %s", verb, ok ? "done" : "refused" );
            print( context, line );
            if( m_message[ 0 ] ) {
                std::snprintf( line, sizeof( line ), "[p2sr]   %s", m_message );
                print( context, line );
            }
		};
		m_message[ 0 ] = '\0';

		if( std::strcmp( verb, "edit" ) == 0 )
			done( edit( ) || m_editor.editing( ) );
		else if( std::strcmp( verb, "zone" ) == 0 )
			done( drop_zone( ) && ( !value[ 0 ] || rename( value ) ) );
		else if( std::strcmp( verb, "crouchfly" ) == 0 )
			done( add_crouch_fly( ) );
		else if( std::strcmp( verb, "pick" ) == 0 ) {
			std::int32_t input{ };
			done( parse_whole( value, input ) && input >= 0 && pick_input( static_cast< std::size_t >( input ) ) );
		} else if( std::strcmp( verb, "rename" ) == 0 )
			done( rename( value ) );
		else if( std::strcmp( verb, "action" ) == 0 ) {
			action_t action{ };
			done( parse_action( value, action ) && set_action( action ) );
		} else if( std::strcmp( verb, "rotate" ) == 0 )
			done( value[ 0 ] && rotate( static_cast< float >( std::atof( value ) ) ) );
		else if( std::strcmp( verb, "save" ) == 0 )
			done( save( ) );
		else if( std::strcmp( verb, "done" ) == 0 ) {
			stop( );
			done( true );
		} else if( std::strcmp( verb, "view" ) == 0 ) {
			const bool       on   = std::strcmp( value, "0" ) != 0;
			const run_mode_t mode = m_sources.m_mode ? m_sources.m_mode( m_sources.m_context ) : run_mode_t::practice;
			done( ( !on || run_mode::require_practice( mode, view_tool ) ) && m_sources.m_set_view &&
			      m_sources.m_set_view( m_sources.m_context, on ) );
		} else if( std::strcmp( verb, "every" ) == 0 ) {
			// the "Show every map trigger" setting, for the game tests.
			Config* config = m_sources.m_config;
			done( config && m_every_setting != invalid_setting &&
			      config->set_toggle( m_every_setting, std::strcmp( value, "0" ) != 0 ) );
		} else if( std::strcmp( verb, "state" ) == 0 ) {
			// for the game tests: what the view holds and what the overlay draws.
			std::size_t zones = 0;
			for( const rule_t& rule : m_view_set.m_rules )
				zones += has_zone( rule.m_kind ) ? 1 : 0;
			const WorldDraw* draw = m_sources.m_draw;
			std::snprintf( line, sizeof( line ),
			               "[p2sr] trigger view: %s, map %s, %zu zones loaded, overlay %s (%zu shapes, lines %s)",
			               m_view_enabled.load( std::memory_order_relaxed ) ? "on" : "off", m_map[ 0 ] ? m_map : "none",
			               zones, m_drawn ? "drawn" : "empty", draw ? draw->count( ) : 0,
			               draw && draw->busy( ) ? "showing" : "none" );
			print( context, line );

			// the map triggers: how many are tied to rules, each with its rule.
			const trigger_set_t& set  = m_editor.editing( ) ? m_editor.set( ) : m_view_set;
			std::size_t          tied = 0;
			for( const map_pick_t& pick : m_picks )
				tied += pick.m_rule >= 0 ? 1 : 0;
			std::snprintf( line, sizeof( line ),
			               "[p2sr] map triggers: %s, %zu entities, %zu outputs, %zu tied to rules, %zu others, every "
			               "trigger %s%s%s",
			               m_entities_read ? "read" : "not read", m_entities.m_entities.size( ),
			               m_entities.m_outputs.size( ), tied, m_picks.size( ) - tied, m_every ? "on" : "off",
			               m_entities_reason[ 0 ] ? ": " : "", m_entities_reason );
			print( context, line );
			for( const map_pick_t& pick : m_picks ) {
				if( pick.m_rule < 0 || static_cast< std::size_t >( pick.m_rule ) >= set.m_rules.size( ) )
					continue;

				const map_entity_t& entity = m_entities.m_entities[ pick.m_entity ];
				std::snprintf( line, sizeof( line ), "[p2sr]   %s: %s (%s) at %.0f %.0f %.0f, %.0f x %.0f x %.0f",
				               set.m_rules[ static_cast< std::size_t >( pick.m_rule ) ].m_name.c_str( ),
				               entity.m_target_name, entity.m_class_name, entity.m_center.m_x, entity.m_center.m_y,
				               entity.m_center.m_z, entity.m_size.m_x, entity.m_size.m_y, entity.m_size.m_z );
				print( context, line );
			}
		} else if( std::strcmp( verb, "inputs" ) == 0 ) {
			const char* reason{ };
			if( !inputs_available( reason ) ) {
				std::snprintf( line, sizeof( line ), "[p2sr] trigger editor: %s", reason );
				print( context, line );
			}
			for( std::size_t index = 0; index < m_inputs.count( ); ++index ) {
				const logged_input_t& input = m_inputs.newest( index );
				std::snprintf( line, sizeof( line ), "[p2sr]   %zu: %s (%s) %s %s", index, input.m_target_name,
				               input.m_class_name, input.m_input_name, input.m_parameter );
				print( context, line );
			}
		} else if( std::strcmp( verb, "list" ) == 0 ) {
			if( !m_editor.editing( ) ) {
				print( context, "[p2sr] trigger editor: not editing; p2sr_trigger edit starts" );
				return;
			}
			const trigger_set_t& set = m_editor.set( );
			std::snprintf( line, sizeof( line ), "[p2sr] trigger editor: %s for %s, %zu rules%s", set.m_name.c_str( ),
			               m_editor.map( ).c_str( ), set.m_rules.size( ), m_editor.dirty( ) ? ", unsaved" : "" );
			print( context, line );
			for( std::size_t index = 0; index < set.m_rules.size( ); ++index ) {
				const rule_t& rule = set.m_rules[ index ];
				std::snprintf( line, sizeof( line ), "[p2sr]   %zu: %s (%s, %s)%s", index, rule.m_name.c_str( ),
				               kind_name( rule.m_kind ), action_label( rule.m_action, set.m_default_action ),
				               m_entities_read && missing_from_map( rule, m_entities ) ? ", not in this level" : "" );
				print( context, line );
			}
		} else
			print( context, "[p2sr] p2sr_trigger edit|zone [name]|crouchfly|inputs|pick <n>|rename <name>|action "
			                "start|split|stop|rotate <degrees>|list|save|done|view 0|1|every 0|1|state" );
	}
}
