#include "about_page.h"

#include "screen_input.h"
#include "shell.h"
#include "text.h"
#include "ui_bind.h"

#include <cstdio>

// Settings > About.
namespace p2sr::settings {
	AboutPage::~AboutPage( ) {
		remove( );
	}

	bool AboutPage::install( Ui& ui, SettingsScreen& settings, const char* version, const char* folder ) {
		if( m_model != invalid_model )
			remove( );

		m_ui       = &ui;
		m_settings = &settings;

		// what it shows.
		std::snprintf( m_version, sizeof( m_version ), "Version %s", version ? version : "" );
		copy_text( m_folder, folder ? folder : "" );

		m_model = ui.create_model( model_name );

		if( m_model == invalid_model )
			return false;

		model_binder_t bind{ ui, m_model, this };
		bind.value( "version", m_version );
		bind.value( "folder", m_folder );
		bind.value( "update", m_update );
		bind.value( "has_update", m_has_update );
		bind.value( "has_page", m_has_page );
		bind.event< &AboutPage::open_release >( "open_release" );
		bind.event< &AboutPage::key >( "key" );
		bind.event< &AboutPage::close >( "close" );

		// the page sits in Settings' navigation, which its document shows too.
		if( !bind.m_bound )
			return false;

		return settings.bind_navigation( m_model ) && settings.add_page( page_id, "About", screen_id ) &&
		       ui.add_screen( screen_id, document );
	}

	void AboutPage::open_release( ) {
		if( m_has_page )
			os::open_url( m_page );
	}

	void AboutPage::key( std::int32_t key ) {
		if( key == ui_key::escape )
			close( );
	}

	void AboutPage::remove( ) {
		if( m_model != invalid_model ) {
			m_settings->unbind_navigation( m_model );
			m_ui->close( screen_id );
			m_ui->destroy_model( m_model );
		}

		m_model = invalid_model;
	}

	void AboutPage::set_update( const char* line, const char* page ) {
		copy_text( m_update, line ? line : "" );
		copy_text( m_page, page ? page : "" );
		m_has_update = m_update[ 0 ] != '\0';
		m_has_page   = m_page[ 0 ] != '\0';

		if( m_model != invalid_model )
			m_ui->dirty_all( m_model );
	}

	void AboutPage::close( ) {
		if( m_model != invalid_model )
			m_ui->close( screen_id );
	}
}
