#pragma once

#include "events.h"
#include "modpacks.h"
#include "page_requests.h"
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
// calls on the game thread, when the page is used or a scan comes back. a
// click arrives on the thread that presents: it is queued (page_requests.h)
// and run at the game thread's next frame, which costs one atomic load a
// frame while nothing waits.
namespace p2sr::modpacks {
	// one modpack as RML binds it (plain fields, fixed buffers).
	struct page_row_t {
		std::int32_t m_index;  // for toggle( index ), up( index ), down( index )
		bool         m_enabled;
		bool         m_first;
		bool         m_last;
		char         m_name[ 64 ];
		char         m_detail[ 96 ];  // what it holds
		char         m_error[ 256 ];  // why it, or part of it, isn't mounted
	};

	// the row for one modpack.
	void page_row( const pack_info_t& pack, page_row_t& row ) noexcept;

	struct page_sources_t {
		Ui*                       m_ui;
		Events*                   m_events;    // the frame that runs the clicks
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

		// what a click asks for, on the game thread.
		bool toggle( std::size_t index );
		bool move( std::size_t index, int places );
		// the "Apply changes on their own" switch (#417).
		void toggle_watch( );

		// a click, from any thread: run at the game thread's next frame.
		void request( const page_request_t& request ) {
			m_requests.push( request );
		}

		void close( );

		const page_row_t* rows( ) const noexcept {
			return m_rows.data( );
		}

		std::size_t row_count( ) const noexcept {
			return m_count;
		}

	private:
		static void on_frame( void* context, const frame_event_t& event );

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
		bool                       m_watch{ };  // "Apply changes on their own" (#417)
		PageRequests               m_requests;
		bool                       m_listening{ };
	};
}
