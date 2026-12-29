#pragma once

#include "run/attempts.h"
#include "challenge_mode/chamber_panel.h"
#include "challenge_mode/cm_model.h"
#include "config.h"
#include "coop/host_swap.h"
#include "coop/invite_card.h"
#include "coop/progress_reset.h"
#include "events.h"
#include "feature.h"
#include "game_state.h"
#include "run/restart.h"
#include "ui.h"
#include "ui_bind.h"
#include "workshop/map_names.h"
#include "screen_shared.h"

#include <array>
#include <cstddef>
#include <cstdint>

// the pause menu: Esc in a level opens it instead of the game's own (frontend/pause_takeover.h). the game pauses and
// unpauses the stock way, so Resume is the engine's gameui_hide. what else the menu does to the game goes through
// pause_actions_t. while it is closed no frame reaches it.
namespace p2sr::pause {
	// the menu's entries. It shows them in an order of its own, which the arrows follow (shown, in the
	// .cpp).
	enum class entry_t : std::int32_t {
		resume,
		restart,
		settings,
		exit_to_menu,
		quit,
		hud_layout,
		select_chamber,
		swap_host,         // press Swap host: ask, agree or withdraw
		session_settings,  // the Session settings panel: the in-play tools, and the trigger editor
		go_to_hub,         // both players to the coop hub, as the game's own entry does
		count
	};

	// what Select chamber can do in the session the player is in.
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

	// where Select chamber picks the next map.
	enum class picker_t : std::uint8_t {
		list,      // the menu's own list
		workshop,  // the Workshop page, for the maps that aren't in the list
		practice,  // the Practice screen, which has a recorded partner's options
	};

	// partner: the session has a recorded one, chosen chamber by chamber.
	picker_t picker_for( const game_state_t& state, bool partner ) noexcept;

	// Go to hub shows here, on the maps where the game's own pause menu has it: in coop, but not in a workshop map
	// or in the hub. in challenge mode the game has it too, the client doesn't.
	bool hub_offered( const game_state_t& state ) noexcept;

	// it can act. in the Calibration Course only a player who has finished a map gets to the hub this way.
	bool hub_open( const game_state_t& state, coop_lobby::coop_progress_t progress ) noexcept;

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

		// what Restart would do (run/restart.h); null: a chamber restart
		// in challenge mode only.
		restart::reset_plan_t ( *m_restart_plan )( void* context );

		// the Restart key wouldn't load the level (run/instant_restart.h); null: it always does.
		bool ( *m_instant )( void* context );

		// the coop host swap: its entry as it stands, and pressing
		// it (HostSwap::act). null: no entry.
		void ( *m_swap_view )( void* context, coop::swap_view_t& view );
		bool ( *m_swap )( void* context );

		// Go to hub, and this player's coop progress, which it asks for in the
		// Calibration Course. null: not known.
		bool ( *m_go_to_hub )( void* context ){ };
		coop_lobby::coop_progress_t ( *m_progress )( void* context ){ };

		// a run's timer is going in Run mode: Restart, Exit, Quit and the
		// switch to Practice ask first. null: never.
		bool ( *m_run_going )( void* context ){ };

		// open the Session settings panel over the menu (settings/session_panel.h);
		// null: the entry says it isn't available.
		bool ( *m_session_settings )( void* context ){ };

		// any click on the menu, after the clicked entry acted: the
		// Session settings panel beside it closes. null: nothing.
		void ( *m_clicked )( void* context ){ };

		// the screen the session's next map is picked on, such as "Workshop page": Select chamber opens it over the
		// menu (m_open_picker) in place of this list. null: the list.
		const char* ( *m_picker )(void* context){ };
		bool ( *m_open_picker )( void* context ){ };

		// the Session settings panel stands over the menu's right side: what would be cut off at its edge
		// makes room. null: never.
		bool ( *m_panel_showing )( void* context ){ };

		workshop::map_names_t m_names{ };
	};

	// the header: where the player is, and whether Restart, Select
	// chamber and Go to hub can act.
	struct pause_view_t {
		char             m_map[ workshop::max_shown_name ];  // the map's display name
		char             m_detail[ 48 ];                     // "Challenge mode", "Coop", "Single player", "Demo"
		bool             m_can_restart;                      // the restart key's path can act (run/restart.h)
		bool             m_restart_run;                      // it restarts the whole run: "Restart run"
		char             m_restart_note[ 64 ];               // for the bottom line: what it does, or why it can't
		chamber_select_t m_select;
		bool             m_can_select;         // Select chamber can act
		char             m_select_note[ 64 ];  // for the bottom line: what it does, or why it can't
		bool             m_hub_shown;          // Go to hub shows (hub_offered)
		bool             m_hub_open;           // and can act (hub_open)
	};

	void build_view( const game_state_t& state, pause_view_t& view );

	// Restart by the restart key's plan: "Restart run" for a fullgame or
	// chapter run, and why it can't act when it can't. never in a demo.
	// instant: the Restart key wouldn't load the level, which this entry does.
	void apply_restart_plan( const game_state_t& state, const restart::reset_plan_t& plan, pause_view_t& view,
	                         bool instant = false );

	class PauseScreen : public Feature< PauseScreen > {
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

			// the chamber panel's (challenge_mode/chamber_panel.h): the CM browser's
			// actions, of which the panel uses its own; the config for
			// Race against and the session's attempts. any may be null.
			Config*                       m_config;
			const attempts::SessionStats* m_attempts;
			cm::cm_actions_t              m_chamber_actions;

			// a friend's coop invite, with Accept; null: none shows.
			coop_lobby::InviteCard* m_invite_card{ };
		};

		PauseScreen( );
		~PauseScreen( ) override;

		void install( ) override;
		void first_frame( ) override;
		void remove( ) override;

		bool install( const sources_t& sources );

		// false when it is off, not installed, or the UI can't show it; the
		// stock pause menu opens then. off, it closes at its next frame if it is up.
		bool open( );
		void close( );
		bool showing( ) const noexcept {
			return m_open;
		}

		// the run badge next to the switch: its text and level.
		void set_badge( const run_mode::badge_t& badge );

		// keyboard: Up/Down move through the entries, Enter activates, Escape resumes (or drops a question), Tab
		// switches the mode, C opens the pre-run check, F1 the settings. the chamber list takes its keys first: Up/Down
		// pick a chamber, Left/Right the chapter, Enter loads it and Escape goes back to the entries.
		void key( std::int32_t key, bool shift = false );

		// presses an entry. a greyed one, which can't act, only says why.
		void activate( entry_t entry );

		// a click anywhere on the menu, heard on its body after the clicked
		// element's own event: tells m_clicked.
		void clicked( );

		// the chamber list (Select chamber): the session's chapters, their chambers as the CM browser builds
		// its rows (cm_model.h), and the picked one's panel (challenge_mode/chamber_panel.h). It stays in
		// place while the closing menu fades out.
		bool picking( ) const noexcept {
			return m_open && m_picking;
		}

		bool show_chapter( std::int32_t chapter );  // an index into cm_chapters
		bool pick_chamber( std::int32_t index );    // an index into cm_maps
		void load_chamber( );                       // closes the menu and loads the picked one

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

		// what the entry with the focus does, or why it can't act.
		const char* bottom_line( ) const noexcept {
			return m_bottom_line;
		}

		// the header's right side and the footer's keys make room for the Session settings panel.
		bool beside_panel( ) const noexcept {
			return m_beside_panel;
		}

		// Select chamber opens a screen of its own (picker_for).
		bool to_picker( ) const noexcept {
			return m_picker != nullptr;
		}

		run_mode_t mode( ) const noexcept {
			return m_mode == 0 ? run_mode_t::run : run_mode_t::practice;
		}

		// the entry that asks ("Leave the run?", or whether both go to the hub) and
		// acts on its next press; entry_t::count for none.
		entry_t confirming( ) const noexcept {
			return m_confirm < 0 ? entry_t::count : static_cast< entry_t >( m_confirm );
		}

		// the switch to Practice asks the same, and switches on the next Tab
		// or click.
		bool confirming_switch( ) const noexcept {
			return m_confirm_switch;
		}

		// Settings > General > Menus: leaving a going run for
		// Practice asks first. On by default; added on install.
		static constexpr const char* confirm_setting{ "confirm_mode_switch" };

		// Run or Practice, from Tab or the switch; leaving a going run for
		// Practice asks first while confirm_setting is on. ask false switches
		// at once whatever it says (Session settings' Switch to Practice).
		void switch_mode( run_mode_t mode, bool ask = true );

	private:
		// pause_chambers.cpp: the chamber picker.

		bool bind_model( );
		void bind_events( model_binder_t& bind );

		void publish( );
		void read_session( );
		void set_focus( std::int32_t focus );
		void move_focus( std::int32_t step );
		void notice( const char* text );

		// what the buttons and keys send.
		void entry_pressed( std::int32_t entry );
		void mode_pressed( std::int32_t mode );
		void entry_key( std::int32_t key );
		void picker_key( std::int32_t key );

		// Swap host and Go to hub only show where they mean something.
		bool shows( entry_t entry ) const noexcept;

		// an entry that can't act is greyed, and its note says why.
		bool        can_act( entry_t entry ) const noexcept;
		const char* entry_note( entry_t entry ) const noexcept;

		// the entries with more to do than one call.
		void restart( );
		void select_chamber( );
		void press_swap( );

		void open_picker( );
		void close_picker( );
		void step_chamber( std::int32_t step );
		void step_chapter( std::int32_t step );

		// reads the swap's entry; true when it changed.
		bool read_swap( );

		// reads whether the Session settings panel shows; true when that changed.
		bool read_panel( );

		// the entry leaves a going run, or takes both players to the hub: its first
		// press asks; true when it asked now, so the entry waits.
		bool ask_first( entry_t entry );

		// drops a question; true when one was up.
		bool drop_question( );

		void mode_changed( const mode_changed_event_t& event );
		void frame( const frame_event_t& event );

		// -- what it does with the client (pause_screen_client.cpp) --

		sources_t       client_sources( ) const;
		pause_actions_t client_actions( ) const;

		// what the entries do.
		bool restart_level( );
		bool leaves_run( ) const;
		bool load_in_session( const char* map );
		bool load_picked( const char* map, const char* );
		bool go_to_hub( );

		// the screen of its own that some sessions pick their next map on.
		picker_t    session_picker( ) const;
		const char* picker_name( ) const;
		bool        open_picker_screen( );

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
		std::int32_t      m_confirm{ -1 };      // bound: the entry that asks; -1 none
		const char*       m_picker{ };          // the screen Select chamber opens; null: its own list
		bool              m_confirm_switch{ };  // bound: the switch to Practice asks
		bool              m_beside_panel{ };    // bound: the Session settings panel shows
		screen_badge_t    m_badge;

		// bound: the focused entry's note, or the question.
		char m_bottom_line[ sizeof( coop::swap_view_t::m_note ) ]{ };

		// the chamber list's bound values.
		bool                                               m_picking{ };
		std::int32_t                                       m_chapter{ };
		std::int32_t                                       m_picked{ -1 };
		char                                               m_chapter_title[ 64 ]{ };
		std::array< cm::chapter_tab_t, cm::chapter_count > m_tabs{ };
		std::size_t                                        m_tab_count{ };
		std::array< cm::chamber_row_t, cm::max_rows >      m_rows{ };
		std::size_t                                        m_row_count{ };

		std::uint32_t    m_built_board_revision{ };  // the boards' answer the rows were built with
		cm::ChamberPanel m_panel;                    // the picked chamber's
	};
}
