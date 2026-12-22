#pragma once

#include "run/attempt_stats.h"
#include "run/attempts.h"
#include "render/avatar_cache.h"
#include "boards/board_panel.h"
#include "cm_model.h"
#include "config.h"
#include "elements/dropdown.h"
#include "feature_table.h"
#include "store.h"
#include "ui.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

// the chamber panel beside a chamber list: the challenge mode browser's
// sidebar, which the pause menu's Select chamber shows too (#491). For the
// chamber a screen highlights it shows its PB and where it comes from, the
// boards' numbers, two tabs (the runs: the last finished attempts, the
// attempt stats (#614) and the PB history on one page; and the chamber's board with Watch, Video and
// Compare on its rows, and Practice with this partner for each player of a
// coop run, #1100), and
// under them the run settings, always in view (#876): Compare against (one
// click for vs PB or vs WR, the dropdown for the rest) and three feature
// toggles. The keyboard reaches all of it (key): Tab walks a focus through
// the board's rows and the run settings. Its markup is the
// p2sr-chamber-panel template (ui/screens/challenge_mode/chamber_panel.rml),
// bound into the screen's own data model next to the screen's values. The
// screen keeps its list and its buttons; the panel is built only when the
// screen picks a chamber or the boards answer. Everything on the game thread.
namespace p2sr::cm {
	// whether practice can start with a coop board run's player as the
	// recorded partner (#1100): the client knows which robot they played,
	// waits for a download of their demo to say, or can't tell.
	enum class partner_ready_t : std::int32_t {
		ready,
		waiting,
		failed,
	};

	// what the challenge mode browser and its panel ask of the client. any
	// may be null. the pause menu hands the panel the same actions and uses
	// only the panel's.
	struct cm_actions_t {
		// start the chamber in challenge mode, as the menu's Continue does.
		bool ( *m_play )( void* context, const char* map );
		// switch to practice mode, then start it the same way.
		bool ( *m_practice )( void* context, const char* map );
		// a coop session with a partner runs (coop_partner_ready); null never.
		// without one, Play and Practice on a coop chamber open the coop
		// lobby instead (m_coop_lobby), never single player (#168).
		bool ( *m_partner )( void* context );
		// play the chamber's PB demo; null hides the button.
		bool ( *m_watch )( void* context, const char* map );
		// WR and rank from the boards; null shows "—".
		bool ( *m_board )( void* context, const char* map, board_entry_t& entry );
		// a feature row's value and whether it installed; null shows the
		// toggles off.
		int ( *m_feature )( void* context, feature_t which, bool& available );
		// set a row (Client::set_feature); false when it can't be.
		bool ( *m_set_feature )( void* context, feature_t which, int value );
		// the chamber's board panel (boards::Boards::panel): its places from
		// panel.m_first on, which it keeps (clamped); null hides the Board tab.
		void ( *m_board_panel )( void* context, const char* map, boards::board_panel_t& panel );
		// Watch and Watch video on a place of that board (a row's m_entry),
		// and stopping a download; false when it can't.
		bool ( *m_watch_run )( void* context, const char* map, std::int32_t row, std::int32_t runner );
		bool ( *m_watch_video )( void* context, const char* map, std::int32_t row, std::int32_t runner );
		void ( *m_cancel_download )( void* context );
		// Compare against this run on a place of that board (#304): the
		// timer's splits compare against that run from now on; false when
		// it can't. null hides the button.
		bool ( *m_compare_run )( void* context, const char* map, std::int32_t row );
		// bumped when the boards' answers changed, so the table and panel
		// are built again; null never rebuilds for the boards.
		std::uint32_t ( *m_board_revision )( void* context );
		// the player's board PBs of a chamber, newest first, for the PB
		// history (boards::Boards::history); null lists the local ones only.
		std::size_t ( *m_board_history )( void* context, const char* map, pb_record_t* records, std::size_t capacity );
		// a coop chamber without a partner: open the coop lobby (#143) on it
		// to invite one, after switching to practice mode for practice.
		// false or null: the browser only says a partner is needed.
		bool ( *m_coop_lobby )( void* context, const char* map, bool practice );
		// a chamber's first board answer is still out (Boards::pending), and
		// keeping later ones back while the browser lists times
		// (Boards::hold, #643); null never waits.
		bool ( *m_board_pending )( void* context, const char* map, bool changes );
		void ( *m_board_hold )( void* context, bool hold );
		void* m_context;
		// Practice with this partner on a coop place of the board (#857), for
		// the player whose demo it is (#1100): m_partner_ready says whether
		// the client knows which robot they played (asking may start a
		// download of the demo, and the board's revision moves when it
		// ends); once ready, m_practice_partner makes their run the
		// chamber's chosen one and starts the chamber with them as the
		// recorded partner and the player as the other robot; false when it
		// can't. null, or m_partner_offered false, hides the buttons.
		partner_ready_t ( *m_partner_ready )( void* context, const char* map, std::int64_t demo ){ };
		bool ( *m_practice_partner )( void* context, const char* map, std::int64_t demo ){ };
		bool ( *m_partner_offered )( void* context ){ };
		// the player's Steam friends (MatchLobby::friend_ids), for a badge on
		// their pictures in the board's rows; null shows no badges.
		bool ( *m_friend_ids )( void* context, std::vector< std::uint64_t >& ids ){ };
		// a runner's Steam picture (MatchLobby::avatar), for the board's
		// rows (#1091); null leaves the neutral squares.
		avatar_status_t ( *m_avatar )( void* context, std::uint64_t id, avatar_t& out ){ };
		// Play switches to Run mode first, whatever the mode was (#1485),
		// through the client's mode switch; null keeps the mode.
		void ( *m_run_mode )( void* context ){ };
	};

	// the panel's toggles, in the order the template shows them.
	enum class toggle_t : std::int32_t {
		pb_ghost,
		auto_restart,
		record_demo,
		count
	};

	// the panel's tabs, bound as one number (panel_tab) to spare the model's variables.
	enum class panel_tab_t : std::int32_t {
		runs,
		board,
	};

	// where the panel's keyboard focus is (#876), bound as panel_focus: none
	// (the screen's list has the keys), the run settings, or a board row,
	// board_row and up (board_row + the row's place on the board, which the
	// list scrolls into view).
	enum class panel_focus_t : std::int32_t {
		none = -1,
		compare,
		ghost,
		auto_restart,
		record_demo,
		board_row,
	};

	// the buttons of a board row the focus moves between, bound as
	// board_button; a row has those its run allows.
	enum class board_button_t : std::int32_t {
		compare,
		watch,             // the first runner's demo
		watch_partner,     // a coop run's second runner's demo
		video,             // the first runner's video
		video_partner,     // a coop run's second runner's video (#1100)
		practice,          // Practice with this partner: the first runner (#857)
		practice_partner,  // the same with the second runner (#1100)
		count
	};

	// the board list's row window (ui/elements/row_window.h), bound as panel_window.
	struct board_window_t {
		std::int32_t m_first;     // the first place bound
		std::int32_t m_total;     // the places on the board
		std::int32_t m_capacity;  // the places bound at once
		std::int32_t m_jump;      // the place the list last scrolled to
		std::int32_t m_serial;    // bumped to scroll there
		bool         m_nearest;   // just into view, not centred
		bool         m_has_pb;    // the player has a place: My PB
	};

	class ChamberPanel {
	public:
		// the config setting that remembers the open tab (on: the board), so
		// the panel opens on it again. state, not a choice: the '.' keeps it
		// off the Settings screen (#424).
		static constexpr const char* board_tab_setting = "cm.board_tab";

		struct sources_t {
			Ui*                           m_ui;
			const Store*                  m_store;     // may be null: an empty panel
			Config*                       m_config;    // may be null: no Compare against
			const attempts::SessionStats* m_attempts;  // may be null: no session line
			cm_actions_t                  m_actions;
		};

		ChamberPanel( )                                = default;
		ChamberPanel( const ChamberPanel& )            = delete;
		ChamberPanel& operator=( const ChamberPanel& ) = delete;

		// binds the panel's values and events into the screen's model; false
		// when the UI refused any of it. The model must outlive the binding.
		bool bind( const sources_t& sources, ui_model_t model );
		// forgets the sources and the chamber, as the screen's remove does.
		void unbind( );

		// shows the chamber (into cm_maps; -1 for none): its numbers, the
		// open tab's rows. the screen publishes.
		void select( std::int32_t index );
		// reads the toggles and the comparison again, as on opening.
		void read_settings( );
		// which session the attempts line shows; select( ) builds it again.
		void set_practice( bool practice ) noexcept {
			m_practice = practice;
		}

		// builds the panel again when the boards answered since; true when it did.
		bool update( );
		// seconds since the last frame, while the panel shows: asks Steam
		// for the board's pictures, a few a frame (AvatarCache), and shows
		// the ones that arrived, marking only the board's rows changed.
		void          tick( float seconds );
		std::uint32_t board_revision( ) const;

		// the boards' times as the chamber table reads them, so a screen
		// beside the panel (the pause menu's chamber list) shows the same
		// WR and gap columns as the CM browser (#1087).
		board_source_t board( ) const noexcept {
			return { m_sources.m_actions.m_board, m_sources.m_actions.m_context, m_sources.m_actions.m_board_history };
		}

		// the panel's keys (#876); true when the key was the panel's. 1 and 2
		// open the tabs, B switches between the runs and the board, G
		// toggles the ghost, C switches between vs PB and vs WR, and Tab
		// (Shift for back) walks the focus through the board's places and the
		// run settings and back out to the screen's list. While the panel
		// has the focus, Up and Down move it too, Left and Right change a
		// setting or pick a row's button, Enter and Space act and Escape
		// gives the focus back. Otherwise Escape stops a download.
		bool key( std::int32_t key, bool shift = false );
		// closes the dropdown, as the screen closes.
		void close( );

		void toggle( toggle_t which );

		// the tabs: the chamber's own runs (its last attempts, stats and PB
		// history on one page) or its board; false is the runs.
		void show_board( bool board );
		// a row's buttons, on a place of the board (a row's m_entry).
		bool watch_run( std::int32_t row, std::int32_t runner );
		bool watch_video( std::int32_t row, std::int32_t runner );
		bool compare_run( std::int32_t row );
		// starts practice with that runner as the recorded partner, at once
		// when the client knows which robot they played, else once a
		// download of their demo says (practice_waiting).
		bool practice_partner( std::int32_t row, std::int32_t runner );

		// the demo whose player practice starts with once the client knows
		// their robot; 0 for none.
		std::int64_t practice_waiting( ) const noexcept {
			return m_practice_demo;
		}

		// My PB and WR (#1097): the board's list scrolls to the player's
		// place or the top.
		void jump_board( bool wr );
		// the list scrolled: the row window binds the places from first on.
		void show_window( std::int32_t first );

		// picks the comparison's entry (in the setting's order), as the
		// dropdown does; false without the setting or for a bad index.
		bool choose_comparison( std::size_t index );
		// C: vs WR from vs PB, else vs PB.
		bool flip_comparison( );

		// the keyboard focus; none gives the keys back to the screen.
		panel_focus_t focus( ) const noexcept {
			return static_cast< panel_focus_t >( m_focus );
		}

		// the focused board row's button.
		board_button_t board_button( ) const noexcept {
			return static_cast< board_button_t >( m_board_button );
		}

		void set_focus( std::int32_t focus );

		std::int32_t selected( ) const noexcept {
			return m_index;
		}

		const detail_t& detail( ) const noexcept {
			return m_detail;
		}

		bool board_shown( ) const noexcept {
			return m_tab == static_cast< std::int32_t >( panel_tab_t::board );
		}

		const attempts::stats_view_t& stats( ) const noexcept {
			return m_stats.view( );
		}

		const boards::board_panel_t& board_panel( ) const noexcept {
			return m_panel;
		}

		bool toggle_value( toggle_t which ) const noexcept {
			return m_toggles[ static_cast< std::size_t >( which ) ];
		}

		// "Compare against": the timer's comparison setting as the dropdown
		// shows it; "" without the setting (no config, no timer).
		const char* comparison_text( ) const noexcept {
			return m_compare_count ? m_compare.m_value : "";
		}

		// the dropdown; its owner is the setting.
		Dropdown& dropdown( ) noexcept {
			return m_dropdown;
		}

	private:
		void build( );
		void build_board( );
		void fill_board( std::int32_t first );
		void show_window_values( ) noexcept;
		void jump_to( std::int32_t place, bool nearest );
		// the bound row of a place on the board; null outside the window.
		const boards::board_row_t* bound_row( std::int32_t place ) const noexcept;
		const boards::board_row_t* focused_row( );
		// the run settings that can change, the focus's stops after the
		// board's places. returns how many.
		std::size_t setting_stops( std::array< std::int32_t, 4 >& stops ) const;
		// steps the focus along its stops; past either end it leaves the
		// panel when leave, else stays.
		void move_focus( std::int32_t step, bool leave );
		// Left and Right on the focus; Enter and Space on it.
		void change_focus( std::int32_t direction );
		void act_on_focus( );
		// whether a board row has a button, and its next one in the row's
		// order from button (-1 before the first) by step; -1 when none.
		bool         has_button( const boards::board_row_t& row, board_button_t button ) const noexcept;
		std::int32_t next_button( const boards::board_row_t& row, std::int32_t button, std::int32_t step ) const noexcept;
		void         press( const boards::board_row_t& row, board_button_t button );
		bool         start_practice( std::int64_t demo );
		void         build_stats( );
		void         show_tab( panel_tab_t tab );
		void         read_toggles( );
		void         read_comparison( );
		void         publish( );
		void         publish_rows( );
		void         show_avatars( );
		void         read_friends( );
		void         mark_friends( );
		void         notice( const char* text );

		// the comparison setting's info and id; null without it.
		const setting_info_t* comparison_setting( setting_id_t& setting ) const;

		sources_t     m_sources{ };
		ui_model_t    m_model{ invalid_model };
		std::int32_t  m_index{ -1 };  // into cm_maps
		bool          m_practice{ };
		std::uint32_t m_built_board_revision{ };

		// bound values.
		detail_t                                                          m_detail{ };
		std::array< bool, static_cast< std::size_t >( toggle_t::count ) > m_toggles{ };
		std::array< bool, static_cast< std::size_t >( toggle_t::count ) > m_toggles_available{ };
		bool                                                              m_has_board{ };                    // the Board tab shows
		bool                                                              m_can_compare{ };                  // its rows have Compare
		bool                                                              m_can_practice{ };                 // its coop rows have Practice with this partner
		std::int32_t                                                      m_tab{ };                          // a panel_tab_t
		setting_id_t                                                      m_tab_setting{ invalid_setting };  // board_tab_setting
		std::int32_t                                                      m_focus{ -1 };                     // a panel_focus_t
		std::int32_t                                                      m_board_button{ };                 // a board_button_t, on a focused row
		bool                                                              m_board_coop{ };                   // the board's runs are coop: its robots' key shows
		std::int32_t                                                      m_waiting{ };                      // for the boards: 1 the PB history, 2 the numbers too
		attempts::StatsView                                               m_stats;                           // built only while its tab shows
		boards::board_panel_t                                             m_panel{ };
		board_window_t                                                    m_window{ };
		std::size_t                                                       m_window_count{ 1 };
		bool                                                              m_fresh{ true };     // the board opens anew: around the player's place
		std::int64_t                                                      m_practice_demo{ };  // practice_waiting
		std::vector< std::uint64_t >                                      m_friends;           // sorted; read as the board opens
		choice_row_t                                                      m_compare{ };
		std::size_t                                                       m_compare_count{ };  // 1 while the setting exists
		Dropdown                                                          m_dropdown;
		AvatarCache                                                       m_avatars;  // the board's runners' pictures, while the board shows
	};
}
