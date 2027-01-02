#include "about_rows.h"

#include "button_row.h"
#include "callback.h"
#include "client.h"
#include "find_or_add.h"
#include "open_settings.h"
#include "shell.h"
#include "text.h"
#include "version.h"

#include <cstdio>

// Settings > General > About.
namespace p2sr::settings {
	namespace {
		constexpr const char* section{ "About" };

		constexpr const char releases_page[]{ "https://github.com/aIIison/client/releases" };
		constexpr const char licence_page[]{ "https://github.com/aIIison/client/blob/main/LICENSE" };
	}

	AboutRows::AboutRows( ) : SelfAdding{ "about", stage_t::menus } {
	}

	void AboutRows::install( ) {
		if( !get< OpenSettings >( ).works( ) )
			return;

		// what the rows say.
		std::snprintf( m_version, sizeof( m_version ), "P2SR Client %s", p2sr::version( ) );
		copy_text( m_folder, client( ).user_data( ) );
		std::snprintf( m_files, sizeof( m_files ), "Settings, demos, mods and logs, in %s", m_folder );

		if( !add_rows( ) || !add_buttons( ) ) {
			fail( "their rows couldn't be added" );
			return;
		}

		// every page's header has the version too.
		get< OpenSettings >( ).screen( ).set_version( p2sr::version( ) );
	}

	// each opens what it is about.
	bool AboutRows::add_buttons( ) {
		row_tool_t release{ };
		release.m_setting     = client_row;
		release.m_labels[ 0 ] = "Release page";
		release.m_act         = member_callback< &AboutRows::open_release >;
		release.m_note        = member_callback< &AboutRows::update >;
		release.m_context     = this;

		row_tool_t shown_folder{ };
		shown_folder.m_setting     = folder_row;
		shown_folder.m_labels[ 0 ] = "Open folder";
		shown_folder.m_act         = member_callback< &AboutRows::open_folder >;
		shown_folder.m_context     = this;

		row_tool_t licence{ };
		licence.m_setting     = licence_row;
		licence.m_labels[ 0 ] = "Read it";
		licence.m_act         = member_callback< &AboutRows::open_licence >;
		licence.m_context     = this;

		SettingsScreen& settings = get< OpenSettings >( ).screen( );

		return settings.set_row_tool( release ) && settings.set_row_tool( shown_folder ) &&
		       settings.set_row_tool( licence );
	}

	bool AboutRows::add_rows( ) const {
		const setting_info_t rows[]{
		    button_row( client_row, section, m_version, "" ),
		    button_row( folder_row, section, "Your files", m_files ),
		    button_row( licence_row, section, "License",
		                "GPL-3.0. It comes with the client too, with those of the code it includes." ),
		};

		for( const setting_info_t& row : rows ) {
			if( find_or_add( config( ), row ) == invalid_setting )
				return false;
		}

		return true;
	}

	void AboutRows::remove( ) {
		OpenSettings& settings = get< OpenSettings >( );

		if( !settings.works( ) )
			return;

		// a tool without anything is a plain row.
		for( const char* row : { client_row, folder_row, licence_row } ) {
			row_tool_t none{ };
			none.m_setting = row;
			settings.screen( ).set_row_tool( none );
		}
	}

	void AboutRows::set_update( const char* line, const char* page ) {
		copy_text( m_update, line ? line : "" );
		copy_text( m_page, page ? page : "" );
	}

	void AboutRows::open_release( std::int32_t ) {
		os::open_url( m_page[ 0 ] ? m_page : releases_page );
	}

	void AboutRows::open_folder( std::int32_t ) {
		os::open_folder( m_folder );
	}

	void AboutRows::open_licence( std::int32_t ) {
		os::open_url( licence_page );
	}
}
