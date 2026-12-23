#pragma once

#include "modpacks.h"
#include "settings/settings_screen.h"
#include "ui.h"
#include "ui_bind.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the Modpacks page in Settings: every modpack folder in its order,
// first wins, with its switch, Up and Down, and Reload, which reads the
// folders again and reloads what changed in the running game; Open folder
// shows the modpacks folder. The bar has Settings' search, and the keyboard
// works the page as on Settings' list: Up and Down (Home, End) move
// between "Apply changes on their own" and the modpacks, Left and Right or
// Enter switch one, Shift with Up or Down moves a modpack in the order, Page
// Up and Page Down scroll through the sub-sections, which show one under the
// other in one list, then go on to the pages around. The
// "modpacks" data model and screen (screens/modpacks/modpacks.rml). All
// calls on the game thread, when the page is used or a scan comes back;
// never per frame.
namespace p2sr::modpacks {
	// one modpack as RML binds it (plain fields, fixed buffers).
	struct page_row_t {
		std::int32_t m_index;  // for toggle( index ), up( index ), down( index )
		bool         m_enabled;
		bool         m_first;
		bool         m_last;
		char         m_name[ 64 ];
		char         m_detail[ 96 ];   // what it holds
		char         m_error[ 256 ];   // why it, or part of it, isn't mounted
		char         m_warning[ 96 ];  // it is mounted, but not approved for runs
	};

	// the row for one modpack.
	void page_row( const pack_info_t& pack, page_row_t& row ) noexcept;

	struct page_sources_t {
		Ui*                       m_ui;
		settings::SettingsScreen* m_settings;  // the page joins its navigation; may be null
		Modpacks*                 m_modpacks;
		// why the modpacks are off ("switched off for this client"), or null while
		// they are on.
		const char* ( *m_off_reason )( void* context );
		void* m_context;
	};

	class ModpacksPage {
	public:
		static constexpr const char* page_id    = "modpacks";
		static constexpr const char* screen_id  = "modpacks";
		static constexpr const char* model_name = "modpacks";
		static constexpr const char* document   = "screens/modpacks/modpacks.rml";
		static constexpr std::size_t max_rows{ 64 };

		ModpacksPage( ) = default;
		~ModpacksPage( );
		ModpacksPage( const ModpacksPage& )            = delete;
		ModpacksPage& operator=( const ModpacksPage& ) = delete;

		// registers the screen and its model, adds the page to Settings and
		// reads the modpack folder once; false when the UI or Settings
		// refused any of it.
		bool install( const page_sources_t& sources );
		void remove( );

		// show the modpacks' list and state again.
		void refresh( );

		bool toggle( std::size_t index );
		bool move( std::size_t index, int places );
		// the "Apply changes on their own" switch.
		void toggle_watch( );

		// shows the modpacks folder in the system's file manager.
		bool open_folder( );

		// a key on the page (ui_key), shift held or not; see above. Escape
		// ends a search, else leaves.
		void key( std::int32_t key, bool shift );

		// the keyboard's row: 0 "Apply changes on their own", then each
		// modpack (its index + 1). shown puts the ring on it.
		void focus( std::int32_t row, bool shown );

		std::int32_t focused( ) const noexcept {
			return m_focus;
		}

		void close( );

		const page_row_t* rows( ) const noexcept {
			return m_rows.data( );
		}

		std::size_t row_count( ) const noexcept {
			return m_count;
		}

	private:
		bool bind_model( );
		void bind_events( model_binder_t& bind );
		void move_up( std::size_t index );
		void move_down( std::size_t index );
		void reload( );
		void set_editing( bool editing );

		// the page in Settings' navigation and search.
		bool        add_to_settings( settings::SettingsScreen& settings );
		static void search_entries( void* context, settings::search_add_fn_t add, void* sink );
		static bool show_result( void* context, std::int32_t section, std::int32_t item );

		// this page's place in Settings' navigation; -1 for none.
		std::int32_t page_index( ) const noexcept;
		// the next sub-section, past the ends the page before or after.
		void turn( std::int32_t direction );

		page_sources_t m_sources{ };
		ui_model_t     m_model{ invalid_model };
		// max_rows of each, made once by install, on the heap: the Client
		// that holds the page is half a megabyte already.
		std::vector< page_row_t >  m_rows;
		std::vector< std::string > m_names;  // the modpack each row shows
		std::size_t                m_count{ };
		char                       m_status[ 64 ]{ };
		char                       m_notice[ 256 ]{ };
		char                       m_folder[ 260 ]{ };
		bool                       m_busy{ };
		bool                       m_watch{ };  // "Apply changes on their own"
		std::int32_t               m_focus{ };
		bool                       m_focus_shown{ };
		bool                       m_editing{ };  // a text field (the search) has the keys
	};
}
