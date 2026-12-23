#pragma once

#include "events.h"
#include "game_state.h"
#include "settings/settings_screen.h"
#include "ui.h"
#include "ui_bind.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the Split triggers page in Settings: its settings, then every map with a trigger set in user data, the player's own
// and the community's (the base sets), and what can be done with one: edit, revert, make it yours. it changes no
// gameplay, so it works in both modes. game thread, never per frame.
namespace p2sr::triggers {
	// one map's sets in user data.
	struct set_entry_t {
		std::string m_map;
		bool        m_user{ };  // triggers/user/<map>.triggers.json exists: it is the active set
		bool        m_base{ };  // triggers/base/<map>.triggers.json exists
	};

	// every map with a user or base file, sorted by map name. reads folder
	// listings only, never the files.
	std::vector< set_entry_t > list_sets( const char* user_data );

	// deletes triggers/user/<map>.triggers.json and nothing else, so the
	// base set is active again. false with the reason when there was no
	// user file or it couldn't be deleted.
	bool revert_to_base( const char* user_data, const char* map, std::string& error );

	// Make it yours: the map's base set copied to triggers/user/<map>.triggers.json. false with the reason when
	// there is a user file already, no base file, or it couldn't be written.
	bool make_yours( const char* user_data, const char* map, std::string& error );

	// one map as RML binds it (plain fields, fixed buffers).
	struct page_row_t {
		std::int32_t m_index;    // for edit( index ), revert( index ) and so on
		bool         m_user;     // the user's set is active: it can be edited and reverted
		bool         m_current;  // the map loaded now
		char         m_map[ 64 ];
		char         m_title[ 64 ];    // the chamber's name, or the map
		char         m_detail[ 96 ];   // "5 splits. Replaces the community set."
		char         m_revert[ 16 ];   // "Revert", or "Delete" with no base set to go back to
		char         m_confirm[ 96 ];  // what the second press does
	};

	// the row for one entry, whose set has this many splits.
	void page_row( const set_entry_t& entry, std::size_t splits, const char* current_map, page_row_t& row ) noexcept;

	struct page_sources_t {
		Ui*                       m_ui;
		Events*                   m_events;     // map loads mark the current map; may be null
		settings::SettingsScreen* m_settings;   // the page joins its navigation; may be null
		const char*               m_user_data;  // copied
		const game_state_t*       m_state;      // the map loaded now; may be null

		// the map loaded now got another set (its user file was made or deleted): the matcher and the overlay read it
		// again. may be null.
		void ( *m_reload )( void* context );

		// opens the trigger editor on the map loaded now, closing Settings
		// (Client::open_trigger_editor); false when it was refused (it says
		// why). null: no Edit buttons work.
		bool ( *m_edit )( void* context );
		void* m_context;
	};

	class TriggersPage {
	public:
		static constexpr const char* page_id    = "triggers";
		static constexpr const char* screen_id  = "triggers";
		static constexpr const char* model_name = "triggers";
		static constexpr const char* document   = "screens/triggers/triggers.rml";
		static constexpr std::size_t max_rows{ 512 };

		// the page's sections: Splitting, whose rows are settings, then the two lists.
		static constexpr std::int32_t section_count{ 3 };
		static constexpr std::int32_t yours_section{ 1 };
		static constexpr std::int32_t community_section{ 2 };

		TriggersPage( ) = default;
		~TriggersPage( );
		TriggersPage( const TriggersPage& )            = delete;
		TriggersPage& operator=( const TriggersPage& ) = delete;

		// registers the screen and its model, and adds the page to Settings;
		// false when the UI or Settings refused any of it.
		bool install( const page_sources_t& sources );
		void remove( );

		// list the folders again and show them.
		void refresh( );

		// Revert on a row of the player's own: ask_revert shows the row's question, whose button calls revert. false
		// for another row or when the file couldn't be deleted (a toast says why).
		bool ask_revert( std::size_t index );
		void cancel_revert( );
		bool revert( std::size_t index );

		// Make it yours on a community row: a copy to edit, used from then on.
		bool make_yours( std::size_t index );

		// the row being confirmed, -1 for none.
		std::int32_t confirming( ) const noexcept {
			return m_confirm;
		}

		// Edit on a row: the editor, for the map loaded now only. false for
		// another map's row (a toast says to load it) or when refused.
		bool edit( std::size_t index );

		// Make a set for this map: the editor on the map loaded now, which
		// has no set yet.
		bool edit_loaded( );

		bool open( );
		void close( );

		// a key on the page (ui_key): Escape takes back a question first, the rest is as on Settings' list.
		void key( std::int32_t key, bool shift, bool control );

		const page_row_t* rows( ) const noexcept {
			return m_rows.data( );
		}

		std::size_t row_count( ) const noexcept {
			return m_count;
		}

		// how many of the rows are the player's own sets; the others are the community's.
		std::int32_t yours_count( ) const noexcept {
			return m_yours;
		}

	private:
		void bind_events( model_binder_t& bind );

		// the page and its rows in Settings' search (settings::search_source_t).
		bool add_to_settings( settings::SettingsScreen& settings );
		void search_entries( settings::search_add_fn_t add, void* sink ) const;
		bool show_search_entry( std::int32_t section, std::int32_t item );

		void opened( );
		void on_map_loaded( const map_loaded_event_t& event );

		// Revert's button: the first press asks, the second reverts.
		void revert_pressed( std::size_t index );

		// the row's set changed on disk: the map being played follows at once.
		void set_changed( std::size_t index );

		const char* current_map( ) const noexcept;
		void        dirty( const char* name );

		page_sources_t m_sources{ };
		std::string    m_user_data;
		ui_model_t     m_model{ invalid_model };

		// max_rows rows, made at install and never resized, so the UI's
		// pointer to them stays valid; too big for a Client on a test's stack.
		std::vector< page_row_t > m_rows;
		std::size_t               m_count{ };
		std::int32_t              m_confirm{ -1 };
		std::int32_t              m_yours{ };         // rows that are the player's own sets, listed first
		bool                      m_can_make{ };      // a map without a set is loaded: Make a set shows
		char                      m_loaded[ 64 ]{ };  // that map's name
		char                      m_loaded_map[ 64 ]{ };
		bool                      m_listening{ };
	};
}
