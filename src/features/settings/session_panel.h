#pragma once

#include "events.h"
#include "settings_screen.h"
#include "ui.h"

#include <cstdint>

// the Session settings panel, which the pause menu opens: everything a
// player changes while playing, in sections that show only where they apply
// (session_rows.h): the run options always, the practice tools in
// Practice mode, the recorded partner in a coop chamber, coop in coop. It is
// Settings' own row model shown as a game page's client rows are: the
// "session" page of the layout (settings_layout.h), whose rows keep their
// binds, conditions, menus and Run mode behaviour. The panel only owns its
// screen, its keys and where the player is. Everything on the game thread.
namespace p2sr::settings {
	class SessionPanel {
	public:
		static constexpr const char* screen_id  = SettingsScreen::session_screen_id;
		static constexpr const char* model_name = "session";
		static constexpr const char* document   = "screens/session/session.rml";

		struct sources_t {
			Ui*             m_ui;
			Events*         m_events;    // may be null: it never closes by itself
			SettingsScreen* m_settings;  // its models show the rows
			void*           m_context;

			// open the trigger editor (Client::open_trigger_editor), which
			// says itself why it can't; null: no button.
			bool ( *m_edit_triggers )( void* context ){ };

			// the same for the viewsnap route editor (Client::open_viewsnap_editor),
			// on the Practice tools heading; null: no button.
			bool ( *m_edit_viewsnaps )( void* context ){ };

			// the pause menu is still up under the panel; null: always. The
			// panel closes with it when the game resumes.
			bool ( *m_active )( void* context ){ };

			// the run mode, and the switch to Practice, which switches at once
			// and never asks; null: Practice, no note on the panel. Run
			// mode hides the practice sections and says where they are.
			bool ( *m_run_mode )( void* context ){ };
			void ( *m_practice )( void* context ){ };

			// where the player is past the mode (coop, a coop chamber,
			// hosting online coop): m_practice is left as the mode says.
			// null: none of them.
			void ( *m_where )( void* context, session_where_t& where ){ };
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

		// a click outside the panel, on the pause menu beside it,
		// after that click acted there: the panel closes as Escape closes
		// it. Not the click that opened it, which comes in the same frame.
		void clicked_outside( ) {
			if( !m_fresh )
				close( );
		}

		// Switch to Practice, the button under Run in Run mode: the
		// mode changes at once and the panel stays open, laid out again in
		// place: the Run section stays and the practice sections fade in.
		void switch_to_practice( );

		// once a frame while open, before anything changes where: rows a
		// change of where brought, which waited unseen for a frame, fade
		// in. The panel's own frame listener calls it.
		void settle( );

		// a key on the panel (ui_key): the arrows and Home and End move
		// between rows, the rest act on the focused row as in Settings (Left
		// and Right change, Enter switches, Delete resets, Shift+Enter opens
		// the row's menu); Escape closes the bar over the top, then the panel.
		void key( std::int32_t key, bool shift = false );

	private:
		bool edit_triggers( );
		bool edit_viewsnaps( );

		// the sections follow where the player is, while open.
		void            on_frame( const frame_event_t& event );
		void            refresh_where( );
		session_where_t where_now( ) const;
		std::size_t     first_practice_row( ) const;

		sources_t       m_sources{ };
		ui_model_t      m_model{ invalid_model };
		session_where_t m_where{ };
		bool            m_run_locked{ };  // bound: Run mode, where the practice sections are hidden
		bool            m_open{ };
		bool            m_fresh{ };  // opened since the last frame
	};
}
