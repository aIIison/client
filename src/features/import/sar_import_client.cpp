#include "sar_import_screen.h"

#include "client.h"
#include "client/import_part.h"
#include "client/part_callbacks.h"
#include "client/settings_part.h"
#include "find_or_add.h"
#include "livesplit_import.h"
#include "settings/button_row.h"
#include "settings/settings_model.h"

#include <cstdint>
#include <string>

// what the SAR setup's review asks of the client: the import itself, and its row in Settings.
namespace p2sr::sar_import {
	namespace {
		constexpr const char* settings_row{ "tool_sar_import" };
	}

	void SarImportScreen::install( ) {
		// the last import, which the binds need without the screen too.
		client( ).imports( ).refresh_import( );

		if( !add_settings_row( ) ) {
			fail( "its row couldn't be added" );
			return;
		}

		import_sources_t sources{ };
		sources.m_context = &client( );

		// the import's steps: find the files, plan the changes, apply them.
		sources.m_folder = []( void* ) { return ImportPart::cfg_folder( ); };
		sources.m_find   = import_callback< &ImportPart::cfg_files >;
		sources.m_plan   = import_callback< &ImportPart::cfg_plan >;
		sources.m_apply  = import_callback< &ImportPart::apply_import >;

		install( sources );
	}

	bool SarImportScreen::add_settings_row( ) {
		const setting_info_t row =
		    settings::button_row( settings_row, livesplit_import::row_section, "SourceAutoRecord or srconfigs",
		                          "Binds, settings and split triggers. You see everything before it is applied." );

		if( find_or_add( config( ), row ) == invalid_setting )
			return false;

		// its buttons. Undo shows only while there is an import.
		settings::row_tool_t tool{ };
		tool.m_setting      = settings_row;
		tool.m_context      = &client( );
		tool.m_labels[ 0 ]  = "Import…";
		tool.m_labels[ 1 ]  = "Undo";
		tool.m_act          = component_callback< &SarImportScreen::row_action >;
		tool.m_second_shown = import_callback< &ImportPart::imported >;
		tool.m_note         = import_callback< &ImportPart::note >;

		client( ).settings( ).m_settings.set_row_tool( tool );
		return true;
	}

	void SarImportScreen::row_action( std::int32_t action ) {
		if( action == 0 )
			open( );
		else
			client( ).imports( ).undo_import( );
	}
}
