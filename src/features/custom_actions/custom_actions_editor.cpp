// Custom actions' editor: an action's name, mode, key and steps, and the search that adds a
// step.
#include "custom_actions_page.h"

#include "elements/number_steps.h"
#include "settings/settings_keys.h"
#include "text.h"

#include <cstdio>
#include <cstring>

namespace p2sr::custom_actions {
	// -- the editor's controls --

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
		const bool        off  = step.m_value == "1";
		const bool        done = row && row->m_value_kind == value_kind_t::toggle &&
		                  m_sources.m_actions->set_step_value( m_editing, index, off ? "0" : "1" );
		publish( );

		return done;
	}

	bool CustomActionsPage::step_step( std::size_t index, control_steps_t steps ) {
		const action_t* action = edited( );
		if( !action || index >= action->m_steps.size( ) || steps.m_count == 0.0 )
			return false;

		const step_t&     step = action->m_steps[ index ];
		const step_row_t* row  = row_of( step );
		bool              done{ };
		if( row && row->m_value_kind != value_kind_t::game_action ) {
			const std::string value = stepped_value( *row, step.m_value, steps.m_count );
			done                    = m_sources.m_actions->set_step_value( m_editing, index, value.c_str( ) );
		}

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
			if( row->m_whole )
				number = std::round( number );

			done = m_sources.m_actions->set_step_value( m_editing, index, settings::value_text( number ).c_str( ) );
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

	// -- the step search --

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

		// "Key does...": wait for the key, then list what it can do.
		const step_row_t& row = m_step_rows[ index ];
		if( row.m_kind == step_kind_t::key_remap ) {
			ask_remap_key( );
			return true;
		}

		step_t step{ row.m_kind, row.m_row, row.m_value };
		if( m_remap_key != 0 )
			step = { step_kind_t::key_remap, settings::engine_key_name( m_remap_key ), row.m_row };

		const char* why = nullptr;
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

	void CustomActionsPage::ask_remap_key( ) {
		m_picking       = false;
		m_remap_capture = true;
		m_remap_key     = 0;
		m_note[ 0 ]     = '\0';
		copy_text( m_prompt, "Press the key, mouse button or wheel to remap. Esc cancels." );
		m_sources.m_ui->dirty_all( m_model );
	}

	// the key a "Key does..." step waited for: Esc ends it, a key the engine can't remap says so, any
	// other opens the search for its action.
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

		// the search again, for what the key does.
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
}
