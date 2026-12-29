#include "runner_checklist.h"

#include "find_or_add.h"
#include "fullgame/speedrun_board.h"
#include "screen_shared.h"
#include "text.h"

#include <cstddef>
#include <iterator>

namespace p2sr::menu {
	namespace {
		const ui_field_t line_fields[]{
		    { "index", ui_value_t::integer, offsetof( checklist_line_t, m_index ), 0 },
		    { "shown", ui_value_t::toggle, offsetof( checklist_line_t, m_shown ), 0 },
		    { "done", ui_value_t::toggle, offsetof( checklist_line_t, m_done ), 0 },
		    { "problem", ui_value_t::toggle, offsetof( checklist_line_t, m_problem ), 0 },
		    { "picked", ui_value_t::toggle, offsetof( checklist_line_t, m_picked ), 0 },
		    { "typed", ui_value_t::toggle, offsetof( checklist_line_t, m_typed ), 0 },
		    { "label", ui_value_t::text, offsetof( checklist_line_t, m_label ), sizeof( checklist_line_t::m_label ) },
		    { "note", ui_value_t::text, offsetof( checklist_line_t, m_note ), sizeof( checklist_line_t::m_note ) },
		    { "button", ui_value_t::text, offsetof( checklist_line_t, m_button ), sizeof( checklist_line_t::m_button ) },
		};

		struct step_text_t {
			const char* m_label;
			const char* m_button;
		};

		// by checklist_step_t.
		constexpr step_text_t step_texts[]{
		    { "Your times on the boards", "" },
		    { "SAR setup", "Import…" },
		    { "LiveSplit splits", "Import…" },
		    { "Your speedrun.com name", "" },
		    { "HUD", "Edit layout" },
		};

		static_assert( std::size( step_texts ) == checklist_step_count );
	}

	RunnerChecklist::~RunnerChecklist( ) {
		remove( );
	}

	bool RunnerChecklist::install( const sources_t& sources ) {
		remove( );

		if( !sources.m_ui || !sources.m_config || !sources.m_state )
			return false;

		m_sources = sources;

		m_shown = find_or_add( *m_sources.m_config,
		                       { shown_setting, "client", "Menu", "Runner checklist shown",
		                         "The main menu showed the runner checklist.", setting_type_t::toggle, 0.0, 0.0, 1.0,
		                         nullptr, nullptr, 0, setting_store_t::state } );

		// what never changes in the lines.
		for( std::size_t index = 0; index < checklist_step_count; ++index ) {
			checklist_line_t& line = m_lines[ index ];

			line.m_index = static_cast< std::int32_t >( index );
			line.m_typed = static_cast< checklist_step_t >( index ) == checklist_step_t::speedrun_name;
			copy_text( line.m_label, step_texts[ index ].m_label );
			copy_text( line.m_button, step_texts[ index ].m_button );
		}

		m_model = m_sources.m_ui->create_model( screen_id );
		if( m_model == invalid_model )
			return false;

		m_installed = bind_model( ) && m_sources.m_ui->add_screen( screen_id, document );
		return m_installed;
	}

	bool RunnerChecklist::bind_model( ) {
		model_binder_t bind{ *m_sources.m_ui, m_model, this };

		bind.list( "lines", line_fields, m_lines.data( ), m_line_count );
		bind.value( "finished", m_finished );
		bind.value( "typing", m_typing );
		bind.value( "name", m_name );
		bind.value( "footer", m_footer );

		bind.event< &RunnerChecklist::pick >( "pick" );
		bind.event< &RunnerChecklist::press >( "press" );
		bind.event< &RunnerChecklist::set_name >( "set_name" );
		bind.event< &RunnerChecklist::name_left >( "name_left" );
		bind.event< &RunnerChecklist::key >( "key" );
		bind.event< &RunnerChecklist::close >( "close" );

		return bind.m_bound;
	}

	void RunnerChecklist::remove( ) {
		close( );

		if( m_model != invalid_model )
			m_sources.m_ui->destroy_model( m_model );

		m_model     = invalid_model;
		m_installed = false;
		m_sources   = { };
	}

	// -- opening and closing --

	bool RunnerChecklist::shown_before( ) const noexcept {
		return m_installed && m_shown != invalid_setting && m_sources.m_config->toggle( m_shown );
	}

	bool RunnerChecklist::open( std::size_t from ) {
		if( !m_installed || m_open )
			return m_open;

		// remembered now, so a game closed in the middle of it doesn't show it again.
		m_sources.m_config->set_toggle( m_shown, true );

		// everything as it is now.
		m_typing = false;
		read_lines( );
		m_picked = next_open( from );
		publish( );

		m_open = show_screen( *m_sources.m_ui, m_sources.m_events, screen_id, member_callback< &RunnerChecklist::frame >,
		                      this );
		return m_open;
	}

	void RunnerChecklist::close( ) {
		if( !m_open )
			return;

		m_open = false;
		hide_screen( m_sources.m_ui, m_sources.m_events, screen_id, member_callback< &RunnerChecklist::frame >, this );
	}

	// -- the lines --

	void RunnerChecklist::frame( const frame_event_t& event ) {
		// a map took over.
		if( map_started( event ) && !event.m_state->m_paused ) {
			close( );
			return;
		}

		m_age += event.m_frame_time;

		// not while the name is typed: its field would show the old one again.
		if( m_age >= refresh_seconds && !m_typing )
			refresh( );
	}

	void RunnerChecklist::refresh( ) {
		const bool on_line  = m_picked < checklist_step_count;
		const bool was_open = on_line && !m_lines[ m_picked ].m_done;

		read_lines( );

		// the picked line just got done: on to the next.
		if( was_open && m_lines[ m_picked ].m_done )
			m_picked = next_open( m_picked );

		publish( );
	}

	void RunnerChecklist::read_lines( ) {
		m_age = 0.0f;

		// each line, as the client has it.
		for( std::size_t index = 0; index < checklist_step_count; ++index ) {
			const checklist_state_t state = m_sources.m_state( m_sources.m_context, static_cast< checklist_step_t >( index ) );
			checklist_line_t&       line  = m_lines[ index ];

			line.m_shown   = state.m_there;
			line.m_done    = state.m_done;
			line.m_problem = state.m_problem;
			copy_text( line.m_note, state.m_note );
		}

		// the name in its field.
		const setting_id_t name = m_sources.m_config->find( speedrun::name_setting );
		copy_text( m_name, name != invalid_setting ? m_sources.m_config->text( name ) : "" );

		// where Restart is, and where to find this again.
		const std::string keys  = m_sources.m_restart_keys ? m_sources.m_restart_keys( m_sources.m_context ) : "";
		const std::string where = keys.empty( ) ? "" : "Restart is on " + keys + ". ";
		copy_text( m_footer, where + "All of this is in Settings too." );
	}

	void RunnerChecklist::publish( ) {
		for( std::size_t index = 0; index < checklist_step_count; ++index )
			m_lines[ index ].m_picked = index == m_picked;

		m_finished = m_picked == checklist_step_count;

		m_sources.m_ui->dirty_all( m_model );
	}

	// -- going through them --

	bool RunnerChecklist::pressable( std::size_t index ) const noexcept {
		const checklist_line_t& line = m_lines[ index ];

		return line.m_shown && ( line.m_typed || line.m_button[ 0 ] != '\0' );
	}

	// the first open line at from or below, else Done.
	std::size_t RunnerChecklist::next_open( std::size_t from ) const noexcept {
		while( from < checklist_step_count && ( !pressable( from ) || m_lines[ from ].m_done ) )
			++from;

		return from;
	}

	void RunnerChecklist::move( std::int32_t step ) {
		// past the lines that aren't pressed; Done is the last place.
		std::size_t place = m_picked;

		do {
			if( place == ( step < 0 ? 0 : checklist_step_count ) )
				return;

			place += static_cast< std::size_t >( step );
		} while( place < checklist_step_count && !pressable( place ) );

		m_picked = place;
		publish( );
	}

	void RunnerChecklist::pick( std::size_t place ) {
		if( place == m_picked || place > checklist_step_count )
			return;

		if( place < checklist_step_count && !pressable( place ) )
			return;

		m_picked = place;
		publish( );
	}

	void RunnerChecklist::press( std::size_t index ) {
		if( index >= checklist_step_count || !pressable( index ) )
			return;

		m_picked = index;

		if( m_lines[ index ].m_typed )
			m_typing = true;
		else if( m_sources.m_act )
			m_sources.m_act( m_sources.m_context, static_cast< checklist_step_t >( index ) );

		publish( );
	}

	void RunnerChecklist::set_name( const char* name ) {
		constexpr std::size_t line    = static_cast< std::size_t >( checklist_step_t::speedrun_name );
		const setting_id_t    setting = m_sources.m_config->find( speedrun::name_setting );
		const std::string     typed   = trim( name );

		if( !typed.empty( ) && setting != invalid_setting ) {
			m_sources.m_config->set_text( setting, typed.c_str( ) );

			// the answer takes a moment: its line shows it while the player goes on.
			if( m_picked == line )
				m_picked = next_open( line + 1 );
		}

		read_lines( );
		publish( );
	}

	void RunnerChecklist::name_left( ) {
		m_typing = false;
		publish( );
	}

	void RunnerChecklist::key( std::int32_t key ) {
		switch( key ) {
		case ui_key::up:
			move( -1 );
			break;
		case ui_key::down:
			move( 1 );
			break;
		case ui_key::enter:
		case ui_key::numpad_enter:
			if( m_picked == checklist_step_count )
				close( );
			else
				press( m_picked );

			break;
		case ui_key::escape:
			close( );
			break;
		default:
			break;
		}
	}
}
