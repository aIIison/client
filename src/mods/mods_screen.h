#pragma once

#include "config.h"
#include "events.h"
#include "mod_loader.h"
#include "settings/settings_screen.h"
#include "ui.h"
#include "ui_bind.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the Mods page in Settings (plan section 4): every mod folder with its version, author, state, and the switch that
// turns it on or off from the next start. a mod's settings show here too, in place of the list, as Settings' own
// rows (SettingsScreen::show_page_rows). game thread, never per frame.
namespace p2sr::mods {
	// one mod as RML binds it (plain fields, fixed buffers).
	struct mod_row_t {
		std::int32_t m_index;  // for toggle( index )
		std::int32_t m_state;  // mod_state_t
		bool         m_native;
		bool         m_practice_only;
		bool         m_switchable;   // it has a switch: the manifest named the mod
		bool         m_enabled;      // the switch
		bool         m_pending;      // the switch changed since this start
		bool         m_first_party;  // the build's own: shown as built in
		bool         m_unverified;   // native and not on the build's list: shown as unverified
		bool         m_focused;      // the keyboard's row
		bool         m_settings;     // it has settings rows: its settings button, and the navigation opens them
		char         m_id[ 64 ];     // its folder's name, which owns its settings
		char         m_name[ 64 ];
		char         m_version[ 24 ];
		char         m_author[ 64 ];
		char         m_state_name[ 24 ];  // capitalised: "Loaded", "Off in Run mode"
		char         m_detail[ 256 ];     // the error, why it is off, or the description
		char         m_note[ 48 ];        // what the next start does, when the switch changed
	};

	// the row for one mod.
	void mod_row( const mod_status_t& status, mod_row_t& row ) noexcept;

	// where the screen's mods come from: the client hands it the loader's status, ui_sandbox a made-up
	// one.
	struct mods_sources_t {
		Ui*                       m_ui;
		Config*                   m_config;     // the switches; null: they don't switch
		Events*                   m_events;     // mode_changed shows "off in Run mode" again; may be null
		settings::SettingsScreen* m_settings;   // the page joins its navigation; may be null
		const char*               m_folder;     // where mods go, shown when there are none
		bool                      m_safe_mode;  // -p2sr_safe: no mod loaded this start

		std::vector< mod_status_t > ( *m_status )( void* context );
		void* m_context;

		// quits the game, for "Quit to apply"; null: the page offers none.
		bool ( *m_quit )( void* context );
		void* m_quit_context;
	};

	class ModsScreen {
	public:
		static constexpr const char* page_id    = "mods";
		static constexpr const char* screen_id  = "mods";
		static constexpr const char* model_name = "mods";
		static constexpr const char* document   = "screens/mods/mods.rml";
		static constexpr std::size_t max_mods{ 64 };

		ModsScreen( ) = default;
		~ModsScreen( );
		ModsScreen( const ModsScreen& )            = delete;
		ModsScreen& operator=( const ModsScreen& ) = delete;

		// registers the screen and its model, and adds the Mods page to Settings; false when the UI or
		// Settings refused any of it.
		bool install( const mods_sources_t& sources );
		void remove( );

		// read the status again and show it.
		void refresh( );

		// flip a mod's switch and save the config; the mod loads or stays off from the next start. false
		// for a row without a switch.
		bool toggle( std::size_t index );

		bool open( );
		void close( );

		// a key on the page (ui_key), as Settings' list takes them: Escape steps back, Enter answers the
		// quit question, the arrows move and switch, Shift+Enter opens a mod's settings, Page Up and Page
		// Down leave. a press first shows the focus.
		void key( std::int32_t key, bool shift = false );

		// a mod's settings (its row index) in place of the list, scrolled to its top, or with highlight (a
		// setting, the search's match) in view and highlighted. false for a mod without settings.
		bool open_settings( std::int32_t index, setting_id_t highlight = invalid_setting );

		// back from a mod's settings to the list, at that mod.
		void back( );

		// a mod in the navigation: its settings when it has some, else its row in the list, in view.
		void pick( std::int32_t index );

		// the mod whose settings show; -1 for the list.
		std::int32_t viewing( ) const noexcept {
			return m_viewing;
		}

		// focus a mod (its row index); shown puts the ring on it and scrolls it into view (the keyboard,
		// the navigation), else only the keys go on from there (a click on its row).
		void focus( std::int32_t index, bool shown );

		// "Quit to apply": the first call asks, the second quits. false when there is nothing to apply or
		// no way to quit.
		bool quit( );
		void cancel_quit( );

		// shows the mods folder in the system's file manager, made first if it isn't there yet.
		bool open_folder( );

		std::int32_t focused( ) const noexcept {
			return m_focus;
		}

		bool confirming( ) const noexcept {
			return m_confirm;
		}

		const mod_row_t* rows( ) const noexcept {
			return m_rows.data( );
		}

		std::size_t row_count( ) const noexcept {
			return m_count;
		}

		const char* status_text( ) const noexcept {
			return m_status;
		}

	private:
		bool bind_model( );
		void bind_events( model_binder_t& bind );
		void on_mode( const mode_changed_event_t& event );

		// the page in Settings' navigation and search.
		bool add_to_settings( settings::SettingsScreen& settings );
		void search_entries( settings::search_add_fn_t add, void* sink ) const;
		bool show_result( std::int32_t section, std::int32_t item );

		// this page's place in Settings' navigation; -1 for none.
		std::int32_t page_index( ) const noexcept;

		// the page before (-1) or after (1) this one in Settings.
		void turn_page( std::int32_t direction );

		// the page opened (its document's show): its rows read again, back at the list when the page was
		// left since a mod's settings were opened. one opened as it shows (the search's match) stays.
		void opened( );
		void left( );
		void show_settings( std::int32_t index );
		void set_editing( bool editing );

		// the keys: on the list, and on a mod's settings.
		void escape( );
		void move_focus( std::int32_t key );
		void act_on_focused( std::int32_t key, bool shift );
		void settings_key( std::int32_t key, bool shift );
		bool searching( ) const noexcept;

		// whether a mod's row still is the one whose settings show.
		bool viewed_gone( ) const noexcept;
		void show_texts( std::size_t mods, std::size_t loaded, std::size_t failed );

		// the settings row's place on the page; -1 for none.
		std::int32_t place_of( setting_id_t setting ) const;

		// the rows' focus flags follow m_focus.
		void mark_focus( );

		mods_sources_t                       m_sources{ };
		ui_model_t                           m_model{ invalid_model };
		std::array< mod_row_t, max_mods >    m_rows{ };
		std::array< setting_id_t, max_mods > m_switches{ };
		std::size_t                          m_count{ };
		char                                 m_status[ 64 ]{ };
		char                                 m_notice[ 128 ]{ };  // safe mode, or a change waiting for the next start
		char                                 m_folder[ 260 ]{ };
		std::int32_t                         m_focus{ };
		bool                                 m_focus_shown{ };
		bool                                 m_editing{ };  // a text field (the search) has the keys
		bool                                 m_pending{ };  // a switch changed since this start
		bool                                 m_confirm{ };  // "Quit to apply" asks
		bool                                 m_can_quit{ };
		bool                                 m_listening{ };
		std::int32_t                         m_viewing{ -1 };  // the mod whose settings show; -1 for the list
		bool                                 m_left{ };        // the page closed since a mod's settings were opened
		char                                 m_view_id[ 64 ]{ };
		char                                 m_view_name[ 64 ]{ };
		char                                 m_view_version[ 24 ]{ };
	};
}
