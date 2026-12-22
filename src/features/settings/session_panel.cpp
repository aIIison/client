#include "session_panel.h"

#include "screen_input.h"
#include "menus/screen_shared.h"

#include <array>
#include <cstring>

namespace p2sr::settings {
	namespace {
		// every section shows with its own heading, one under the other.
		constexpr std::array< page_slot_t, SettingsModel::max_sections > slots = [] {
			std::array< page_slot_t, SettingsModel::max_sections > list{ };
			for( std::size_t index = 0; index < list.size( ); ++index )
				list[ index ] = { 0, static_cast< std::int32_t >( index ) };
			return list;
		}( );

		SessionPanel& panel_of( void* context ) {
			return *static_cast< SessionPanel* >( context );
		}
	}

	SessionPanel::~SessionPanel( ) {
		remove( );
	}

	bool SessionPanel::install( const sources_t& sources ) {
		if( !sources.m_ui || !sources.m_settings )
			return false;

		remove( );
		m_sources = sources;
		Ui& ui    = *m_sources.m_ui;
		m_model   = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		bool bound = true;
		bound      = bound && ui.bind_event(
                             m_model, "key",
                             []( void* context, const char* const* arguments, std::size_t count ) {
                                 std::int32_t key{ };
                                 std::int32_t shift{ };
                                 argument_number( arguments, count, shift, 1 );
                                 if( argument_number( arguments, count, key ) )
                                     panel_of( context ).key( key, shift != 0 );
                             },
                             this );
		bound = bound && ui.bind_toggle( m_model, "run_locked", &m_run_locked );
		bound = bound &&
		        ui.bind_event(
		            m_model, "practice",
		            []( void* context, const char* const*, std::size_t ) { panel_of( context ).switch_to_practice( ); },
		            this );
		bound = bound &&
		        ui.bind_event(
		            m_model, "close",
		            []( void* context, const char* const*, std::size_t ) { panel_of( context ).close( ); }, this );

		// Edit triggers is a button on the Trigger tools heading: the editor
		// closes the panel and the menu, and says why when it can't open.
		if( m_sources.m_edit_triggers ) {
			bound = bound && m_sources.m_settings->set_heading_button(
			                     trigger_section, "Edit triggers",
			                     []( void* context ) {
				                     auto& panel = panel_of( context );
				                     panel.close( );
				                     return panel.m_sources.m_edit_triggers( panel.m_sources.m_context );
			                     },
			                     this );
		}

		if( m_sources.m_edit_viewsnaps ) {
			bound = bound && m_sources.m_settings->set_heading_button(
			                     practice_tools_section, "Edit viewsnaps",
			                     []( void* context ) {
				                     auto& panel = panel_of( context );
				                     panel.close( );
				                     return panel.m_sources.m_edit_viewsnaps( panel.m_sources.m_context );
			                     },
			                     this );
		}

		bound = bound && ui.add_screen( screen_id, document );
		return bound;
	}

	void SessionPanel::remove( ) {
		if( m_sources.m_ui && m_model != invalid_model ) {
			close( );
			m_sources.m_ui->destroy_model( m_model );
		}
		if( m_sources.m_settings && m_sources.m_edit_triggers )
			m_sources.m_settings->set_heading_button( trigger_section, "", nullptr, nullptr );
		if( m_sources.m_settings && m_sources.m_edit_viewsnaps )
			m_sources.m_settings->set_heading_button( practice_tools_section, "", nullptr, nullptr );
		m_model      = invalid_model;
		m_run_locked = false;
		m_where      = { };
		m_open       = false;
		m_sources    = { };
	}

	bool SessionPanel::open( ) {
		if( m_model == invalid_model )
			return false;
		if( m_open )
			return true;

		SettingsScreen& settings = *m_sources.m_settings;
		m_where                  = where_now( );
		m_run_locked             = !m_where.m_practice;
		m_sources.m_ui->dirty( m_model, "run_locked" );
		settings.set_session_where( m_where );
		if( !settings.show_page_rows( session_page_id, slots.data( ), slots.size( ) ) )
			return false;

		settings.page_focus_edge( -1 );
		m_open  = show_screen( *m_sources.m_ui, m_sources.m_events, screen_id, &on_frame, this );
		m_fresh = m_open;
		return m_open;
	}

	void SessionPanel::close( ) {
		if( !m_open )
			return;

		m_sources.m_settings->close_popups( );
		hide_screen( m_sources.m_ui, m_sources.m_events, screen_id, &on_frame, this );
		m_open = false;
	}

	session_where_t SessionPanel::where_now( ) const {
		session_where_t where{ };
		if( m_sources.m_where )
			m_sources.m_where( m_sources.m_context, where );
		where.m_practice = !m_sources.m_run_mode || !m_sources.m_run_mode( m_sources.m_context );
		return where;
	}

	// the sections show where they apply: Run mode hides the practice
	// ones and says once where they are; a change (the pause menu's switch, a
	// partner joining) lays the rows out again, and a section that comes
	// fades in. Compared field by field, so nothing changes while still.
	void SessionPanel::refresh_where( ) {
		const session_where_t where = where_now( );
		if( where.m_practice == m_where.m_practice && where.m_coop == m_where.m_coop &&
		    where.m_coop_chamber == m_where.m_coop_chamber && where.m_hosting == m_where.m_hosting &&
		    std::strcmp( where.m_map, m_where.m_map ) == 0 )
			return;

		// the first section (Run) stays as it is; every row after it waits
		// a frame unseen, then fades in, as a new section or one that moved
		// down.
		const SettingsModel& rows  = m_sources.m_settings->page_model( );
		const std::size_t    count = rows.listed_count( ) ? *rows.listed_count( ) : 0;
		std::size_t          kept  = count;
		for( std::size_t index = 1; index < count; ++index ) {
			const auto kind = static_cast< row_kind_t >( rows.rows( )[ index ].m_kind );
			if( kind == row_kind_t::owner || kind == row_kind_t::section ) {
				kept = index;
				break;
			}
		}

		m_where      = where;
		m_run_locked = !where.m_practice;
		m_sources.m_ui->dirty( m_model, "run_locked" );
		m_sources.m_settings->hold_page_rows( static_cast< std::int32_t >( kept ) );
		m_sources.m_settings->set_session_where( m_where );
		m_sources.m_settings->show_page_rows( session_page_id, slots.data( ), slots.size( ) );
	}

	void SessionPanel::switch_to_practice( ) {
		if( !m_sources.m_practice )
			return;

		m_sources.m_practice( m_sources.m_context );
		if( m_open )
			refresh_where( );
	}

	void SessionPanel::settle( ) {
		if( m_open )
			m_sources.m_settings->settle_page_rows( );
	}

	// only while open: the menu under it going away (the game resumed, the
	// map ended) closes it.
	void SessionPanel::on_frame( void* context, const frame_event_t& event ) {
		auto& panel   = panel_of( context );
		panel.m_fresh = false;
		panel.settle( );
		panel.refresh_where( );
		// a tool's bind ran while the panel shows: its row follows.
		panel.m_sources.m_settings->refresh_tools( );
		if( map_started( event ) &&
		    ( !panel.m_sources.m_active || panel.m_sources.m_active( panel.m_sources.m_context ) ) )
			return;

		panel.close( );
	}

	void SessionPanel::key( std::int32_t key, bool shift ) {
		SettingsScreen& settings = *m_sources.m_settings;
		switch( key ) {
		case ui_key::escape:
			if( settings.values( ).showing( ) )
				settings.values( ).close( );
			else if( settings.places( ).showing( ) )
				settings.places( ).close( );
			else
				close( );
			return;
		case ui_key::up:
		case ui_key::down:
			settings.move_page_focus( key == ui_key::up ? -1 : 1 );
			return;
		case ui_key::home:
		case ui_key::end:
			settings.page_focus_edge( key == ui_key::home ? -1 : 1 );
			return;
		default:
			settings.page_row_key( key, shift );
			return;
		}
	}
}
