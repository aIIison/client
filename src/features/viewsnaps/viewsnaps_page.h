#pragma once

#include "config.h"
#include "events.h"
#include "game_state.h"
#include "settings/settings_screen.h"
#include "ui.h"
#include "viewsnaps.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the Viewsnaps page in Settings, laid out like the Triggers page
// (triggers_page.h): the viewsnap rows first (Viewsnaps on, Auto count
// divider, Count divider, Show the snap hint), then every map's routes in two
// sub-sections, the player's own routes and the base routes. A map's routes are
// its set: the player's file when there is one, else the base file. Use picks
// the route the map arms (the picks the route editor writes too, picks_setting),
// Edit opens the route editor on the map loaded now (the editor itself is in
// Session settings' Practice tools), Revert to base deletes only the player's
// file after a second press. The "viewsnaps" data model and screen
// (screens/viewsnaps/page.rml). It changes no gameplay, so it works in both
// modes. All calls on the game thread, when the page opens or a button is
// pressed; never per frame.
namespace p2sr::viewsnaps {
	// one route as RML binds it (plain fields, fixed buffers).
	struct page_row_t {
		std::int32_t m_index;       // for use( index ), edit( index ) and revert( index )
		std::int32_t m_route;       // its place in its map's file, which use( index ) picks
		bool         m_yours;       // from the player's file
		bool         m_used;        // the map arms this route where it holds: its key is the map's used_pick
		bool         m_can_use;     // Use shows: it is in the map's set and not in use
		bool         m_replaced;    // a base route the player's own set for its map replaces
		bool         m_current;     // the map loaded now
		bool         m_loaded;      // Loaded now: of the map loaded now and in use, so it arms there
		bool         m_first;       // the first route of its map: the map's name and Revert show here
		bool         m_first_base;  // the first base route, under the base routes' heading
		char         m_map[ 64 ];
		char         m_title[ 64 ];    // the map's name (settings::map_label)
		char         m_name[ 64 ];     // the route's own name (route_label); empty when it is only the map's name
		char         m_state[ 32 ];    // "Your route" or "Base route"
		char         m_detail[ 128 ];  // its place (a colour, CM), its snaps, and whether it is replaced
		char         m_revert[ 16 ];   // "Revert to base", or "Delete" with no base set to go back to
		char         m_confirm[ 96 ];  // what the second press does
	};

	// the page's route rows from the player's and the base files (read_route_files),
	// the player's first, each map's routes together in file order; picks is the
	// picks_setting's text. never reads a file itself.
	std::vector< page_row_t > list_rows( const std::vector< route_file_t >& yours,
	                                     const std::vector< route_file_t >& base, const std::string& picks,
	                                     const char* current_map );

	struct page_sources_t {
		Ui*                       m_ui;
		Events*                   m_events;    // map loads mark the current map; may be null
		settings::SettingsScreen* m_settings;  // the page joins its navigation; may be null
		Config*                   m_config;
		Viewsnaps*                m_viewsnaps;
		const char*               m_base_folder;  // copied
		const char*               m_user_folder;  // copied
		const game_state_t*       m_state;        // the map loaded now; may be null

		// opens the route editor on the map loaded now, closing Settings
		// (Client::open_viewsnap_editor); false when it was refused. null: no Edit.
		bool ( *m_edit )( void* context );
		void* m_context;
	};

	class ViewsnapsPage {
	public:
		static constexpr const char* page_id    = "viewsnaps";
		static constexpr const char* screen_id  = "viewsnaps_page";
		static constexpr const char* model_name = "viewsnaps";
		static constexpr const char* document   = "screens/viewsnaps/page.rml";
		static constexpr std::size_t max_rows{ 512 };

		// the sub-sections: the settings (0), the player's routes (1), the base routes (2).
		static constexpr std::int32_t section_count{ 3 };

		ViewsnapsPage( ) = default;
		~ViewsnapsPage( );
		ViewsnapsPage( const ViewsnapsPage& )            = delete;
		ViewsnapsPage& operator=( const ViewsnapsPage& ) = delete;

		// registers the screen and its model, and adds the page to Settings;
		// false when the UI or Settings refused any of it.
		bool install( const page_sources_t& sources );
		void remove( );

		// read the folders again and show them, and the settings rows.
		void refresh( );

		// Use: the route is picked for its map. false for one that can't be.
		bool use( std::size_t index );

		// Revert asks first: ask_revert shows the row's confirm, which calls revert.
		bool ask_revert( std::size_t index );
		void cancel_revert( );
		bool revert( std::size_t index );

		// Edit: the editor, for the map loaded now only.
		bool edit( std::size_t index );
		bool edit_loaded( );

		std::int32_t confirming( ) const noexcept {
			return m_confirm;
		}

		const page_row_t* rows( ) const noexcept {
			return m_rows.data( );
		}

		std::size_t row_count( ) const noexcept {
			return m_count;
		}

		const char* notice( ) const noexcept {
			return m_notice;
		}

		bool open( );
		void close( );

		// a key on the page (ui_key): Escape takes back a confirm or a value
		// list, else leaves; Page Up and Page Down go to the other sub-section,
		// then the pages around; the arrows work the settings rows.
		void key( std::int32_t key, bool shift );

	private:
		static void on_map_loaded( void* context, const map_loaded_event_t& event );
		void        opened( );

		// the page and its rows in Settings' search (settings::search_source_t).
		bool        add_to_settings( settings::SettingsScreen& settings );
		static void search_entries( void* context, settings::search_add_fn_t add, void* sink );
		static bool show_search_entry( void* context, std::int32_t group, std::int32_t item );

		page_sources_t            m_sources{ };
		std::string               m_base_folder;
		std::string               m_user_folder;
		ui_model_t                m_model{ invalid_model };
		std::vector< page_row_t > m_rows;  // max_rows, made at install and never resized
		std::size_t               m_count{ };
		char                      m_status[ 64 ]{ };
		char                      m_notice[ 320 ]{ };
		std::int32_t              m_confirm{ -1 };
		std::int32_t              m_yours{ };  // rows that are the player's own
		bool                      m_listening{ };
	};
}
