#pragma once

#include "events.h"
#include "settings_screen.h"
#include "ui.h"

#include <cstdint>

// the Session settings panel (#1079), which the pause menu opens: the in-play
// tools a player switches while playing, as Settings rows that last until the
// game restarts (session_rows.h; a row marked Saved keeps its value). It is
// Settings' own row model shown as a game page's client rows are: the
// "session" page of the layout (settings_layout.h), whose rows keep their
// binds, conditions, menus and Run mode behaviour. The panel only owns its
// screen and its keys. Everything on the game thread.
namespace p2sr::settings {
	class SessionPanel {
	public:
		static constexpr const char* screen_id  = SettingsScreen::session_screen_id;
		static constexpr const char* model_name = "session";
		static constexpr const char* document   = "screens/session/session.rml";

		// the section whose heading has the Edit triggers button.
		static constexpr const char* trigger_section = "Trigger tools";

		struct sources_t {
			Ui*             m_ui;
			Events*         m_events;    // may be null: it never closes by itself
			SettingsScreen* m_settings;  // its models show the rows
			void*           m_context;
			// open the trigger editor (Client::open_trigger_editor), which
			// says itself why it can't; null: no button.
			bool ( *m_edit_triggers )( void* context ){ };
			// the pause menu is still up under the panel; null: always. The
			// panel closes with it when the game resumes.
			bool ( *m_active )( void* context ){ };
			// the run mode, and the switch to Practice (the pause menu's, which
			// asks first in a run); null: no note on the panel.
			bool ( *m_run_mode )( void* context ){ };
			void ( *m_practice )( void* context ){ };
		};

		SessionPanel( ) = default;
		~SessionPanel( );
		SessionPanel( const SessionPanel& )            = delete;
		SessionPanel& operator=( const SessionPanel& ) = delete;

		bool install( const sources_t& sources );
		void remove( );

		bool open( );
		void close( );
		bool showing( ) const noexcept {
			return m_open;
		}

		// a key on the panel (ui_key): the arrows and Home and End move
		// between rows, the rest act on the focused row as in Settings (Left
		// and Right change, Enter switches, Delete resets, Shift+Enter opens
		// the row's menu); Escape closes the bar over the top, then the panel.
		void key( std::int32_t key, bool shift = false );

	private:
		static void on_frame( void* context, const frame_event_t& event );
		void        refresh_mode( bool rebuild );

		sources_t  m_sources{ };
		ui_model_t m_model{ invalid_model };
		bool       m_run_locked{ };  // bound: Run mode, where the practice tools are locked
		bool       m_open{ };
	};
}
