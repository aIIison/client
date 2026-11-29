#include "settings_screen.h"

#include "settings_keys.h"
#include "text.h"

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace p2sr::settings {
	namespace {
		// RmlUi's KeyIdentifiers, as RML hands them over.
		constexpr std::int32_t ui_escape = 81;
		constexpr std::int32_t ui_left   = 90;
		constexpr std::int32_t ui_right  = 92;

		// the row fields RML binds: {{ row.label }}, row.on and so on.
		const ui_field_t row_fields[]{
		    { "id", ui_value_t::integer, offsetof( row_t, m_id ), 0 },
		    { "kind", ui_value_t::integer, offsetof( row_t, m_kind ), 0 },
		    { "type", ui_value_t::integer, offsetof( row_t, m_type ), 0 },
		    { "on", ui_value_t::toggle, offsetof( row_t, m_on ), 0 },
		    { "per_profile", ui_value_t::toggle, offsetof( row_t, m_per_profile ), 0 },
		    { "capturing", ui_value_t::toggle, offsetof( row_t, m_capturing ), 0 },
		    { "conflict", ui_value_t::toggle, offsetof( row_t, m_conflict ), 0 },
		    { "number", ui_value_t::decimal, offsetof( row_t, m_number ), 0 },
		    { "minimum", ui_value_t::decimal, offsetof( row_t, m_minimum ), 0 },
		    { "maximum", ui_value_t::decimal, offsetof( row_t, m_maximum ), 0 },
		    { "step", ui_value_t::decimal, offsetof( row_t, m_step ), 0 },
		    { "label", ui_value_t::text, offsetof( row_t, m_label ), sizeof( row_t::m_label ) },
		    { "description", ui_value_t::text, offsetof( row_t, m_description ), sizeof( row_t::m_description ) },
		    { "value", ui_value_t::text, offsetof( row_t, m_value ), sizeof( row_t::m_value ) },
		    { "note", ui_value_t::text, offsetof( row_t, m_note ), sizeof( row_t::m_note ) },
		};

		// event arguments arrive as text; ids and indices are whole numbers.
		bool argument_number( const char* const* arguments, std::size_t count, std::size_t index, std::int32_t& value ) {
			if( index >= count || !arguments[ index ] )
				return false;

			char*      end    = nullptr;
			const long parsed = std::strtol( arguments[ index ], &end, 10 );
			// RmlUi may hand integers over as "3.000000".
			if( end == arguments[ index ] || ( *end != '\0' && *end != '.' ) )
				return false;

			value = static_cast< std::int32_t >( parsed );
			return true;
		}

		const ui_field_t page_fields[]{
		    { "index", ui_value_t::integer, offsetof( page_t, m_index ), 0 },
		    { "id", ui_value_t::text, offsetof( page_t, m_id ), sizeof( page_t::m_id ) },
		    { "label", ui_value_t::text, offsetof( page_t, m_label ), sizeof( page_t::m_label ) },
		    { "subtitle", ui_value_t::text, offsetof( page_t, m_subtitle ), sizeof( page_t::m_subtitle ) },
		};

		setting_id_t argument_setting( const char* const* arguments, std::size_t count ) {
			std::int32_t id{ };
			return argument_number( arguments, count, 0, id ) && id >= 0 ? static_cast< setting_id_t >( id ) : invalid_setting;
		}
	}

	SettingsScreen::SettingsScreen( Config& config, Ui& ui )
	    : m_config( config ), m_ui( ui ), m_model( config ) {
	}

	SettingsScreen::~SettingsScreen( ) {
		if( m_listening )
			m_config.remove_listener( &on_config_changed, this );
		if( m_handle != invalid_model )
			m_ui.destroy_model( m_handle );
	}

	void SettingsScreen::on_config_changed( void* context, setting_id_t ) {
		auto* screen = static_cast< SettingsScreen* >( context );
		screen->m_model.rebuild( );
		screen->publish( );
	}

	void SettingsScreen::publish( ) {
		m_profile   = static_cast< std::int32_t >( m_config.profile( ) );
		m_capturing = m_model.capturing( );
		if( m_model.shown( ) == m_model.total( ) )
			std::snprintf( m_status, sizeof( m_status ), "%zu settings", m_model.total( ) );
		else
			std::snprintf( m_status, sizeof( m_status ), "%zu of %zu settings", m_model.shown( ), m_model.total( ) );

		m_ui.dirty( m_handle, "rows" );
		m_ui.dirty( m_handle, "profile" );
		m_ui.dirty( m_handle, "capturing" );
		m_ui.dirty( m_handle, "status" );
		publish_navigation( );
	}

	void SettingsScreen::publish_navigation( ) {
		for( std::size_t index = 0; index < m_navigation_count; ++index ) {
			m_ui.dirty( m_navigation[ index ], "pages" );
			m_ui.dirty( m_navigation[ index ], "settings_status" );
		}
	}

	bool SettingsScreen::add_page( const char* id, const char* label, const char* screen ) {
		if( !id || !id[ 0 ] || !label || !label[ 0 ] || !screen || !screen[ 0 ] )
			return false;

		std::size_t index = 0;
		while( index < m_page_count && std::strcmp( m_pages[ index ].m_id, id ) != 0 )
			++index;
		if( index == m_page_count ) {
			if( m_page_count >= max_pages )
				return false;

			m_pages[ index ]         = { };
			m_pages[ index ].m_index = static_cast< std::int32_t >( index );
			copy_text( m_pages[ index ].m_id, id );
			++m_page_count;
		}
		copy_text( m_pages[ index ].m_label, label );
		copy_text( m_pages[ index ].m_screen, screen );
		publish_navigation( );

		return true;
	}

	void SettingsScreen::set_page_subtitle( const char* id, const char* subtitle ) {
		for( std::size_t index = 0; index < m_page_count; ++index ) {
			if( id && std::strcmp( m_pages[ index ].m_id, id ) == 0 ) {
				copy_text( m_pages[ index ].m_subtitle, subtitle );
				publish_navigation( );
			}
		}
	}

	bool SettingsScreen::bind_navigation( ui_model_t model ) {
		if( model == invalid_model || m_navigation_count >= m_navigation.size( ) )
			return false;

		const auto open_list = []( void* context, const char* const*, std::size_t ) {
			static_cast< SettingsScreen* >( context )->show( -1 );
		};
		const auto open_page = []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t page{ };
			if( argument_number( arguments, count, 0, page ) )
				static_cast< SettingsScreen* >( context )->show( page );
		};
		const bool bound = m_ui.bind_list( model, "pages", page_fields, sizeof( page_fields ) / sizeof( page_fields[ 0 ] ), m_pages.data( ), sizeof( page_t ), &m_page_count ) &&
		                   m_ui.bind_text( model, "settings_status", m_status, sizeof( m_status ) ) && m_ui.bind_event( model, "settings", open_list, this ) &&
		                   m_ui.bind_event( model, "page", open_page, this );
		if( bound )
			m_navigation[ m_navigation_count++ ] = model;

		return bound;
	}

	void SettingsScreen::unbind_navigation( ui_model_t model ) noexcept {
		for( std::size_t index = 0; index < m_navigation_count; ++index ) {
			if( m_navigation[ index ] == model ) {
				m_navigation[ index ] = m_navigation[ --m_navigation_count ];
				return;
			}
		}
	}

	bool SettingsScreen::show( std::int32_t page ) {
		if( page < -1 || page >= static_cast< std::int32_t >( m_page_count ) )
			return false;

		close( );
		for( std::size_t index = 0; index < m_page_count; ++index )
			m_ui.close( m_pages[ index ].m_screen );

		return page < 0 ? open( ) : m_ui.open( m_pages[ static_cast< std::size_t >( page ) ].m_screen );
	}

	bool SettingsScreen::install( ) {
		if( m_handle != invalid_model )
			return true;

		m_model.rebuild( );
		m_handle = m_ui.create_model( "settings" );
		if( m_handle == invalid_model )
			return false;

		bool bound = m_ui.bind_list( m_handle, "rows", row_fields, sizeof( row_fields ) / sizeof( row_fields[ 0 ] ), m_model.rows( ), sizeof( row_t ), m_model.row_count( ) ) &&
		             m_ui.bind_integer( m_handle, "profile", &m_profile ) && m_ui.bind_toggle( m_handle, "capturing", &m_capturing ) &&
		             m_ui.bind_text( m_handle, "status", m_status, sizeof( m_status ) ) && bind_navigation( m_handle );

		// each event edits the model, then the screen shows the result.
		const auto event = [ this, &bound ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && m_ui.bind_event( m_handle, name, callback, this );
		};
		event( "search", []( void* context, const char* const* arguments, std::size_t count ) {
			auto* screen = static_cast< SettingsScreen* >( context );
			screen->m_model.set_query( count > 0 ? arguments[ 0 ] : "" );
			screen->publish( );
		} );
		event( "toggle", []( void* context, const char* const* arguments, std::size_t count ) {
			auto* screen = static_cast< SettingsScreen* >( context );
			screen->m_model.toggle( argument_setting( arguments, count ) );
			screen->publish( );
		} );
		event( "set", []( void* context, const char* const* arguments, std::size_t count ) {
			auto* screen = static_cast< SettingsScreen* >( context );
			if( count >= 2 )
				screen->m_model.set_value( argument_setting( arguments, count ), arguments[ 1 ] );
			screen->publish( );
		} );
		event( "step", []( void* context, const char* const* arguments, std::size_t count ) {
			auto*        screen = static_cast< SettingsScreen* >( context );
			std::int32_t direction{ };
			if( argument_number( arguments, count, 1, direction ) )
				screen->m_model.step( argument_setting( arguments, count ), direction );
			screen->publish( );
		} );
		// a key on a focused choice switcher: Left and Right pick the
		// previous or next choice.
		event( "choose", []( void* context, const char* const* arguments, std::size_t count ) {
			auto*        screen = static_cast< SettingsScreen* >( context );
			std::int32_t key{ };
			if( argument_number( arguments, count, 1, key ) && ( key == ui_left || key == ui_right ) ) {
				screen->m_model.step( argument_setting( arguments, count ), key == ui_left ? -1 : 1 );
				screen->publish( );
			}
		} );
		event( "reset", []( void* context, const char* const* arguments, std::size_t count ) {
			auto* screen = static_cast< SettingsScreen* >( context );
			screen->m_model.reset( argument_setting( arguments, count ) );
			screen->publish( );
		} );
		event( "capture", []( void* context, const char* const* arguments, std::size_t count ) {
			auto* screen = static_cast< SettingsScreen* >( context );
			screen->m_model.begin_capture( argument_setting( arguments, count ) );
			screen->publish( );
		} );
		event( "clear", []( void* context, const char* const* arguments, std::size_t count ) {
			auto* screen = static_cast< SettingsScreen* >( context );
			screen->m_model.clear_key( argument_setting( arguments, count ) );
			screen->publish( );
		} );
		// every key press on the screen: a capture takes it, otherwise Escape
		// leaves the screen.
		event( "key", []( void* context, const char* const* arguments, std::size_t count ) {
			auto*        screen = static_cast< SettingsScreen* >( context );
			std::int32_t key{ };
			if( !argument_number( arguments, count, 0, key ) )
				return;

			if( screen->m_model.capturing( ) ) {
				screen->m_model.capture_key( key_from_ui( key ) );
				screen->publish( );
			} else if( key == ui_escape ) {
				screen->close( );
			}
		} );
		event( "mouse", []( void* context, const char* const* arguments, std::size_t count ) {
			auto*        screen = static_cast< SettingsScreen* >( context );
			std::int32_t button{ };
			if( screen->m_model.capturing( ) && argument_number( arguments, count, 0, button ) ) {
				screen->m_model.capture_key( key_from_mouse_button( button ) );
				screen->publish( );
			}
		} );
		event( "profile", []( void* context, const char* const* arguments, std::size_t count ) {
			auto*        screen = static_cast< SettingsScreen* >( context );
			std::int32_t profile{ };
			if( argument_number( arguments, count, 0, profile ) && profile >= 0 && profile < static_cast< std::int32_t >( config_profile_count ) ) {
				screen->m_model.set_profile( static_cast< config_profile_t >( profile ) );
				screen->publish( );
			}
		} );
		event( "close", []( void* context, const char* const*, std::size_t ) {
			static_cast< SettingsScreen* >( context )->close( );
		} );

		// changes made elsewhere (a mod, a console command) show up too.
		m_listening = m_config.add_listener( &on_config_changed, this );

		bound = bound && m_ui.add_screen( screen_id, document );
		publish( );

		return bound;
	}

	bool SettingsScreen::open( ) {
		m_model.rebuild( );
		publish( );

		return m_ui.open( screen_id );
	}

	void SettingsScreen::close( ) {
		m_model.cancel_capture( );
		m_ui.close( screen_id );
	}
}
