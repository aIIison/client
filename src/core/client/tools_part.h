#pragma once

#include "bridge/savestate_service.h"
#include "callback.h"
#include "client.h"
#include "practice/button_stick.h"
#include "practice/practice.h"
#include "settings/row_conditions.h"
#include "settings/row_places.h"
#include "store.h"
#include "triggers/trigger_tools.h"
#include "triggers/triggers.h"
#include "triggers/triggers_page.h"
#include "viewsnaps/viewsnaps.h"
#include "viewsnaps/viewsnaps_base.h"
#include "viewsnaps/viewsnaps_page.h"
#include "viewsnaps/viewsnaps_panel.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace p2sr {

	// the practice tools, split triggers with their editor, and viewsnaps.
	struct ToolsPart {
		explicit ToolsPart( Client* client ) : m_client( client ) {
		}

		// the install steps, in the order Client runs them.
		void install_practice( );
		void install_button_stick( );
		void install_viewsnaps( );
		void install_triggers( );
		void install_base_sets( );
		void install_viewsnaps_pages( );
		void install_trigger_tools( );
		void install_triggers_page( );
		void add_commands( );

		// the trigger editor on the map loaded now, from the Split triggers page's Edit and the pause and Practice
		// screens' buttons: the menus close and the game resumes, so the player can walk to where a zone goes. false
		// when the editor refused (Run mode, no map, switched off; a toast says why), and the menus stay.
		bool open_trigger_editor( );

		// the viewsnap route editor panel, over the running game, in Run mode as in Practice.
		bool open_viewsnap_editor( );

		// the viewsnap base routes read this start (viewsnaps::base_to_read),
		// chosen once so the feature and its page agree.
		const std::string& viewsnap_base( );

		// tools_part.cpp: the trigger editor and its page.
		triggers::tools_sources_t trigger_sources( ) const;
		triggers::page_sources_t  triggers_page_sources( ) const;
		bool                      set_trigger_view( bool on );
		void                      reload_triggers( );
		void                      close_pause_and_settings( );

		// tools_practice.cpp: what the practice tools ask of the client.
		practice::practice_sources_t practice_sources( );

		bool teleport_player( const vector_t* position, const vector_t* angles, const vector_t* velocity );
		bool player_noclips( bool& on );
		bool guest_follows_mode( ) const;
		bool splitscreen_session( ) const;
		bool row_on( feature_t row ) const;
		bool button_sticks( ) const;

		bool        request_savestate( bool load, std::size_t slot );
		void        drop_savestate( const char* why );
		void        savestate_done( const savestate_done_t& result );
		void        savestate_ran( bool loaded );
		const char* instant_problem( ) const;

		const char* host_problem( ) const;
		bool        ask_host( const practice::bookmark_t& bookmark );
		bool        teleport_guest( const vector_t* position, const vector_t* angles, const vector_t* velocity );
		const char* partner_problem( ) const;
		bool        ask_savestate( bool load, std::size_t slot );
		bool        tell_guest( coop_savestate_news_t news, std::size_t slot, const char* why );

		// tools_viewsnaps.cpp: what viewsnaps ask of the client.
		viewsnaps::sources_t      viewsnap_sources( );
		viewsnaps::page_sources_t viewsnaps_page_sources( );

		void             viewsnap_toast( const char* text, bool warning );
		void             where_player( settings::here_t& here, bool& challenge, std::string& category ) const;
		settings::play_t play_now( ) const;
		bool             zoom_held( ) const;
		bool             arm_key_set( ) const;
		bool             player_view( float& pitch, float& yaw ) const;
		void             set_count_divider( std::uint32_t x, std::uint32_t y );
		bool             divide_reads( const std::int32_t* raw, std::size_t reads, std::int32_t* game ) const;

		Client* m_client{ };

		practice::Practice    m_practice_tools;  // bookmarks, savestates, noclip, timescale
		practice::ButtonStick m_button_stick;

		triggers::Matcher       m_triggers;
		triggers::BaseInstaller m_base_triggers;  // the shipped sets into user data

		// the trigger editor and the trigger view (practice only), drawn in the
		// world through the engine bridge, and the Split triggers page in Settings.
		triggers::TriggerTools m_trigger_tools;
		triggers::TriggersPage m_triggers_page;

		// Practice's Edit triggers: that editor opens once this map starts.
		char m_edit_triggers_map[ max_store_map ]{ };

		// viewsnaps (docs/viewsnaps-plan.md).
		std::string               m_user_routes;  // the player's own routes; m_viewsnaps points to it
		viewsnaps::Viewsnaps      m_viewsnaps;
		viewsnaps::BaseInstaller  m_base_viewsnaps;  // the shipped routes into user data
		std::string               m_viewsnap_base;   // viewsnap_base( ), once chosen
		viewsnaps::ViewsnapsPanel m_viewsnaps_panel;
		viewsnaps::ViewsnapsPage  m_viewsnaps_page;
		bool                      m_viewsnaps_ready{ };  // installed; available once the raw mouse read is hooked too (fixes_installed)
	};

	// a callback that calls the tools: tools_part_callback< &ToolsPart::open_trigger_editor >.
	template < auto... path >
	inline constexpr auto tools_part_callback = member_callback< &Client::tools, path... >;

}
