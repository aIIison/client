#pragma once

#include "events.h"
#include "game_state.h"
#include "settings/settings_screen.h"
#include "ui.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the Triggers page in Settings (task 3.13): every map with a trigger set in
// user data, which set is active (the user's own or the base set, with the
// base set's commit), reverting a user set to base (deleting only the
// user's file, after a second press to confirm, #874), exporting a user set
// to SAR's cfg syntax, and Edit, which opens the trigger editor on the map
// loaded now. Its two sub-sections, the player's own sets and the base
// sets, show one under the other in one scrolling list (#902). The "triggers"
// data model and screen (screens/triggers/triggers.rml). It changes no
// gameplay, so it works in both modes. All calls on the game thread, when
// the page opens or a button is pressed; never per frame.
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

	// <user data>/triggers/export/<map>.cfg: the user's set for map in SAR's
	// syntax (export_sar), for people who still time with SAR. path is the
	// file written. false with the reason when there is no readable user
	// set or the file couldn't be written.
	bool export_user_set( const char* user_data, const char* map, std::string& path, std::string& error );

	// one map as RML binds it (plain fields, fixed buffers).
	struct page_row_t {
		std::int32_t m_index;       // for revert( index ) and export( index )
		bool         m_user;        // the user's set is active: it can be reverted and exported
		bool         m_base;        // a base set is there
		bool         m_current;     // the map loaded now
		bool         m_first_base;  // the first base set, under the base sets' heading (the player's own come first)
		char         m_map[ 64 ];
		char         m_title[ 64 ];    // the chamber's name, or the map
		char         m_state[ 32 ];    // "Your set" or "Base set"
		char         m_detail[ 96 ];   // the base set's commit, and whether it is overridden
		char         m_revert[ 16 ];   // "Revert to base", or "Delete" with no base set to go back to
		char         m_confirm[ 96 ];  // what the second press does
	};

	// the row for one entry; commit is the base set's (may be empty).
	void page_row( const set_entry_t& entry, const char* commit, const char* current_map, page_row_t& row ) noexcept;

	struct page_sources_t {
		Ui*                       m_ui;
		Events*                   m_events;     // map loads mark the current map; may be null
		settings::SettingsScreen* m_settings;   // the page joins its navigation; may be null
		const char*               m_user_data;  // copied
		const game_state_t*       m_state;      // the map loaded now; may be null

		// the map loaded now got another set (its user file was deleted):
		// the matcher and the overlay read it again. may be null.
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
		// the sub-sections: the player's own sets (0), then the base sets (1).
		static constexpr std::int32_t section_count{ 2 };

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

		// the row's buttons; false for a row without a user set or when the
		// file couldn't be deleted or written (notice( ) says why). Revert
		// asks first: ask_revert shows the row's confirm, which calls revert.
		bool ask_revert( std::size_t index );
		void cancel_revert( );
		bool revert( std::size_t index );
		bool export_set( std::size_t index );

		// the row being confirmed, -1 for none.
		std::int32_t confirming( ) const noexcept {
			return m_confirm;
		}

		// Edit on a row: the editor, for the map loaded now only. false for
		// another map's row (the notice says to load it) or when refused.
		bool edit( std::size_t index );
		// Make a set for this map: the editor on the map loaded now, which
		// has no set yet.
		bool edit_loaded( );

		bool open( );
		void close( );

		// a key on the page (ui_key): Escape takes back a confirm, else
		// leaves; Page Up and Page Down scroll to the other sub-section, then
		// go on to the pages around.
		void key( std::int32_t key );

		const page_row_t* rows( ) const noexcept {
			return m_rows.data( );
		}

		std::size_t row_count( ) const noexcept {
			return m_count;
		}

		const char* notice( ) const noexcept {
			return m_notice;
		}

	private:
		static void on_map_loaded( void* context, const map_loaded_event_t& event );

		const char* current_map( ) const noexcept;

		page_sources_t m_sources{ };
		std::string    m_user_data;
		ui_model_t     m_model{ invalid_model };
		// max_rows rows, made at install and never resized, so the UI's
		// pointer to them stays valid; too big for a Client on a test's stack.
		std::vector< page_row_t > m_rows;
		std::size_t               m_count{ };
		char                      m_status[ 64 ]{ };
		char                      m_notice[ 320 ]{ };
		char                      m_folder[ 260 ]{ };
		std::int32_t              m_confirm{ -1 };
		std::int32_t              m_yours{ };     // rows that are the player's own sets
		bool                      m_can_make{ };  // a map is loaded and it has no set: Make a set shows
		bool                      m_listening{ };
	};
}
