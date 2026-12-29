#pragma once

#include "component.h"
#include "events.h"
#include "settings_screen.h"
#include "ui.h"

#include <cstddef>
#include <cstdint>

// the Session settings panel, which the pause menu opens: what a player changes while playing (session_rows.h). it
// is Settings' own row model showing the layout's "session" page, so the rows behave as they do there; the panel
// only owns its screen, its keys, the line under the rows and where the player is. game thread.
namespace p2sr::settings {
	class SessionPanel : public SelfAdding< SessionPanel, Component > {
	public:
		static constexpr const char* screen_id  = SettingsScreen::session_screen_id;
		static constexpr const char* model_name = "session";
		static constexpr const char* document   = "screens/session/session.rml";

		// a row's sentence stands on one line, which has room for this many characters at 1280x720. a longer one is
		// cut.
		static constexpr std::size_t max_sentence{ 90 };

		struct sources_t {
			Ui*             m_ui;
			Events*         m_events;    // may be null: it never closes by itself
			SettingsScreen* m_settings;  // its models show the rows
			void*           m_context;

			// open the trigger editor (TriggerTools::open_in_level) and the viewsnap route editor
			// (ViewsnapsPanel::open_in_level), which say themselves why they can't: the Editors row's buttons. null:
			// no such row.
			bool ( *m_edit_triggers )( void* context ){ };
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

		SessionPanel( );
		~SessionPanel( ) override;

		void install( ) override;
		void remove( ) override;

		bool install( const sources_t& sources );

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

		// Switch to Practice, the button over the rows in Run mode: the mode changes at once and the panel stays open,
		// laid out again in place: the practice sections fade in at its top, with the rows they push down.
		void switch_to_practice( );

		// once a frame while open, before anything changes where: rows a
		// change of where brought, which waited unseen for a frame, fade
		// in. The panel's own frame listener calls it.
		void settle( );

		// a key on the panel (ui_key): the arrows and Home and End move between rows, the rest act on the focused row
		// as in Settings (Left and Right change, Enter switches, Delete resets, Shift+Enter opens the row's menu);
		// Escape closes the bar over the top, then the panel.
		void key( std::int32_t key, bool shift = false );

		// the line under the rows: what a row does, the one the keys or the pointer went to last. "" for a row without
		// a sentence and for no row.
		const char* sentence( ) const noexcept {
			return m_sentence_shown ? m_sentence : "";
		}

	private:
		void open_editor( std::int32_t which );
		void describe( setting_id_t row );

		// the sections follow where the player is, while open.
		void            on_frame( const frame_event_t& event );
		void            refresh_where( );
		session_where_t where_now( ) const;

		// what it asks of the client (session_panel_client.cpp).
		void read_where( session_where_t& where ) const;
		bool switch_mode( );  // to Practice at once, without asking; always true

		sources_t       m_sources{ };
		ui_model_t      m_model{ invalid_model };
		session_where_t m_where{ };
		bool            m_run_locked{ };  // bound: Run mode, where the practice sections are hidden
		bool            m_open{ };
		bool            m_fresh{ };  // opened since the last frame

		// bound: the line under the rows. its last sentence stays while it fades out.
		char m_sentence[ max_sentence + 1 ]{ };
		bool m_sentence_shown{ };
	};
}
