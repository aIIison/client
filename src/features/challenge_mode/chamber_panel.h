#pragma once

#include "run/attempt_stats.h"
#include "run/attempts.h"
#include "render/avatar_cache.h"
#include "boards/board_panel.h"
#include "cm_model.h"
#include "config.h"
#include "ui.h"
#include "ui_bind.h"

#include <array>
#include <cstddef>
#include <cstdint>

// the chamber panel beside a chamber list, in the challenge mode browser and the pause menu: times, the player's runs,
// the board and the run settings (ui/screens/challenge_mode/chamber_panel.rml), bound into the screen's own model. it
// is built only when a chamber is picked or the boards answer. game thread only.
namespace p2sr::cm {
	// the boards' answers and what became of the submitted runs: moves when a screen that shows them has to read again.
	std::uint32_t boards_revision( const Client& client );

	// Compare against a run: the timer's splits compare with this row of the chamber's board from now on. false when they
	// can't.
	bool compare_with_run( Client& client, const char* map, std::int32_t row );

	// the panel's toggles, in the order the template shows them.
	enum class toggle_t : std::int32_t {
		pb_ghost,
		auto_restart,
		count
	};

	// the panel's tabs, bound as one number (panel_tab) to spare the model's variables.
	enum class panel_tab_t : std::int32_t {
		runs,
		board,
	};

	// where the panel's keyboard focus is, bound as panel_focus: none (the
	// screen's list has the keys), a run setting, or a board row, which is
	// board_row + its place on the board.
	enum class panel_focus_t : std::int32_t {
		none = -1,
		compare,
		ghost,
		auto_restart,
		board_row,
	};

	// the buttons of a board row, left to right: each runner's Watch, then the
	// run's one Compare. bound as board_button; a row has those its run allows.
	enum class board_button_t : std::int32_t {
		watch,          // the first runner's demo
		watch_partner,  // a coop run's second runner's demo
		compare,
		count,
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
		// off the Settings screen.
		static constexpr const char* board_tab_setting = "cm.board_tab";

		ChamberPanel( )                                = default;
		ChamberPanel( const ChamberPanel& )            = delete;
		ChamberPanel& operator=( const ChamberPanel& ) = delete;

		// binds the panel's values and events into the screen's model; false
		// when the UI refused any of it. The model must outlive the binding.
		bool bind( Client& client, ui_model_t model );

		// forgets the client and the chamber, as the screen's remove does.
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
		void tick( float seconds );

		// the panel's keys; true when the key was the panel's. 1 and 2 open the tabs, B switches between them, G
		// toggles the ghost, C switches between vs PB and vs WR, and Tab walks the focus through the panel. While the
		// panel has the focus, the arrows, Enter, Space and Escape are its too; otherwise Escape stops a download.
		bool key( std::int32_t key, bool shift = false );

		// lets go of the runners' pictures, as the screen closes.
		void close( );

		void toggle( toggle_t which );

		// the tabs: the chamber's own runs (its last attempts, stats and PB
		// history on one page) or its board; false is the runs.
		void show_board( bool board );

		// a row's buttons, on a place of the board (a row's m_entry).
		bool watch_run( std::int32_t row, std::int32_t runner );
		bool compare_run( std::int32_t row );

		// My PB and WR: the board's list scrolls to the player's
		// place or the top.
		void jump_board( bool wr );

		// the list scrolled: the row window binds the places from first on.
		void show_window( std::int32_t first );

		// what the splits and the ghost race: the timer's comparison setting; false without it.
		bool choose_comparison( timer::comparison_t comparison );

		// R and the arrows: the next or the previous of PB, WR and golds.
		void step_comparison( std::int32_t direction );

		// moves the keyboard focus; none gives the keys back to the screen.
		void set_focus( std::int32_t focus );

	private:
		bool board_shown( ) const noexcept {
			return m_tab == static_cast< std::int32_t >( panel_tab_t::board );
		}

		timer::comparison_t comparison( ) const noexcept {
			return static_cast< timer::comparison_t >( m_comparison );
		}

		// the data model (chamber_panel_bind.cpp).
		bool bind_model( );
		void bind_runs( model_binder_t& bind );
		void bind_board( model_binder_t& bind );
		void bind_events( model_binder_t& bind );

		// what the events with arguments of their own do.
		void compare_with( std::int32_t entry );
		void toggle_event( std::int32_t which );
		void board_tab_event( std::int32_t board );
		void scroll_panel( std::int32_t first );
		void panel_jump_to( std::int32_t wr );
		void cancel_download( );
		void watch_run_event( const char* const* arguments, std::size_t count );

		void build( );
		void build_board( );
		void fill_board( std::int32_t first );
		void show_window_values( ) noexcept;
		void jump_to( std::int32_t place, bool nearest );

		// chamber_panel_focus.cpp: the keyboard's focus.
		static constexpr std::int32_t first_row = static_cast< std::int32_t >( panel_focus_t::board_row );

		bool focus_key( std::int32_t key );
		void keep_focus( );
		void focus_button( const boards::board_row_t& row );

		// the bound row of a place on the board; null outside the window.
		const boards::board_row_t* bound_row( std::int32_t place ) const noexcept;
		const boards::board_row_t* focused_row( );

		// the run settings that can change, the focus's stops after the
		// board's places. returns how many.
		std::size_t setting_stops( std::array< std::int32_t, 3 >& stops ) const;

		// steps the focus along its stops; past either end it leaves the
		// panel when leave, else stays.
		void move_focus( std::int32_t step, bool leave );

		// Left and Right on the focus; Enter and Space on it.
		void change_focus( std::int32_t direction );
		void act_on_focus( );

		// whether a board row has a button, and its next one in the row's
		// order from button (-1 before the first) by step; -1 when none.
		bool         offers_button( const boards::board_row_t& row, board_button_t button ) const noexcept;
		std::int32_t next_button( const boards::board_row_t& row, std::int32_t button,
		                          std::int32_t step ) const noexcept;
		void         press( const boards::board_row_t& row, board_button_t button );
		void         build_stats( );
		void         show_tab( panel_tab_t tab );
		void         read_toggles( );
		void         read_comparison( );
		void         publish( );
		void         publish_rows( );
		void         show_avatars( );
		void         notice( const char* text );

		Client*       m_client{ };  // while it is bound
		ui_model_t    m_model{ invalid_model };
		std::int32_t  m_index{ -1 };  // into cm_maps
		bool          m_practice{ };
		std::uint32_t m_built_board_revision{ };

		// bound values.
		detail_t                                                          m_detail{ };
		std::array< bool, static_cast< std::size_t >( toggle_t::count ) > m_toggles{ };
		std::array< bool, static_cast< std::size_t >( toggle_t::count ) > m_toggles_available{ };
		bool                                                              m_has_board{ };  // the Board tab shows

		std::int32_t          m_tab{ };                          // a panel_tab_t
		setting_id_t          m_tab_setting{ invalid_setting };  // board_tab_setting
		std::int32_t          m_focus{ -1 };                     // a panel_focus_t
		std::int32_t          m_board_button{ };                 // a board_button_t, on a focused row
		bool                  m_board_coop{ };                   // the board's runs are coop: its robots' key shows
		std::int32_t          m_waiting{ };                      // for the boards: 1 the PB history, 2 the numbers too
		attempts::StatsView   m_stats;                           // built only while its tab shows
		boards::board_panel_t m_panel{ };
		board_window_t        m_window{ };
		std::size_t           m_window_count{ 1 };
		bool                  m_fresh{ true };      // the board opens anew: around the player's place
		std::int32_t          m_comparison{ };      // a timer::comparison_t
		bool                  m_has_comparison{ };  // while the setting exists
		AvatarCache           m_avatars;            // the board's runners' pictures, while the board shows
	};
}
