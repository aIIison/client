#include "sar_import_screen.h"

#include "screen_input.h"
#include "screen_shared.h"
#include "settings/row_conditions.h"
#include "settings/settings_keys.h"
#include "text.h"

#include <cstddef>
#include <cstdio>

namespace p2sr::sar_import {
	namespace {
		const ui_field_t line_fields[]{
		    { "index", ui_value_t::integer, offsetof( review_line_t, m_index ), 0 },
		    { "on", ui_value_t::toggle, offsetof( review_line_t, m_on ), 0 },
		    { "child", ui_value_t::toggle, offsetof( review_line_t, m_child ), 0 },
		    { "title", ui_value_t::text, offsetof( review_line_t, m_title ), sizeof( review_line_t::m_title ) },
		    { "before", ui_value_t::text, offsetof( review_line_t, m_before ), sizeof( review_line_t::m_before ) },
		    { "after", ui_value_t::text, offsetof( review_line_t, m_after ), sizeof( review_line_t::m_after ) },
		    { "note", ui_value_t::text, offsetof( review_line_t, m_note ), sizeof( review_line_t::m_note ) },
		};
		constexpr std::size_t line_field_count = sizeof( line_fields ) / sizeof( line_fields[ 0 ] );

		// "3 key binds"; "1 key bind".
		std::string count_text( std::size_t count, const char* one, const char* many ) {
			return std::to_string( count ) + " " + ( count == 1 ? one : many );
		}

		std::string place_text( settings::condition_t where ) {
			char tag[ 96 ]{ };
			settings::condition_tag( where, tag, sizeof( tag ) );
			return tag;
		}
	}

	SarImportScreen::~SarImportScreen( ) {
		remove( );
	}

	bool SarImportScreen::install( const import_sources_t& sources ) {
		if( !sources.m_ui )
			return false;

		remove( );
		m_sources = sources;
		Ui& ui    = *m_sources.m_ui;
		m_model   = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		const auto list = [ & ]( const char* name, list_t& lines ) {
			lines.m_lines.assign( max_lines, review_line_t{ } );
			lines.m_count = 0;
			return ui.bind_list( m_model, name, line_fields, line_field_count, lines.m_lines.data( ), sizeof( review_line_t ), &lines.m_count );
		};
		bool bound = list( "notes", m_notes ) && list( "files", m_file_list ) && list( "binds", m_binds ) && list( "settings", m_settings ) && list( "actions", m_actions ) && list( "triggers", m_triggers ) &&
		             list( "rules", m_rules ) && list( "skipped", m_skipped ) && ui.bind_toggle( m_model, "empty", &m_empty ) &&
		             ui.bind_toggle( m_model, "can_pick", &m_can_pick ) && ui.bind_toggle( m_model, "picking", &m_picking ) &&
		             ui.bind_text( m_model, "summary", m_summary, sizeof( m_summary ) ) && ui.bind_text( m_model, "problem", m_problem, sizeof( m_problem ) );

		const auto event = [ & ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( m_model, name, callback, this );
		};
		event( "toggle_file", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t index{ };
			if( argument_number( arguments, count, index ) )
				static_cast< SarImportScreen* >( context )->toggle_file( index );
		} );
		event( "pick", []( void* context, const char* const*, std::size_t ) {
			static_cast< SarImportScreen* >( context )->pick( );
		} );
		event( "apply", []( void* context, const char* const*, std::size_t ) {
			static_cast< SarImportScreen* >( context )->apply( );
		} );
		event( "close", []( void* context, const char* const*, std::size_t ) {
			static_cast< SarImportScreen* >( context )->close( );
		} );
		event( "key", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			if( argument_number( arguments, count, key ) )
				static_cast< SarImportScreen* >( context )->key( key );
		} );

		bound       = bound && ui.add_screen( screen_id, document );
		m_installed = bound;
		return bound;
	}

	void SarImportScreen::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		if( m_sources.m_ui && m_model != invalid_model ) {
			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}
		m_model     = invalid_model;
		m_open      = false;
		m_installed = false;
		m_pick      = { };
		m_sources   = { };
	}

	bool SarImportScreen::open( ) {
		if( !m_installed )
			return false;

		m_files        = m_sources.m_find ? m_sources.m_find( m_sources.m_context ) : std::vector< cfg_file_t >{ };
		m_problem[ 0 ] = '\0';
		replan( );
		if( m_open )
			return true;

		m_open = show_screen( *m_sources.m_ui, m_sources.m_events, screen_id, &on_frame, this );
		return m_open;
	}

	void SarImportScreen::close( ) {
		hide_screen( m_installed && m_open ? m_sources.m_ui : nullptr, m_sources.m_events, screen_id, &on_frame, this );
		m_open    = false;
		m_pick    = { };
		m_picking = false;
	}

	void SarImportScreen::toggle_file( std::int32_t index ) {
		if( index < 0 || static_cast< std::size_t >( index ) >= m_files.size( ) )
			return;

		// a file another runs goes with that one's switch.
		cfg_file_t& file = m_files[ static_cast< std::size_t >( index ) ];
		if( !file.m_parent.empty( ) )
			return;

		file.m_chosen = !file.m_chosen;
		replan( );
	}

	void SarImportScreen::add_file( const std::string& path ) {
		m_files = picked_files( m_sources.m_folder ? m_sources.m_folder( m_sources.m_context ) : std::string{ }, path, m_files );
		replan( );
	}

	void SarImportScreen::pick( ) {
		if( !m_sources.m_can_pick || m_pick )
			return;

		m_pick    = os::pick_file( "Add a SAR config", "Config files", "cfg" );
		m_picking = true;
		publish( );
	}

	bool SarImportScreen::apply( ) {
		if( m_plan.empty( ) || !m_sources.m_apply )
			return false;

		applied_t   result;
		std::string error;
		if( !m_sources.m_apply( m_sources.m_context, m_plan, result, error ) ) {
			copy_text( m_problem, error.c_str( ) );
			publish( );
			return false;
		}

		std::string text = "SAR setup imported: " + count_text( result.m_binds, "key bind", "key binds" ) + ", " + count_text( result.m_settings, "setting", "settings" ) + ", " +
		                   count_text( result.m_actions, "custom action", "custom actions" ) + ".";
		if( !result.m_failed.empty( ) )
			text += " " + count_text( result.m_failed.size( ), "change was", "changes were" ) + " refused: " + result.m_failed[ 0 ];
		m_sources.m_ui->toast( text.c_str( ), result.m_failed.empty( ) ? toast_t::success : toast_t::warning );
		close( );
		return true;
	}

	void SarImportScreen::key( std::int32_t key ) {
		switch( key ) {
		case ui_key::enter:
		case ui_key::numpad_enter:
			apply( );
			break;
		case ui_key::escape:
			close( );
			break;
		default:
			break;
		}
	}

	void SarImportScreen::replan( ) {
		m_plan = m_sources.m_plan ? m_sources.m_plan( m_sources.m_context, m_files ) : plan_t{ };
		publish( );
	}

	review_line_t& SarImportScreen::add_line( list_t& list, std::size_t total ) {
		static review_line_t overflow;
		if( list.m_lines.size( ) < max_lines )
			return overflow;
		// the last line counts what doesn't fit.
		if( list.m_count == max_lines ) {
			review_line_t& last = list.m_lines[ max_lines - 1 ];
			std::snprintf( last.m_title, sizeof( last.m_title ), "%zu more", total - ( max_lines - 1 ) );
			last.m_before[ 0 ] = last.m_after[ 0 ] = last.m_note[ 0 ] = '\0';
			return overflow;
		}

		review_line_t& line = list.m_lines[ list.m_count ];
		line                = { };
		line.m_index        = static_cast< std::int32_t >( list.m_count++ );
		return line;
	}

	void SarImportScreen::publish( ) {
		for( list_t* list : { &m_notes, &m_file_list, &m_binds, &m_settings, &m_actions, &m_triggers, &m_rules, &m_skipped } )
			list->m_count = 0;

		for( const std::string& note : m_plan.m_notes ) {
			review_line_t& line = add_line( m_notes, m_plan.m_notes.size( ) );
			copy_text( line.m_note, note.c_str( ) );
		}
		for( const cfg_file_t& file : m_files ) {
			review_line_t& line = add_line( m_file_list, m_files.size( ) );
			line.m_child        = !file.m_parent.empty( );
			line.m_on           = file.m_chosen;
			for( const cfg_file_t& parent : m_files ) {
				if( line.m_child && parent.m_name == file.m_parent )
					line.m_on = parent.m_chosen;
			}
			copy_text( line.m_title, file.m_name.c_str( ) );
			copy_text( line.m_note, file.m_note.c_str( ) );
		}
		for( const bind_change_t& change : m_plan.m_binds ) {
			review_line_t& line = add_line( m_binds, m_plan.m_binds.size( ) );
			const char*    key  = settings::key_display_name( change.m_code );
			copy_text( line.m_title, key ? key : "" );
			copy_text( line.m_before, change.m_before.c_str( ) );
			copy_text( line.m_after, change.m_what.c_str( ) );
		}
		for( const setting_change_t& change : m_plan.m_settings ) {
			review_line_t& line  = add_line( m_settings, m_plan.m_settings.size( ) );
			std::string    after = change.m_after_label;
			if( change.m_conditioned )
				after += " \xC2\xB7 only in " + place_text( change.m_condition );
			copy_text( line.m_title, change.m_label.c_str( ) );
			copy_text( line.m_before, change.m_before_label.c_str( ) );
			copy_text( line.m_after, after.c_str( ) );
			copy_text( line.m_note, ( change.m_where + " \xC2\xB7 from " + change.m_from ).c_str( ) );
		}
		for( const action_plan_t& action : m_plan.m_actions ) {
			review_line_t& line = add_line( m_actions, m_plan.m_actions.size( ) );
			std::string    tag;
			if( action.m_action.m_condition != settings::only_in::anywhere )
				tag = " \xC2\xB7 only in " + place_text( action.m_action.m_condition );
			copy_text( line.m_title, action.m_action.m_name.c_str( ) );
			copy_text( line.m_after, ( action.m_summary + tag ).c_str( ) );
			copy_text( line.m_note, action.m_from.c_str( ) );
		}
		for( const triggers::trigger_set_t& set : m_plan.m_triggers ) {
			review_line_t& line = add_line( m_triggers, m_plan.m_triggers.size( ) );
			std::string    maps;
			for( std::size_t index = 0; index < set.m_maps.size( ) && index < 3; ++index )
				maps += ( index ? ", " : "" ) + set.m_maps[ index ];
			if( set.m_maps.size( ) > 3 )
				maps += ", +" + std::to_string( set.m_maps.size( ) - 3 );
			copy_text( line.m_title, set.m_name.c_str( ) );
			copy_text( line.m_after, count_text( set.m_rules.size( ), "trigger", "triggers" ).c_str( ) );
			copy_text( line.m_note, maps.c_str( ) );
		}
		for( const load_rule_t& rule : m_plan.m_load_rules ) {
			review_line_t& line = add_line( m_rules, m_plan.m_load_rules.size( ) );
			std::string    when;
			for( std::size_t index = 0; index < rule.m_maps.size( ) && index < 3; ++index )
				when += ( index ? ", " : "" ) + rule.m_maps[ index ];
			if( rule.m_maps.size( ) > 3 )
				when += ", +" + std::to_string( rule.m_maps.size( ) - 3 );
			if( !rule.m_category.empty( ) )
				when += ( when.empty( ) ? "" : " \xC2\xB7 " ) + rule.m_category;
			else if( rule.m_where != settings::only_in::anywhere )
				when += ( when.empty( ) ? "" : " \xC2\xB7 " ) + place_text( rule.m_where );
			copy_text( line.m_title, rule.m_label.c_str( ) );
			copy_text( line.m_before, when.c_str( ) );
			copy_text( line.m_after, rule.m_value_label.c_str( ) );
			copy_text( line.m_note, rule.m_from.c_str( ) );
		}
		for( const skip_t& skip : m_plan.m_skipped ) {
			review_line_t& line = add_line( m_skipped, m_plan.m_skipped.size( ) );
			copy_text( line.m_title, skip.m_what.c_str( ) );
			copy_text( line.m_after, skip.m_reason.c_str( ) );
			copy_text( line.m_note, skip.m_from.c_str( ) );
		}

		m_empty    = m_plan.empty( );
		m_can_pick = m_sources.m_can_pick && !m_picking;
		std::string summary;
		if( !m_empty ) {
			summary = count_text( m_plan.m_binds.size( ), "key bind", "key binds" ) + " \xC2\xB7 " + count_text( m_plan.m_settings.size( ), "setting", "settings" ) + " \xC2\xB7 " +
			          count_text( m_plan.m_actions.size( ), "custom action", "custom actions" ) + " \xC2\xB7 " + count_text( m_plan.m_triggers.size( ), "trigger set", "trigger sets" );
			if( !m_plan.m_load_rules.empty( ) )
				summary += " \xC2\xB7 " + count_text( m_plan.m_load_rules.size( ), "load rule", "load rules" );
		} else if( m_files.empty( ) ) {
			summary = "Nothing to import";
		} else {
			summary = "Nothing to change";
		}
		copy_text( m_summary, summary.c_str( ) );
		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	void SarImportScreen::on_frame( void* context, const frame_event_t& ) {
		auto* screen = static_cast< SarImportScreen* >( context );
		if( !screen->m_pick || screen->m_pick->m_status.load( ) == os::pick_status_t::waiting )
			return;

		const std::shared_ptr< const os::file_pick_t > pick = std::move( screen->m_pick );
		screen->m_picking                                   = false;
		screen->m_problem[ 0 ]                              = '\0';
		if( pick->m_status == os::pick_status_t::picked )
			screen->add_file( pick->m_path );
		else {
			if( pick->m_status == os::pick_status_t::unavailable )
				copy_text( screen->m_problem, ( "The file picker couldn't open: " + pick->m_problem ).c_str( ) );
			screen->publish( );
		}
	}
}
