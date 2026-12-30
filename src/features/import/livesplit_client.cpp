#include "fullgame/fullgame.h"
#include "livesplit_import.h"

#include "client.h"
#include "fullgame/fullgame.h"
#include "settings/open_settings.h"
#include "settings/settings_model.h"

// the LiveSplit import's row in Settings, with its two buttons.
namespace p2sr::livesplit_import {
	void LivesplitImport::install( ) {
		// what it brings are full game runs, which show nowhere without their timer.
		if( !get< fullgame::Timer >( ).works( ) || !install( nullptr ) )
			return;

		settings::row_tool_t tool{ };
		tool.m_setting      = row_setting;
		tool.m_context      = this;
		tool.m_labels[ 0 ]  = "Import…";
		tool.m_labels[ 1 ]  = "Undo";
		tool.m_act          = member_callback< &LivesplitImport::row_action >;
		tool.m_second_shown = member_callback< &LivesplitImport::imported >;
		tool.m_note         = member_callback< &LivesplitImport::imported_note >;

		get< settings::OpenSettings >( ).screen( ).set_row_tool( tool );
	}
}
