#include "mods_screen.h"

#include "text.h"

#include <cstdio>
#include <cstdlib>

namespace p2sr::mods {
	namespace {
		// RmlUi's KeyIdentifier for Escape, as RML hands it over.
		constexpr std::int32_t ui_escape = 81;

		// the row fields RML binds: {{ mod.name }}, mod.state and so on.
		const ui_field_t row_fields[]{
		    { "index", ui_value_t::integer, offsetof( mod_row_t, m_index ), 0 },
		    { "state", ui_value_t::integer, offsetof( mod_row_t, m_state ), 0 },
		    { "native", ui_value_t::toggle, offsetof( mod_row_t, m_native ), 0 },
		    { "practice_only", ui_value_t::toggle, offsetof( mod_row_t, m_practice_only ), 0 },
		    { "switchable", ui_value_t::toggle, offsetof( mod_row_t, m_switchable ), 0 },
		    { "enabled", ui_value_t::toggle, offsetof( mod_row_t, m_enabled ), 0 },
		    { "pending", ui_value_t::toggle, offsetof( mod_row_t, m_pending ), 0 },
		    { "name", ui_value_t::text, offsetof( mod_row_t, m_name ), sizeof( mod_row_t::m_name ) },
		    { "version", ui_value_t::text, offsetof( mod_row_t, m_version ), sizeof( mod_row_t::m_version ) },
		    { "author", ui_value_t::text, offsetof( mod_row_t, m_author ), sizeof( mod_row_t::m_author ) },
		    { "state_name", ui_value_t::text, offsetof( mod_row_t, m_state_name ), sizeof( mod_row_t::m_state_name ) },
		    { "detail", ui_value_t::text, offsetof( mod_row_t, m_detail ), sizeof( mod_row_t::m_detail ) },
		    { "note", ui_value_t::text, offsetof( mod_row_t, m_note ), sizeof( mod_row_t::m_note ) },
		};

		// event arguments arrive as text; RmlUi may hand integers over as "3.000000".
		bool argument_index( const char* const* arguments, std::size_t count, std::size_t& index ) {
			if( count == 0 || !arguments[ 0 ] )
				return false;

			char*      end    = nullptr;
			const long parsed = std::strtol( arguments[ 0 ], &end, 10 );
			if( end == arguments[ 0 ] || ( *end != '\0' && *end != '.' ) || parsed < 0 )
				return false;

			index = static_cast< std::size_t >( parsed );
			return true;
		}
	}

	void mod_row( const mod_status_t& status, mod_row_t& row ) noexcept {
		const mod_state_t state = mod_state( status );
		row                     = { };
		row.m_state             = static_cast< std::int32_t >( state );
		row.m_native            = status.m_native;
		row.m_practice_only     = status.m_practice_only;
		row.m_switchable        = status.m_switch != invalid_setting;
		row.m_enabled           = status.m_enabled;
		row.m_pending           = switch_pending( status );
		copy_text( row.m_name, status.m_name.empty( ) ? status.m_id : status.m_name );
		copy_text( row.m_version, status.m_version );
		copy_text( row.m_author, status.m_author );
		copy_text( row.m_state_name, mod_state_name( state ) );

		// what the player most needs to read: why it isn't running, else what it is.
		switch( state ) {
		case mod_state_t::failed:
			copy_text( row.m_detail, status.m_error );
			break;
		case mod_state_t::off:
			copy_text( row.m_detail, status.m_off );
			break;
		case mod_state_t::off_in_run:
			copy_text( row.m_detail, "Practice only: it runs in Practice mode." );
			break;
		default:
			// the mod's own line (set_status), else what it is.
			copy_text( row.m_detail, status.m_status_text.empty( ) ? status.m_description : status.m_status_text );
			break;
		}
		if( row.m_pending )
			copy_text( row.m_note, status.m_enabled ? "Loads at the next start" : "Stays off from the next start" );
	}

	ModsScreen::~ModsScreen( ) {
		remove( );
	}

	void ModsScreen::on_mode( void* context, const mode_changed_event_t& ) {
		static_cast< ModsScreen* >( context )->refresh( );
	}

	bool ModsScreen::install( const mods_sources_t& sources ) {
		if( m_model != invalid_model )
			return true;
		if( !sources.m_ui || !sources.m_status )
			return false;

		m_sources = sources;
		copy_text( m_folder, sources.m_folder );
		Ui& ui  = *sources.m_ui;
		m_model = ui.create_model( "mods" );
		if( m_model == invalid_model )
			return false;

		bool bound = ui.bind_list( m_model, "mods", row_fields, sizeof( row_fields ) / sizeof( row_fields[ 0 ] ), m_rows.data( ), sizeof( mod_row_t ), &m_count ) &&
		             ui.bind_text( m_model, "status", m_status, sizeof( m_status ) ) && ui.bind_text( m_model, "notice", m_notice, sizeof( m_notice ) ) &&
		             ui.bind_text( m_model, "folder", m_folder, sizeof( m_folder ) );

		const auto event = [ this, &ui, &bound ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( m_model, name, callback, this );
		};
		event( "toggle", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( argument_index( arguments, count, index ) )
				static_cast< ModsScreen* >( context )->toggle( index );
		} );
		event( "key", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t key{ };
			if( argument_index( arguments, count, key ) && key == ui_escape )
				static_cast< ModsScreen* >( context )->close( );
		} );
		event( "close", []( void* context, const char* const*, std::size_t ) {
			static_cast< ModsScreen* >( context )->close( );
		} );

		// the page sits in Settings' navigation, which its document shows too.
		if( settings::SettingsScreen* settings = sources.m_settings )
			bound = bound && settings->bind_navigation( m_model ) && settings->add_page( page_id, "Mods", screen_id );
		if( sources.m_events )
			m_listening = sources.m_events->add_listener< mode_changed_event_t >( &on_mode, this );

		bound = bound && ui.add_screen( screen_id, document );
		refresh( );

		return bound;
	}

	void ModsScreen::remove( ) {
		if( m_listening )
			m_sources.m_events->remove_listener< mode_changed_event_t >( &on_mode, this );
		if( m_model != invalid_model ) {
			if( m_sources.m_settings )
				m_sources.m_settings->unbind_navigation( m_model );
			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}
		m_listening = false;
		m_model     = invalid_model;
		m_count     = 0;
	}

	void ModsScreen::refresh( ) {
		if( m_model == invalid_model )
			return;

		const std::vector< mod_status_t > mods = m_sources.m_status( m_sources.m_context );
		std::size_t                       loaded{ };
		std::size_t                       failed{ };
		bool                              pending{ };
		m_count = 0;
		for( const mod_status_t& mod : mods ) {
			if( m_count >= max_mods )
				break;

			mod_row( mod, m_rows[ m_count ] );
			m_rows[ m_count ].m_index = static_cast< std::int32_t >( m_count );
			m_switches[ m_count ]     = mod.m_switch;
			loaded += mod.m_loaded ? 1 : 0;
			failed += mod_state( mod ) == mod_state_t::failed ? 1 : 0;
			pending = pending || m_rows[ m_count ].m_pending;
			++m_count;
		}

		// the navigation's line for the page: the same summary, shorter.
		char summary[ 64 ];
		if( mods.empty( ) )
			copy_text( summary, "No mods" );
		else if( failed > 0 )
			std::snprintf( summary, sizeof( summary ), "%zu loaded, %zu failed", loaded, failed );
		else
			std::snprintf( summary, sizeof( summary ), "%zu of %zu loaded", loaded, mods.size( ) );
		copy_text( m_status, summary );
		if( m_sources.m_settings )
			m_sources.m_settings->set_page_subtitle( page_id, m_sources.m_safe_mode ? "Safe mode" : summary );

		// mods load once per start, so the screen always says when a switch counts.
		if( m_sources.m_safe_mode )
			copy_text( m_notice, "Safe mode (-p2sr_safe): no mod was loaded this start. Switches still apply at the next start." );
		else if( pending )
			copy_text( m_notice, "Your changes apply the next time the game starts." );
		else
			copy_text( m_notice, "Mods load when the game starts: switching one on or off applies at the next start." );

		m_sources.m_ui->dirty_all( m_model );
	}

	bool ModsScreen::toggle( std::size_t index ) {
		Config* config = m_sources.m_config;
		if( index >= m_count || !config || m_switches[ index ] == invalid_setting )
			return false;

		const setting_id_t setting = m_switches[ index ];
		if( !config->set_toggle( setting, !config->toggle( setting ) ) )
			return false;

		config->save( );
		refresh( );
		return true;
	}

	bool ModsScreen::open( ) {
		refresh( );

		return m_model != invalid_model && m_sources.m_ui->open( screen_id );
	}

	void ModsScreen::close( ) {
		if( m_model != invalid_model )
			m_sources.m_ui->close( screen_id );
	}
}
