#pragma once

#include "client.h"
#include "practice/practice.h"
#include "store.h"
#include "triggers/trigger_tools.h"
#include "triggers/triggers.h"
#include "triggers/triggers_page.h"
#include "viewsnaps/viewsnaps.h"
#include "viewsnaps/viewsnaps_base.h"
#include "viewsnaps/viewsnaps_page.h"
#include "viewsnaps/viewsnaps_panel.h"

#include <string>

namespace p2sr {

	// the practice tools, split triggers with their editor, and viewsnaps.
	struct ToolsPart {
		explicit ToolsPart( Client* client ) : m_client( client ) {
		}

		// the install steps, in the order Client runs them.
		void install_practice( );
		void install_viewsnaps( );
		void install_triggers( );
		void install_base_sets( );
		void install_viewsnaps_pages( );
		void install_trigger_tools( );
		void install_triggers_page( );
		void add_commands( );

		// the trigger editor on the map loaded now, from the Triggers page's Edit
		// and the pause and Practice screens' buttons: the menus close and the
		// game resumes, so the player can walk to where a zone goes. false when
		// the editor refused (Run mode, no map, switched off; a toast says why),
		// and the menus stay.
		bool open_trigger_editor( );
		// the viewsnap route editor panel, over the running game, in Run mode as in Practice.
		bool open_viewsnap_editor( );
		// what both editors close before they show over the running game.
		void close_pause_and_settings( );
		// the viewsnap base routes read this start (viewsnaps::base_to_read),
		// chosen once so the feature and its page agree.
		const std::string& viewsnap_base( );

		Client* m_client{ };

		practice::Practice m_practice_tools;  // bookmarks, savestates, noclip, timescale, segment loops

		triggers::Matcher       m_triggers;
		triggers::BaseInstaller m_base_triggers;  // the shipped sets into user data
		// the trigger editor and the trigger view (practice only), drawn in the
		// world through the engine bridge, and the Triggers page in Settings.
		triggers::TriggerTools m_trigger_tools;
		triggers::TriggersPage m_triggers_page;
		// Practice's Edit triggers: that editor opens once this map starts.
		char m_edit_triggers_map[ max_store_map ]{ };

		// viewsnaps (docs/viewsnaps-plan.md).
		viewsnaps::Viewsnaps      m_viewsnaps;
		viewsnaps::BaseInstaller  m_base_viewsnaps;  // the shipped routes into user data
		std::string               m_viewsnap_base;   // viewsnap_base( ), once chosen
		viewsnaps::ViewsnapsPanel m_viewsnaps_panel;
		viewsnaps::ViewsnapsPage  m_viewsnaps_page;
		bool m_viewsnaps_ready{ };  // installed; available once the raw mouse read is hooked too (fixes_installed)
	};

}
