#pragma once

#include "chamber_backdrop.h"
#include "events.h"
#include "feature_table.h"
#include "game_state.h"
#include "ui.h"
#include "screen_shared.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

// the pause menu (task 3.14): Esc in a level opens it instead of the game's
// own (frontend/pause_takeover.h), over the paused game. Resume, Restart
// chamber, the Run/Practice switch with the run badge, Settings, Exit to
// menu and Quit to desktop. The game pauses and unpauses the stock way: the
// GameUI paused it before the menu opened, and Resume is the engine's
// gameui_hide. What it does to the game goes through pause_actions_t, which
// the client provides. While it is closed no frame reaches it. Everything on
// the game thread.
namespace p2sr::pause {
	// the menu's entries. the menu shows HUD layout after Settings, and
	// the arrows follow that order.
	enum class entry_t : std::int32_t {
		resume,
		restart,
		settings,
		exit_to_menu,
		quit,
		hud_layout,
		count
	};

	// what the screen asks of the client. any may be null.
	struct pause_actions_t {
		bool ( *m_resume )( void* context );    // hide the game's UI, which unpauses
		bool ( *m_restart )( void* context );   // the restart key's path, after resuming
		bool ( *m_settings )( void* context );  // open the settings screen over the menu
		bool ( *m_exit )( void* context );      // leave the map for the client's main menu
		void ( *m_quit )( void* context );
		void ( *m_set_mode )( void* context, run_mode_t mode );
		bool ( *m_paused )( void* context );  // the game's UI is still up; null: always
		void* m_context;
		bool ( *m_hud_layout )( void* context );  // open the HUD layout editor in place of the menu
	};

	// the header: where the player is, and whether Restart can act.
	struct pause_view_t {
		char m_map[ 64 ];     // the map's display name
		char m_detail[ 48 ];  // "Challenge mode", "Coop", "Single player", "Demo"
		bool m_can_restart;   // challenge mode, and not a coop guest (restart/restart.h)
	};

	void build_view( const game_state_t& state, pause_view_t& view );

	class PauseScreen {
	public:
		static constexpr const char* screen_id  = "pause";
		static constexpr const char* model_name = "pause";
		static constexpr const char* document   = "screens/pause/pause.rml";

		struct sources_t {
			Ui*                 m_ui;
			Events*             m_events;  // may be null: it never closes by itself
			const game_state_t* m_state;   // may be null: an empty header, no Restart
			pause_actions_t     m_actions;
		};

		PauseScreen( ) = default;
		~PauseScreen( );
		PauseScreen( const PauseScreen& )            = delete;
		PauseScreen& operator=( const PauseScreen& ) = delete;

		bool install( const sources_t& sources );
		void remove( );

		// off: it doesn't open, and closes at its next frame if it is up.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		// false when it is off, not installed, or the UI can't show it; the
		// stock pause menu opens then.
		bool open( );
		void close( );
		bool showing( ) const noexcept {
			return m_open;
		}

		// the tag next to the switch: the run badge's text and whether it says legal.
		void set_badge( const char* text, bool legal );

		// keyboard: Up/Down move through the entries, Enter activates, Escape
		// resumes, Tab switches the mode, F1 opens the settings.
		void key( std::int32_t key );
		void activate( entry_t entry );

		entry_t focus( ) const noexcept {
			return static_cast< entry_t >( m_focus );
		}

		const pause_view_t& view( ) const noexcept {
			return m_view;
		}

		run_mode_t mode( ) const noexcept {
			return m_mode == 0 ? run_mode_t::run : run_mode_t::practice;
		}

	private:
		void publish( );
		void set_focus( std::int32_t focus );
		void move_focus( std::int32_t step );
		void notice( const char* text );

		static void on_mode_changed( void* context, const mode_changed_event_t& event );
		static void on_frame( void* context, const frame_event_t& event );

		std::atomic_bool m_enabled{ true };

		sources_t  m_sources{ };
		ui_model_t m_model{ invalid_model };
		bool       m_open{ };
		bool       m_installed{ };

		// bound values.
		pause_view_t    m_view{ };
		std::int32_t    m_focus{ };
		std::int32_t    m_mode{ };
		screen_badge_t  m_badge;
		ChamberBackdrop m_backdrop;  // the paused chamber's picture
	};
}
