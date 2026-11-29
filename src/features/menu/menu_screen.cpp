#include "menu_screen.h"

#include "clock.h"
#include "cm_maps.h"
#include "text.h"
#include "version.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace p2sr::menu {
	namespace {
		// RmlUi's key identifiers, as RML hands them over (ev.key_identifier).
		constexpr std::int32_t key_tab   = 70;
		constexpr std::int32_t key_enter = 72;
		constexpr std::int32_t key_left  = 90;
		constexpr std::int32_t key_up    = 91;
		constexpr std::int32_t key_right = 92;
		constexpr std::int32_t key_down  = 93;
		constexpr std::int32_t key_f1    = 107;

		constexpr std::int32_t last_list_entry = static_cast< std::int32_t >( entry_t::quit );

		// the screens the entries open, and their names for "not available yet".
		struct target_t {
			const char* m_screen;
			const char* m_name;
		};

		constexpr target_t targets[]{
		    { "challenge_mode", "Challenge Mode" },
		    { "fullgame", "Fullgame" },
		    { "practice", "Practice" },
		    { "demos", "Demos" },
		    { "settings", "Settings" },
		};

		bool argument_number( const char* const* arguments, std::size_t count, std::int32_t& value ) {
			if( count == 0 || !arguments[ 0 ] )
				return false;

			char* end = nullptr;
			value     = static_cast< std::int32_t >( std::strtol( arguments[ 0 ], &end, 10 ) );
			return end != arguments[ 0 ] && ( *end == '\0' || *end == '.' );
		}

		const ui_field_t recent_fields[]{
		    { "name", ui_value_t::text, offsetof( recent_pb_t, m_name ), sizeof( recent_pb_t::m_name ) },
		    { "time", ui_value_t::text, offsetof( recent_pb_t, m_time ), sizeof( recent_pb_t::m_time ) },
		    { "delta", ui_value_t::text, offsetof( recent_pb_t, m_delta ), sizeof( recent_pb_t::m_delta ) },
		};
	}

	MenuScreen::~MenuScreen( ) {
		remove( );
	}

	bool MenuScreen::install( const sources_t& sources ) {
		if( !sources.m_ui )
			return false;

		remove( );
		m_sources = sources;
		if( !m_sources.m_unix_time )
			m_sources.m_unix_time = &unix_time;
		std::snprintf( m_version, sizeof( m_version ), "v%s", version( ) );

		// the chamber Continue offers lives in the config, so it survives restarts.
		if( Config* config = m_sources.m_config ) {
			m_last_chamber = config->find( last_chamber_setting );
			if( m_last_chamber == invalid_setting )
				m_last_chamber = config->add( { last_chamber_setting, "client", "Menu", "Last chamber", "The challenge mode chamber the main menu's Continue resumes.",
				                                setting_type_t::text, 0.0, 0.0, 0.0, "", false } );
		}

		if( Events* events = m_sources.m_events ) {
			events->add_listener< map_loaded_event_t >( &on_map_loaded, this );
			events->add_listener< mode_changed_event_t >( &on_mode_changed, this );
			events->add_listener< frame_event_t >( &on_frame, this );
		}

		Ui& ui  = *m_sources.m_ui;
		m_model = ui.create_model( "menu" );
		if( m_model == invalid_model )
			return false;

		// the type behind the Continue card's numbers and the two lists.
		const auto text = [ & ]( const char* name, char* buffer, std::size_t size ) {
			return ui.bind_text( m_model, name, buffer, size );
		};
		menu_view_t& view  = m_view;
		bool         bound = ui.bind_integer( m_model, "focus", &m_focus ) && ui.bind_integer( m_model, "mode", &m_mode ) && ui.bind_toggle( m_model, "legal", &m_legal ) &&
		             text( "badge", m_badge, sizeof( m_badge ) ) && text( "version", m_version, sizeof( m_version ) ) && ui.bind_toggle( m_model, "has_continue", &view.m_has_continue ) &&
		             text( "continue_name", view.m_continue_name, sizeof( view.m_continue_name ) ) && text( "continue_detail", view.m_continue_detail, sizeof( view.m_continue_detail ) ) &&
		             text( "pb", view.m_pb, sizeof( view.m_pb ) ) && text( "world_record", view.m_world_record, sizeof( view.m_world_record ) ) && text( "gap", view.m_gap, sizeof( view.m_gap ) ) &&
		             ui.bind_toggle( m_model, "gap_behind", &view.m_gap_behind ) && ui.bind_integer( m_model, "attempts", &view.m_attempts ) &&
		             ui.bind_integer( m_model, "session_attempts", &view.m_session_attempts ) && ui.bind_integer( m_model, "session_pbs", &view.m_session_pbs ) &&
		             text( "play_time", view.m_play_time, sizeof( view.m_play_time ) ) &&
		             ui.bind_list( m_model, "recent", recent_fields, sizeof( recent_fields ) / sizeof( recent_fields[ 0 ] ), view.m_recent.data( ), sizeof( recent_pb_t ), &view.m_recent_count );

		const ui_field_t status_fields[]{
		    { "text", ui_value_t::text, offsetof( status_row_t, m_text ), sizeof( status_row_t::m_text ) },
		    { "on", ui_value_t::toggle, offsetof( status_row_t, m_on ), 0 },
		};
		bound = bound && ui.bind_list( m_model, "status", status_fields, 2, m_status.data( ), sizeof( status_row_t ), &m_status_count );

		const auto event = [ & ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( m_model, name, callback, this );
		};
		event( "focus", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t entry{ };
			if( argument_number( arguments, count, entry ) )
				static_cast< MenuScreen* >( context )->set_focus( entry );
		} );
		event( "select", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t entry{ };
			if( argument_number( arguments, count, entry ) && entry >= 0 && entry < static_cast< std::int32_t >( entry_t::count ) )
				static_cast< MenuScreen* >( context )->activate( static_cast< entry_t >( entry ) );
		} );
		event( "mode", []( void* context, const char* const* arguments, std::size_t count ) {
			auto*        screen = static_cast< MenuScreen* >( context );
			std::int32_t mode{ };
			if( argument_number( arguments, count, mode ) && mode != screen->m_mode && screen->m_sources.m_actions.m_set_mode )
				screen->m_sources.m_actions.m_set_mode( screen->m_sources.m_actions.m_context, mode == 0 ? run_mode_t::run : run_mode_t::practice );
		} );
		event( "key", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			if( argument_number( arguments, count, key ) )
				static_cast< MenuScreen* >( context )->key( key );
		} );

		bound       = bound && ui.add_screen( screen_id, document );
		m_installed = bound;
		refresh( );

		return bound;
	}

	void MenuScreen::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		if( m_sources.m_ui && m_model != invalid_model ) {
			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}
		m_model     = invalid_model;
		m_open      = false;
		m_installed = false;
		m_sources   = { };
	}

	void MenuScreen::refresh( ) {
		const char* last = m_sources.m_config && m_last_chamber != invalid_setting ? m_sources.m_config->text( m_last_chamber ) : "";
		if( m_sources.m_store )
			build_view( *m_sources.m_store, last, m_sources.m_unix_time( ), no_time, m_view );
		else
			m_view = { };
		publish( );
	}

	void MenuScreen::publish( ) {
		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	bool MenuScreen::open( ) {
		if( !m_installed )
			return false;

		refresh( );
		m_open = m_sources.m_ui->open( screen_id ) || m_sources.m_ui->showing( screen_id );
		return m_open;
	}

	void MenuScreen::close( ) {
		if( m_installed && m_open )
			m_sources.m_ui->close( screen_id );
		m_open = false;
	}

	void MenuScreen::set_status( const char* const* texts, const bool* on, std::size_t count ) {
		m_status_count = count < max_status ? count : max_status;
		for( std::size_t index = 0; index < m_status_count; ++index ) {
			std::snprintf( m_status[ index ].m_text, sizeof( m_status[ index ].m_text ), "%s", texts && texts[ index ] ? texts[ index ] : "" );
			m_status[ index ].m_on = on && on[ index ];
		}
		publish( );
	}

	void MenuScreen::set_badge( const char* text, bool legal ) {
		if( !text || ( legal == m_legal && std::strcmp( text, m_badge ) == 0 ) )
			return;

		copy_text( m_badge, text );
		m_legal = legal;
		publish( );
	}

	void MenuScreen::set_focus( std::int32_t focus ) {
		if( focus < 0 || focus >= static_cast< std::int32_t >( entry_t::count ) || ( focus == static_cast< std::int32_t >( entry_t::resume ) && !m_view.m_has_continue ) )
			return;

		m_focus = focus;
		publish( );
	}

	void MenuScreen::notice( const char* text ) {
		if( m_sources.m_ui )
			m_sources.m_ui->toast( text, toast_t::info );
	}

	void MenuScreen::key( std::int32_t key ) {
		const auto resume = static_cast< std::int32_t >( entry_t::resume );
		switch( key ) {
		case key_up:
			if( m_focus != resume )
				set_focus( m_focus > 0 ? m_focus - 1 : 0 );
			break;
		case key_down:
			if( m_focus != resume )
				set_focus( m_focus < last_list_entry ? m_focus + 1 : last_list_entry );
			break;
		case key_right:
			set_focus( resume );
			break;
		case key_left:
			if( m_focus == resume )
				set_focus( static_cast< std::int32_t >( entry_t::challenge_mode ) );
			break;
		case key_enter:
			activate( static_cast< entry_t >( m_focus ) );
			break;
		case key_tab:
			if( m_sources.m_actions.m_set_mode )
				m_sources.m_actions.m_set_mode( m_sources.m_actions.m_context, m_mode == 0 ? run_mode_t::practice : run_mode_t::run );
			break;
		case key_f1:
			activate( entry_t::settings );
			break;
		default:
			break;
		}
	}

	void MenuScreen::activate( entry_t entry ) {
		const menu_actions_t& actions = m_sources.m_actions;
		set_focus( static_cast< std::int32_t >( entry ) );

		if( entry == entry_t::quit ) {
			if( actions.m_quit )
				actions.m_quit( actions.m_context );
			return;
		}
		if( entry == entry_t::resume ) {
			if( !m_view.m_has_continue || !actions.m_resume || !actions.m_resume( actions.m_context, m_view.m_continue_map ) )
				notice( "Nothing to resume yet" );
			return;
		}
		if( entry >= entry_t::quit )
			return;

		const target_t& target = targets[ static_cast< std::size_t >( entry ) ];
		if( !actions.m_open || !actions.m_open( actions.m_context, target.m_screen ) ) {
			char text[ 64 ];
			std::snprintf( text, sizeof( text ), "%s isn't available yet", target.m_name );
			notice( text );
		}
	}

	void MenuScreen::on_map_loaded( void* context, const map_loaded_event_t& event ) {
		auto* screen = static_cast< MenuScreen* >( context );
		if( screen->m_sources.m_config && screen->m_last_chamber != invalid_setting && event.m_map && find_cm_map( event.m_map ) ) {
			screen->m_sources.m_config->set_text( screen->m_last_chamber, event.m_map );
			screen->m_sources.m_config->save( );
		}
	}

	void MenuScreen::on_mode_changed( void* context, const mode_changed_event_t& event ) {
		auto* screen   = static_cast< MenuScreen* >( context );
		screen->m_mode = event.m_mode == run_mode_t::run ? 0 : 1;
		screen->publish( );
	}

	// the game's own menu is up when no map runs and none is loading; only
	// the changes cost anything.
	void MenuScreen::on_frame( void* context, const frame_event_t& event ) {
		auto*      screen  = static_cast< MenuScreen* >( context );
		const bool at_menu = screen->m_enabled.load( std::memory_order_relaxed ) && event.m_state->m_map[ 0 ] == '\0' && !event.m_state->m_loading;
		if( at_menu && !screen->m_open )
			screen->open( );
		else if( !at_menu && screen->m_open )
			screen->close( );
	}
}
