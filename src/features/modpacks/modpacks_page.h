#pragma once

#include "events.h"
#include "modpacks.h"
#include "settings/settings_screen.h"
#include "ui.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the Modpacks page in Settings (#230): every modpack folder in its order,
// first wins, with its switch, Up and Down, and Reload, which reads the
// folders again and reloads what changed in the running game. The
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
		char         m_detail[ 96 ];  // what it holds
		char         m_error[ 160 ];  // why it, or part of it, isn't mounted
	};

	// the row for one modpack.
	void page_row( const pack_info_t& pack, page_row_t& row ) noexcept;

	struct page_sources_t {
		Ui*                       m_ui;
		Events*                   m_events;    // mode_changed shows "off in Run mode" again; may be null
		settings::SettingsScreen* m_settings;  // the page joins its navigation; may be null
		Modpacks*                 m_modpacks;
		// why the modpacks are off ("Off in Run mode..."), or null while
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

		void close( );

		const page_row_t* rows( ) const noexcept {
			return m_rows.data( );
		}

		std::size_t row_count( ) const noexcept {
			return m_count;
		}

	private:
		static void on_mode( void* context, const mode_changed_event_t& event );

		page_sources_t m_sources{ };
		ui_model_t     m_model{ invalid_model };
		// max_rows of each, made once by install: the Client lives on the
		// stack in tests, so its pages keep big tables on the heap.
		std::vector< page_row_t >  m_rows;
		std::vector< std::string > m_names;  // the modpack each row shows
		std::size_t                m_count{ };
		char                       m_status[ 64 ]{ };
		char                       m_notice[ 256 ]{ };
		char                       m_folder[ 260 ]{ };
		bool                       m_busy{ };
		bool                       m_listening{ };
	};
}
