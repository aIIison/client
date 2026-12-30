#include "sar_import_screen.h"

#include "client.h"
#include "client_callbacks.h"
#include "find_or_add.h"
#include "livesplit_import.h"
#include "sar_import.h"
#include "settings/button_row.h"
#include "settings/open_settings.h"
#include "settings/settings_model.h"

#include <cstdint>
#include <string>

// what the SAR setup's review asks of the client: the import itself, and its row in Settings.
namespace p2sr::sar_import {
	namespace {
		constexpr const char* settings_row{ "tool_sar_import" };
	}

	void SarImportScreen::install( ) {
		if( !add_settings_row( ) ) {
			fail( "its row couldn't be added" );
			return;
		}

		import_sources_t sources{ };
		sources.m_context = &client( );

		// the import's steps: find the files, plan the changes, apply them.
		sources.m_folder = []( void* ) { return SarImport::cfg_folder( ); };
		sources.m_find   = component_callback< &SarImport::cfg_files >;
		sources.m_plan   = component_callback< &SarImport::cfg_plan >;
		sources.m_apply  = component_callback< &SarImport::apply_import >;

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
		tool.m_second_shown = component_callback< &SarImport::imported >;
		tool.m_note         = component_callback< &SarImport::note >;

		get< settings::OpenSettings >( ).screen( ).set_row_tool( tool );
		return true;
	}

	void SarImportScreen::row_action( std::int32_t action ) {
		if( action == 0 )
			open( );
		else
			get< SarImport >( ).undo_import( );
	}
}
