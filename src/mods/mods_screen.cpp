#include "mods_screen.h"

#include "screen_input.h"
#include "shell.h"
#include "text.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace p2sr::mods {
	namespace {
		// the row fields RML binds: {{ mod.name }}, mod.state and so on.
		const ui_field_t row_fields[]{
		    { "index", ui_value_t::integer, offsetof( mod_row_t, m_index ), 0 },
		    { "state", ui_value_t::integer, offsetof( mod_row_t, m_state ), 0 },
		    { "native", ui_value_t::toggle, offsetof( mod_row_t, m_native ), 0 },
		    { "practice_only", ui_value_t::toggle, offsetof( mod_row_t, m_practice_only ), 0 },
		    { "switchable", ui_value_t::toggle, offsetof( mod_row_t, m_switchable ), 0 },
		    { "enabled", ui_value_t::toggle, offsetof( mod_row_t, m_enabled ), 0 },
		    { "pending", ui_value_t::toggle, offsetof( mod_row_t, m_pending ), 0 },
		    { "first_party", ui_value_t::toggle, offsetof( mod_row_t, m_first_party ), 0 },
		    { "unverified", ui_value_t::toggle, offsetof( mod_row_t, m_unverified ), 0 },
		    { "focused", ui_value_t::toggle, offsetof( mod_row_t, m_focused ), 0 },
		    { "name", ui_value_t::text, offsetof( mod_row_t, m_name ), sizeof( mod_row_t::m_name ) },
		    { "version", ui_value_t::text, offsetof( mod_row_t, m_version ), sizeof( mod_row_t::m_version ) },
		    { "author", ui_value_t::text, offsetof( mod_row_t, m_author ), sizeof( mod_row_t::m_author ) },
		    { "state_name", ui_value_t::text, offsetof( mod_row_t, m_state_name ), sizeof( mod_row_t::m_state_name ) },
		    { "detail", ui_value_t::text, offsetof( mod_row_t, m_detail ), sizeof( mod_row_t::m_detail ) },
		    { "note", ui_value_t::text, offsetof( mod_row_t, m_note ), sizeof( mod_row_t::m_note ) },
		};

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
		row.m_first_party       = status.m_first_party;
		row.m_unverified        = status.m_native && !status.m_first_party;
		copy_text( row.m_name, status.m_name.empty( ) ? status.m_id : status.m_name );
		copy_text( row.m_version, status.m_version );
		copy_text( row.m_author, status.m_author );
		// the loader's name reads inside a sentence; the page shows it on its own.
		copy_text( row.m_state_name, mod_state_name( state ) );
		row.m_state_name[ 0 ] = static_cast< char >( std::toupper( static_cast< unsigned char >( row.m_state_name[ 0 ] ) ) );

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
		m_can_quit = sources.m_quit != nullptr;
		Ui& ui     = *sources.m_ui;
		m_model    = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		bool bound = ui.bind_list( m_model, "mods", row_fields, sizeof( row_fields ) / sizeof( row_fields[ 0 ] ), m_rows.data( ), sizeof( mod_row_t ), &m_count ) &&
		             ui.bind_text( m_model, "status", m_status, sizeof( m_status ) ) && ui.bind_text( m_model, "notice", m_notice, sizeof( m_notice ) ) &&
		             ui.bind_text( m_model, "folder", m_folder, sizeof( m_folder ) ) &&
		             ui.bind_toggle( m_model, "focus_shown", &m_focus_shown ) && ui.bind_toggle( m_model, "pending", &m_pending ) &&
		             ui.bind_toggle( m_model, "confirm", &m_confirm ) && ui.bind_toggle( m_model, "can_quit", &m_can_quit );

		const auto event = [ this, &ui, &bound ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( m_model, name, callback, this );
		};
		event( "toggle", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t index{ };
			if( argument_number( arguments, count, index ) && index >= 0 )
				static_cast< ModsScreen* >( context )->toggle( static_cast< std::size_t >( index ) );
		} );
		// a click on a row moves the keys there; one in the navigation shows it.
		event( "point", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t index{ };
			std::int32_t shown{ };
			argument_number( arguments, count, shown, 1 );
			if( argument_number( arguments, count, index ) )
				static_cast< ModsScreen* >( context )->focus( index, shown != 0 );
		} );
		event( "key", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			if( argument_number( arguments, count, key ) )
				static_cast< ModsScreen* >( context )->key( key );
		} );
		event( "editing", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t editing{ };
			argument_number( arguments, count, editing );
			static_cast< ModsScreen* >( context )->m_editing = editing != 0;
		} );
		event( "quit", []( void* context, const char* const*, std::size_t ) {
			static_cast< ModsScreen* >( context )->quit( );
		} );
		event( "cancel_quit", []( void* context, const char* const*, std::size_t ) {
			static_cast< ModsScreen* >( context )->cancel_quit( );
		} );
		event( "open_folder", []( void* context, const char* const*, std::size_t ) {
			static_cast< ModsScreen* >( context )->open_folder( );
		} );
		event( "close", []( void* context, const char* const*, std::size_t ) {
			static_cast< ModsScreen* >( context )->close( );
		} );

		// the page sits in Settings' navigation and search, which its
		// document shows too; the search finds each mod by its name.
		if( settings::SettingsScreen* settings = sources.m_settings ) {
			bound = bound && settings->bind_navigation( m_model ) && settings->bind_search( m_model ) && settings->add_page( page_id, "Mods", screen_id );

			settings::search_source_t search{ };
			search.m_entries = []( void* context, settings::search_add_fn_t add, void* sink ) {
				const ModsScreen& screen = *static_cast< ModsScreen* >( context );
				for( std::size_t index = 0; index < screen.m_count; ++index ) {
					const mod_row_t& row = screen.m_rows[ index ];
					add( sink, { row.m_name, row.m_detail, nullptr, row.m_author, 0, row.m_index } );
				}
			};
			search.m_show = []( void* context, std::int32_t, std::int32_t item ) {
				ModsScreen&        screen = *static_cast< ModsScreen* >( context );
				const std::int32_t page   = screen.page_index( );
				if( page < 0 || !screen.m_sources.m_settings->show( page ) )
					return false;
				screen.focus( item, true );
				return true;
			};
			search.m_context = this;
			bound            = bound && settings->add_search_source( page_id, search );
		}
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
		m_pending = pending;
		m_confirm = m_confirm && pending;
		if( m_focus >= static_cast< std::int32_t >( m_count ) )
			m_focus = m_count > 0 ? static_cast< std::int32_t >( m_count ) - 1 : 0;
		mark_focus( );

		if( mods.empty( ) )
			copy_text( m_status, "No mods" );
		else if( failed > 0 )
			std::snprintf( m_status, sizeof( m_status ), "%zu loaded, %zu failed", loaded, failed );
		else
			std::snprintf( m_status, sizeof( m_status ), "%zu of %zu loaded", loaded, mods.size( ) );

		// mods load once per start, so the screen always says when a switch counts.
		if( m_sources.m_safe_mode )
			copy_text( m_notice, "Safe mode (-p2sr_safe): no mod was loaded this start. Switches still apply at the next start." );
		else if( pending )
			copy_text( m_notice, "Your changes apply the next time the game starts." );
		else
			copy_text( m_notice, "Mods load when the game starts: a switch applies at the next start." );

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

	void ModsScreen::mark_focus( ) {
		for( std::size_t index = 0; index < m_count; ++index )
			m_rows[ index ].m_focused = static_cast< std::int32_t >( index ) == m_focus;
	}

	void ModsScreen::focus( std::int32_t index, bool shown ) {
		if( m_model == invalid_model || index < 0 || index >= static_cast< std::int32_t >( m_count ) )
			return;

		m_focus       = index;
		m_focus_shown = shown;
		mark_focus( );
		m_sources.m_ui->dirty( m_model, "mods" );
		m_sources.m_ui->dirty( m_model, "focus_shown" );
	}

	void ModsScreen::key( std::int32_t key ) {
		if( key == ui_key::escape ) {
			if( m_confirm )
				cancel_quit( );
			else if( m_sources.m_settings && m_sources.m_settings->search( ).searching( ) )
				m_sources.m_settings->end_search( );
			else
				close( );
			return;
		}

		// the quit question takes Enter as its answer, and nothing else.
		if( m_confirm ) {
			if( key == ui_key::enter || key == ui_key::numpad_enter )
				quit( );
			return;
		}

		// the search field's keys are its own, and the search lists its matches.
		if( m_editing || ( m_sources.m_settings && m_sources.m_settings->search( ).searching( ) ) )
			return;

		const auto last = static_cast< std::int32_t >( m_count ) - 1;
		switch( key ) {
		case ui_key::page_up:
		case ui_key::page_down:
			turn_page( key == ui_key::page_up ? -1 : 1 );
			return;
		case ui_key::up:
		case ui_key::down:
		case ui_key::home:
		case ui_key::end:
			if( m_count == 0 )
				return;
			// the first press shows where the keys are.
			if( m_focus_shown ) {
				if( key == ui_key::up )
					m_focus = m_focus > 0 ? m_focus - 1 : 0;
				else if( key == ui_key::down )
					m_focus = m_focus < last ? m_focus + 1 : last;
				else
					m_focus = key == ui_key::home ? 0 : last;
			}
			focus( m_focus, true );
			return;
		case ui_key::left:
		case ui_key::right:
		case ui_key::enter:
		case ui_key::numpad_enter:
		case ui_key::space: {
			if( m_count == 0 )
				return;
			if( !m_focus_shown ) {
				focus( m_focus, true );
				return;
			}
			const mod_row_t& row  = m_rows[ static_cast< std::size_t >( m_focus ) ];
			const bool       flip = ( key != ui_key::left && key != ui_key::right ) || row.m_enabled != ( key == ui_key::right );
			if( flip )
				toggle( static_cast< std::size_t >( m_focus ) );
			return;
		}
		default:
			return;
		}
	}

	std::int32_t ModsScreen::page_index( ) const noexcept {
		const settings::SettingsScreen* settings = m_sources.m_settings;
		for( std::size_t index = 0; settings && index < settings->page_count( ); ++index ) {
			if( std::strcmp( settings->pages( )[ index ].m_id, page_id ) == 0 )
				return static_cast< std::int32_t >( index );
		}

		return -1;
	}

	void ModsScreen::turn_page( std::int32_t direction ) {
		// the settings list is -1, before the first page.
		const std::int32_t page = page_index( );
		const std::int32_t next = page + direction;
		if( page >= 0 && next >= -1 && next < static_cast< std::int32_t >( m_sources.m_settings->page_count( ) ) )
			m_sources.m_settings->show( next );
	}

	bool ModsScreen::quit( ) {
		if( m_model == invalid_model || !m_pending || !m_sources.m_quit )
			return false;

		if( !m_confirm ) {
			m_confirm = true;
			m_sources.m_ui->dirty( m_model, "confirm" );
			return false;
		}

		m_confirm = false;
		m_sources.m_ui->dirty( m_model, "confirm" );
		return m_sources.m_quit( m_sources.m_quit_context );
	}

	void ModsScreen::cancel_quit( ) {
		if( m_model == invalid_model || !m_confirm )
			return;

		m_confirm = false;
		m_sources.m_ui->dirty( m_model, "confirm" );
	}

	bool ModsScreen::open_folder( ) {
		if( !m_folder[ 0 ] )
			return false;

		// a client without mods yet may have no folder for them.
		std::error_code error;
		std::filesystem::create_directories( std::filesystem::u8path( m_folder ), error );
		return os::open_folder( m_folder );
	}

	bool ModsScreen::open( ) {
		refresh( );

		return m_model != invalid_model && m_sources.m_ui->open( screen_id );
	}

	void ModsScreen::close( ) {
		m_confirm     = false;
		m_focus_shown = false;
		if( m_model != invalid_model )
			m_sources.m_ui->close( screen_id );
	}
}
