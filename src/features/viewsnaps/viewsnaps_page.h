#pragma once

#include "config.h"
#include "events.h"
#include "game_state.h"
#include "settings/row_places.h"
#include "settings/settings_screen.h"
#include "ui.h"
#include "viewsnaps.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the Viewsnaps page in Settings: the viewsnap rows, then the player's own routes and the community's. it picks the
// route a map arms, opens the route editor on the map loaded now, makes a community route the player's own and deletes
// the player's file for a map. it changes no gameplay, so it works in both modes.
namespace p2sr::viewsnaps {
	// one route as RML binds it (plain fields, fixed buffers).
	struct page_row_t {
		std::int32_t m_index;    // for use( index ), edit( index ) and so on
		std::int32_t m_route;    // its place in its map's file, which use( index ) picks
		bool         m_yours;    // from the player's file
		bool         m_in_use;   // on the map loaded now the route that arms; on another map one that will there
		bool         m_can_use;  // it doesn't arm where it holds, but would once it is picked
		bool         m_current;  // the map loaded now
		char         m_map[ max_map_name ];
		char         m_title[ max_map_name ];  // the map's name (settings::map_label)
		char         m_name[ 64 ];             // the route's own name (route_label); empty when it is only the map's name
		char         m_detail[ 128 ];          // "Orange. 4 snaps. Replaces the community routes."
		char         m_revert[ 16 ];           // "Revert", or "Delete" with no community routes to go back to
		char         m_confirm[ 96 ];          // what the second press does
	};

	// one of the player's files that can't be read, as RML binds it.
	struct broken_row_t {
		char m_map[ max_map_name ];
		char m_title[ max_map_name ];  // the map's name
		char m_text[ 256 ];            // broken_text
	};

	// what the page's route rows show.
	struct page_routes_t {
		const std::vector< snap_route_t >& m_routes;     // every map's in use, the player's or the community's
		const std::vector< route_file_t >& m_community;  // the community's, also those the player's replace
		std::string                        m_picks;      // picks_setting's text

		// where the player is, srconfigs' category there, and the route that arms; null for none.
		settings::here_t    m_here{ };
		std::string         m_category{ };
		const snap_route_t* m_arms{ };
	};

	// the page's route rows: the player's first, then the community's for the other maps, the map loaded now first in
	// each, and each map's routes together in file order.
	std::vector< page_row_t > list_rows( const page_routes_t& page );

	// how many of the rows are the player's own routes; the others are the community's.
	std::int32_t yours_count( const std::vector< page_row_t >& rows ) noexcept;

	// where the player's route that Revert asked about is in rows now; -1 when it is gone.
	std::int32_t question_row( const std::vector< page_row_t >& rows, const page_row_t& asked ) noexcept;

	struct page_sources_t {
		Ui*                       m_ui;
		Events*                   m_events;    // loads and the mode, which move the marks; may be null
		settings::SettingsScreen* m_settings;  // the page joins its navigation; may be null
		Config*                   m_config;
		Viewsnaps*                m_viewsnaps;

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
		static constexpr std::size_t max_broken{ 128 };

		// the page's sections: Viewsnaps, Mouse and Routes, whose rows are settings, then the two lists.
		static constexpr std::int32_t section_count{ 5 };
		static constexpr std::int32_t yours_section{ 3 };
		static constexpr std::int32_t community_section{ 4 };

		ViewsnapsPage( ) = default;
		~ViewsnapsPage( );
		ViewsnapsPage( const ViewsnapsPage& )            = delete;
		ViewsnapsPage& operator=( const ViewsnapsPage& ) = delete;

		// registers the screen and its model, and adds the page to Settings;
		// false when the UI or Settings refused any of it.
		bool install( const page_sources_t& sources );
		void remove( );

		// shows the routes as they are now, the player's files read again.
		void refresh( );

		// Use: the route is picked for its map. false for one that can't be.
		bool use( std::size_t index );

		// Revert asks first: ask_revert shows the row's confirm, which calls revert.
		bool ask_revert( std::size_t index );
		void cancel_revert( );
		bool revert( std::size_t index );

		// Make it yours: the map's community routes in the player's own file, to edit.
		bool make_yours( std::size_t index );

		// Edit: the editor, for the map loaded now only (a toast says to load another's).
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

		const broken_row_t* broken( ) const noexcept {
			return m_broken.data( );
		}

		std::size_t broken_count( ) const noexcept {
			return m_broken_count;
		}

		bool open( );
		void close( );

		// a key on the page (ui_key): Escape takes back a question first, the rest is as on Settings' list.
		void key( std::int32_t key, bool shift, bool control );

	private:
		bool bind_model( );
		void opened( );

		// the player is on another map, or in another mode: a page that shows follows.
		template < typename event_t >
		void moved( const event_t& event );

		// a row of the player's own, which Revert shows on.
		bool revertible( std::size_t index ) const noexcept;

		// Revert's button: the first press asks, the second reverts.
		void revert_pressed( std::size_t index );

		// the page and its rows in Settings' search (settings::search_source_t).
		bool add_to_settings( settings::SettingsScreen& settings );
		void search_entries( settings::search_add_fn_t add, void* sink ) const;
		bool show_search_entry( std::int32_t subsection, std::int32_t item );

		page_sources_t m_sources{ };
		ui_model_t     m_model{ invalid_model };

		// bound values.
		std::vector< page_row_t >   m_rows;  // max_rows, made at install and never resized
		std::size_t                 m_count{ };
		std::vector< broken_row_t > m_broken;  // max_broken, likewise
		std::size_t                 m_broken_count{ };
		std::int32_t                m_confirm{ -1 };
		std::int32_t                m_yours{ };                   // rows that are the player's own routes, listed first
		bool                        m_can_make{ };                // a map without routes is loaded: Make a route shows
		char                        m_loaded[ max_map_name ]{ };  // that map's name
		char                        m_loaded_map[ max_map_name ]{ };
	};
}
