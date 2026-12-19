#pragma once

#include "attempts/attempts.h"
#include "cm/chamber_panel.h"
#include "cm/cm_model.h"
#include "config.h"
#include "coop/host_swap.h"
#include "coop_lobby/invite_card.h"
#include "events.h"
#include "feature_table.h"
#include "game_state.h"
#include "restart/restart.h"
#include "ui.h"
#include "screen_shared.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

// the pause menu (task 3.14): Esc in a level opens it instead of the game's
// own (frontend/pause_takeover.h), over the paused game. Resume, Restart
// (the chamber, or out of challenge mode the whole fullgame or chapter run,
// as the restart key does), Select chamber (#425; the CM browser's chamber panel sits beside
// its list, #491; a session started from Practice goes back there, #988),
// the Run/Practice switch with the run badge, Swap host in coop (#431, coop/host_swap.h), Settings, HUD layout,
// Session settings (#1079; it holds the trigger editor), Exit to menu and Quit to desktop. While a run's timer
// goes, Restart, Exit, Quit and the switch to Practice ask for a second
// press first (#877); the switch only while Confirm mode switches is on
// (#1219), the others always, since they end the run. The game pauses and unpauses the stock way: the
// GameUI paused it before the menu opened, and Resume is the engine's
// gameui_hide. What it does to the game goes through pause_actions_t, which
// the client provides. While it is closed no frame reaches it. Everything on
// the game thread.
namespace p2sr::pause {
	// the menu's entries. the menu shows Select chamber after Restart, the
	// host swap after it, Session settings and HUD layout after Settings, and
	// the arrows follow that order.
	enum class entry_t : std::int32_t {
		resume,
		restart,
		settings,
		exit_to_menu,
		quit,
		hud_layout,
		select_chamber,
		swap_host,         // press Swap host: ask, agree or withdraw (#783)
		session_settings,  // the Session settings panel (#1079): the in-play tools, and the trigger editor
		retry_meeting,     // Retry from meeting point (#1428): a recorded partner plays in Practice mode
		count
	};

	// what Select chamber can do in the session the player is in (#425).
	// it never starts a new session: in coop the host's changelevel takes
	// both players to the chamber, so a partner never needs inviting again.
	enum class chamber_select_t : std::uint8_t {
		single_player,  // a single player chamber, in the current mode
		coop_host,      // a coop chamber, both players load it in this session
		coop_guest,     // the host picks the chamber: the entry is off
		demo,           // a demo plays: the entry is off
	};

	chamber_select_t chamber_select( const game_state_t& state ) noexcept;

	// the chamber (a challenge mode map) suits the session: coop chambers in
	// coop, single player ones in single player, none for a guest or a demo.
	bool chamber_fits( chamber_select_t select, const char* map ) noexcept;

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
		// load the chamber in this session and the current mode (challenge
		// mode or not); in coop the host's changelevel, which keeps the partner.
		bool ( *m_load_chamber )( void* context, const char* map );
		// what Restart would do (restart/restart.h); null: a chamber restart
		// in challenge mode only.
		restart::reset_plan_t ( *m_restart_plan )( void* context );
		// the coop host swap (#431): its entry as it stands, and pressing
		// it (HostSwap::act). null: no entry.
		void ( *m_swap_view )( void* context, coop::swap_view_t& view );
		bool ( *m_swap )( void* context );
		// a run's timer is going in Run mode: leaving the run asks first
		// (#877). null: never.
		bool ( *m_run_going )( void* context ){ };
		// open the Session settings panel over the menu (settings/session_panel.h);
		// null: the entry says it isn't available.
		bool ( *m_session_settings )( void* context ){ };
		// any click on the menu, after the clicked entry acted (#1212): the
		// Session settings panel beside it closes. null: nothing.
		void ( *m_clicked )( void* context ){ };
		// the session started from the Practice screen (#988): Select
		// chamber goes back to it (m_back_to_practice, which leaves the map)
		// in place of this list. null or false: the list.
		bool ( *m_practice_session )( void* context ){ };
		bool ( *m_back_to_practice )( void* context ){ };
		// a recorded partner plays (#1428): in Practice mode Retry from
		// meeting point shows after Restart, and goes back to where both
		// robots last met (m_retry_meeting, after resuming). null: never.
		bool ( *m_partner_session )( void* context ){ };
		bool ( *m_retry_meeting )( void* context ){ };
	};

	// the header: where the player is, and whether Restart and Select
	// chamber can act.
	struct pause_view_t {
		char             m_map[ 64 ];           // the map's display name
		char             m_detail[ 48 ];        // "Challenge mode", "Coop", "Single player", "Demo"
		bool             m_can_restart;         // the restart key's path can act (restart/restart.h)
		bool             m_restart_run;         // it restarts the whole run: "Restart run"
		char             m_restart_note[ 64 ];  // its subtitle: what it does, or why it can't
		chamber_select_t m_select;
		bool             m_can_select;         // Select chamber can act
		char             m_select_note[ 64 ];  // its subtitle: what it does, or why it can't
	};

	void build_view( const game_state_t& state, pause_view_t& view );

	// Restart by the restart key's plan: "Restart run" for a fullgame or
	// chapter run, and why it can't act when it can't. never in a demo.
	void apply_restart_plan( const game_state_t& state, const restart::reset_plan_t& plan, pause_view_t& view );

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
			const Store*        m_store;  // the chamber list's PBs; null: no Select chamber
			// the chamber panel's (cm/chamber_panel.h): the CM browser's
			// actions, of which the panel uses its own; the config for
			// Compare against and the session's attempts. any may be null.
			Config*                       m_config;
			const attempts::SessionStats* m_attempts;
			cm::cm_actions_t              m_chamber_actions;
			// a friend's coop invite, with Accept (#816); null: none shows.
			coop_lobby::InviteCard* m_invite_card{ };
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

		// the run badge next to the switch: its text and level.
		void set_badge( const run_mode::badge_t& badge );

		// keyboard: Up/Down move through the entries, Enter activates, Escape
		// resumes (or drops a question), Tab switches the mode, C opens the
		// pre-run check, F1 opens the settings. in the
		// chamber list Up/Down pick a chamber, Left/Right the chapter, Enter
		// loads it, the panel takes its keys as in the CM browser (1 and 2, B,
		// G, C, Tab and, with the focus in it, the arrows, Enter and Escape;
		// #893), and Escape otherwise goes back to the entries.
		void key( std::int32_t key, bool shift = false );
		void activate( entry_t entry );
		// a click anywhere on the menu, heard on its body after the clicked
		// element's own event (#1212): tells m_clicked.
		void clicked( );

		// the chamber list (Select chamber): the session's chapters, their
		// chambers as the CM browser builds its rows (cm_model.h), and the
		// picked one's panel, the CM browser's (cm/chamber_panel.h).
		// show_chapter takes an index into cm_chapters, pick_chamber one into
		// cm_maps; load_chamber closes the menu and loads the picked one. the
		// list stays in place while the closing menu fades out.
		bool picking( ) const noexcept {
			return m_open && m_picking;
		}

		bool show_chapter( std::int32_t chapter );
		bool pick_chamber( std::int32_t index );
		void load_chamber( );

		std::int32_t chapter( ) const noexcept {
			return m_chapter;
		}

		std::int32_t picked( ) const noexcept {
			return m_picked;
		}

		std::size_t chamber_count( ) const noexcept {
			return m_row_count;
		}

		cm::ChamberPanel& panel( ) noexcept {
			return m_panel;
		}

		std::size_t chapter_tab_count( ) const noexcept {
			return m_tab_count;
		}

		entry_t focus( ) const noexcept {
			return static_cast< entry_t >( m_focus );
		}

		const pause_view_t& view( ) const noexcept {
			return m_view;
		}

		// Select chamber goes back to the Practice screen the session
		// started from (#988).
		bool to_practice( ) const noexcept {
			return m_to_practice;
		}

		run_mode_t mode( ) const noexcept {
			return m_mode == 0 ? run_mode_t::run : run_mode_t::practice;
		}

		// the entry that asks "Leave the run?" and acts on its next press;
		// entry_t::count for none.
		entry_t confirming( ) const noexcept {
			return m_confirm < 0 ? entry_t::count : static_cast< entry_t >( m_confirm );
		}

		// the switch to Practice asks the same, and switches on the next Tab
		// or click.
		bool confirming_switch( ) const noexcept {
			return m_confirm_switch;
		}

		// Settings > General > Interface (#1219): leaving a going run for
		// Practice asks first. On by default; added on install.
		static constexpr const char* confirm_setting{ "confirm_mode_switch" };

		// Run or Practice, from Tab or the switch; leaving a going run for
		// Practice asks first while confirm_setting is on. ask false switches
		// at once whatever it says (Session settings' Switch to Practice).
		void switch_mode( run_mode_t mode, bool ask = true );

	private:
		void publish( );
		void set_focus( std::int32_t focus );
		void move_focus( std::int32_t step );
		void notice( const char* text );
		void open_picker( );
		void close_picker( );
		void step_chamber( std::int32_t step );
		void step_chapter( std::int32_t step );
		// Retry from meeting point shows: Practice mode with a partner.
		void read_retry( );
		// reads the swap's entry; true when it changed.
		bool read_swap( );
		// the entry leaves a going run: its first press asks; true when it
		// asked now, so the entry waits.
		bool ask_first( entry_t entry );
		// drops a question; true when one was up.
		bool drop_question( );

		static void on_mode_changed( void* context, const mode_changed_event_t& event );
		static void on_frame( void* context, const frame_event_t& event );

		std::atomic_bool m_enabled{ true };

		sources_t    m_sources{ };
		setting_id_t m_confirm_setting{ invalid_setting };
		ui_model_t   m_model{ invalid_model };
		bool         m_open{ };
		bool         m_installed{ };

		// bound values.
		pause_view_t      m_view{ };
		coop::swap_view_t m_swap{ };
		std::int32_t      m_focus{ };
		std::int32_t      m_mode{ };
		std::int32_t      m_confirm{ -1 };      // bound: the entry asking "Leave the run?"; -1 none
		bool              m_to_practice{ };     // Select chamber goes back to the Practice screen (#988)
		bool              m_confirm_switch{ };  // bound: the switch to Practice asks
		bool              m_retry_shown{ };     // bound: Retry from meeting point shows
		screen_badge_t    m_badge;

		// the chamber list's bound values.
		bool                                               m_picking{ };
		std::int32_t                                       m_chapter{ };
		std::int32_t                                       m_picked{ -1 };
		char                                               m_chapter_title[ 64 ]{ };
		std::array< cm::chapter_tab_t, cm::chapter_count > m_tabs{ };
		std::size_t                                        m_tab_count{ };
		std::array< cm::chamber_row_t, cm::max_rows >      m_rows{ };
		std::size_t                                        m_row_count{ };
		std::uint32_t                                      m_built_board_revision{ };  // the boards' answer the rows were built with
		cm::ChamberPanel                                   m_panel;                    // the picked chamber's
	};
}
