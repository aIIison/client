#include "about_page.h"

#include "screen_input.h"
#include "text.h"

#include <cstdio>

namespace p2sr::settings {
	AboutPage::~AboutPage( ) {
		remove( );
	}

	bool AboutPage::install( Ui& ui, SettingsScreen& settings, const char* version, const char* folder ) {
		if( m_model != invalid_model )
			remove( );

		m_ui       = &ui;
		m_settings = &settings;
		std::snprintf( m_version, sizeof( m_version ), "Version %s", version ? version : "" );
		copy_text( m_folder, folder ? folder : "" );
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		bool bound = ui.bind_text( m_model, "version", m_version, sizeof( m_version ) ) && ui.bind_text( m_model, "folder", m_folder, sizeof( m_folder ) );
		bound      = bound && ui.bind_event(
                             m_model, "key",
                             []( void* context, const char* const* arguments, std::size_t count ) {
                                 std::int32_t key{ };
                                 if( argument_number( arguments, count, key ) && key == ui_key::escape )
                                     static_cast< AboutPage* >( context )->close( );
                             },
                             this );
		bound = bound && ui.bind_event(
		                     m_model, "close", []( void* context, const char* const*, std::size_t ) { static_cast< AboutPage* >( context )->close( ); }, this );

		// the page sits in Settings' navigation, which its document shows too.
		bound = bound && settings.bind_navigation( m_model ) && settings.add_page( page_id, "About", screen_id ) && ui.add_screen( screen_id, document );

		return bound;
	}

	void AboutPage::remove( ) {
		if( m_model != invalid_model ) {
			m_settings->unbind_navigation( m_model );
			m_ui->close( screen_id );
			m_ui->destroy_model( m_model );
		}
		m_model = invalid_model;
	}

	void AboutPage::close( ) {
		if( m_model != invalid_model )
			m_ui->close( screen_id );
	}
}
