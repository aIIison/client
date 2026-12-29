#pragma once

#include "callback.h"
#include "client.h"
#include "store.h"
#include "triggers/triggers.h"
#include "triggers/triggers_page.h"
#include "viewsnaps/viewsnaps_base.h"
#include "viewsnaps/viewsnaps_page.h"
#include "viewsnaps/viewsnaps_panel.h"

namespace p2sr {

	// the editors of split triggers and viewsnaps with their pages, and the sets the client ships.
	struct ToolsPart {
		explicit ToolsPart( Client* client ) : m_client( client ) {
		}

		// the install steps, in the order Client runs them.
		void install_base_sets( );
		void install_viewsnaps_pages( );
		void install_triggers_page( );

		// the trigger editor on the map loaded now, from the Split triggers page's Edit and the pause and Practice
		// screens' buttons: the menus close and the game resumes, so the player can walk to where a zone goes. false
		// when the editor refused (Run mode, no map, switched off; a toast says why), and the menus stay.
		bool open_trigger_editor( );

		// the viewsnap route editor panel, over the running game, in Run mode as in Practice.
		bool open_viewsnap_editor( );

		// what the pages ask of the client.
		triggers::page_sources_t  triggers_page_sources( ) const;
		viewsnaps::page_sources_t viewsnaps_page_sources( );
		void                      close_pause_and_settings( );

		Client* m_client{ };

		// the shipped sets and routes, on their way into user data.
		triggers::BaseInstaller  m_base_triggers;
		viewsnaps::BaseInstaller m_base_viewsnaps;

		// the Split triggers page in Settings.
		triggers::TriggersPage m_triggers_page;

		// Practice's Edit triggers: that editor opens once this map starts.
		char m_edit_triggers_map[ max_store_map ]{ };

		// the viewsnaps' route editor, and their page in Settings.
		viewsnaps::ViewsnapsPanel m_viewsnaps_panel;
		viewsnaps::ViewsnapsPage  m_viewsnaps_page;
	};

	// a callback that calls the tools: tools_part_callback< &ToolsPart::open_trigger_editor >.
	template < auto... path >
	inline constexpr auto tools_part_callback = member_callback< &Client::tools, path... >;

}
