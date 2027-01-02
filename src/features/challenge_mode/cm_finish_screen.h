#pragma once

#include "cm_finish.h"
#include "cm_finish_board.h"
#include "elements/dropdown.h"
#include "events.h"
#include "menus/held_pause.h"
#include "menus/screen.h"
#include "render/avatar_cache.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

// the run-finished screen, in place of the game's own scoreboard. it opens over the chamber after a challenge mode
// attempt and pauses the game until it closes or an action runs; what goes to another map or the menu leaves first.
// game thread only; closed, no frame reaches it.
namespace p2sr::cm {
	// what the action bar does.
	enum class finish_action_t : std::int32_t {
		restart,
		next,
		menu,
		watch,
		count
	};

	// the columns, left to right.
	enum class finish_column_t : std::int32_t {
		levels,
		summary,
		board,
		count
	};

	// the board column's views.
	enum class finish_board_tab_t : std::int32_t {
		leaderboard,
		splits,
		count
	};

	// the chamber list a session goes back to once a demo it played has
	// ended: the screen its first chamber was started from.
	enum class chamber_list_t : std::uint8_t {
		browser,   // the challenge mode browser
		practice,  // the Practice screen
	};

	class CmFinishScreen : public Screen< CmFinishScreen > {
	public:
		CmFinishScreen( );
		~CmFinishScreen( ) override;

		void install( ) override;
		void remove( ) override;

		// shows the screen for this finish; can_watch: this attempt's demo is
		// recorded. false when not installed or the UI can't show it.
		bool open( const finish_view_t& view, bool can_watch );

		// what became of the run on its way to the boards, which comes later; "" while the client submits none.
		void set_submit_line( const char* line );

		// the screen is open and has the game paused behind it: nothing else
		// (the pause menu, the stock in-game menu) opens over it.
		bool holding( ) const noexcept {
			return m_pause.holding( );
		}

		// R restarts, N: next chamber, M: main menu, W: watch the demo, Tab: the board's view, Esc closes.
		// Left and Right change the column, Up and Down the row, Page Up and Page Down the chapter. Enter acts on
		// the focused column. Space opens the chapter list, or the comparison's on the focused Splits tab.
		void key( std::int32_t key );
		void activate( finish_action_t action );

		const finish_view_t& view( ) const noexcept {
			return m_view;
		}

		// the columns.
		void set_column( std::int32_t column );

		// the level select: a chapter of the finished chamber's mode (into cm_chapters), and a chamber (into cm_maps).
		void select_chapter( std::int32_t chapter );
		void pick_level( std::int32_t index );

		// the board column.
		void set_board_tab( std::int32_t tab );

		// what the Splits tab compares against, for this screen only: it never changes the setting.
		void choose_comparison( std::int32_t entry );

		// focuses a split of the Splits tab.
		void pick_split( std::int32_t index );

		// focuses a bound place of the board.
		void pick_board( std::int32_t place );

		// races a bound place's run from now on, as Compare in the browser does.
		void compare_board( std::int32_t place );
		void jump_board( bool wr );
		void toggle_friends( );

		// where Watch's demo goes back to once it has ended: the screen the
		// session started from, set at each start from a chamber list and
		// kept through Next and Restart.
		void set_chamber_list( chamber_list_t list ) noexcept {
			m_chamber_list = list;
		}

		// the list to show once the demo this screen played has ended, asked
		// once: the session's when this screen played it, else the browser.
		chamber_list_t take_watch_list( ) noexcept {
			const chamber_list_t list = m_watch_list;
			m_watch_list              = chamber_list_t::browser;

			return list;
		}

	private:
		// the button can act.
		bool can( finish_action_t action ) const noexcept;

		finish_column_t column( ) const noexcept {
			return static_cast< finish_column_t >( m_column );
		}

		std::size_t chapter( ) const noexcept {
			return static_cast< std::size_t >( m_chapter );
		}

		finish_board_tab_t board_tab( ) const noexcept {
			return static_cast< finish_board_tab_t >( m_board_tab );
		}

		timer::comparison_t comparison( ) const noexcept {
			return static_cast< timer::comparison_t >( m_comparison );
		}

		// the data model (cm_finish_bind.cpp).
		void bind_values( model_binder_t& bind ) override;
		void bind_columns( model_binder_t& bind );
		void bind_finish( model_binder_t& bind );
		void bind_events( model_binder_t& bind );

		// what the events with arguments of their own do.
		void toggle_details( );
		void jump_to( std::int32_t wr );
		void scroll_board( std::int32_t first );
		void play_selected( );
		void load_level( std::int32_t index );
		void select_action( std::int32_t action );
		void watch_board_event( const char* const* arguments, std::size_t count );

		bool fill_chapters( std::int32_t owner, Dropdown& list );
		void pick_chapter( std::int32_t owner, std::size_t index );

		// opening it.
		void prepare( bool again ) override;
		void show_finish( const finish_view_t& view, bool can_watch );
		void read_comparison( );
		void read_board_start( );

		void publish_rows( );
		void notice( const char* text );

		void focus( finish_column_t column ) noexcept {
			m_column = static_cast< std::int32_t >( column );
		}

		void move_column( std::int32_t step );
		void step( std::int32_t step );
		void step_level( std::int32_t step );
		void act_on_column( std::int32_t runner = -1 );
		void watch_place( std::int32_t runner );

		void build_levels( );
		void build_board( bool refresh = false );
		void show_splits( );

		// the board of the chamber the cursor is on; null when it has none to
		// show, and m_board_note says why.
		const std::vector< leaderboard::board_entry_t >* board_entries( );

		// the board's places, the PB and the WR on it.
		void          read_board( const std::vector< leaderboard::board_entry_t >& entries );
		void          show_window( std::int32_t first );
		void          focus_place( std::int32_t index, bool nearest );
		void          show_avatars( );
		void          select_level( std::int32_t index );
		std::uint32_t revision( ) const;
		void          build_spark( const cm_map_t& map );
		void          compare_splits( );
		void          refresh_boards( );

		// what the footer names for a comparison: the WR while it stands in for the chamber's picked run.
		timer::comparison_t measured_against( timer::comparison_t comparison ) const;

		// a board place's row while bound; null outside the window.
		const finish_board_row_t* bound_place( std::int32_t place ) const noexcept;

		// what leave( ) does at the menu: a chamber to start (an index into
		// cm_maps), or one of these.
		static constexpr std::int32_t menu_after_leave        = -1;
		static constexpr std::int32_t watch_after_leave       = -2;
		static constexpr std::int32_t board_watch_after_leave = -3;

		void leave( std::int32_t next );
		void act_at_menu( );
		bool next_chamber( const char* map );
		bool watch_attempt( );
		void watch_started( bool playing );

		void frame( const frame_event_t& event ) override;
		void closing( ) override;
		void on_leaving( const frame_event_t& event );

		// opening it at a finish (cm_finish_open.cpp).
		void on_finish( const timer_finish_event_t& event );
		void open_finish( );

		// each split's coop players.
		using finish_players_t = std::array< timer::row_players_t, max_finish_splits >;

		// a finished attempt opens it, unless the stock scoreboard shows; and what it is built from.
		bool           finish_shows( ) const;
		void           split_players( finish_players_t& players );
		finish_input_t finish_input( const finish_players_t& players );

		HeldPause m_pause;

		// Next chamber, Main menu or Watch: waiting for the menu, then a
		// frame more so the main menu opens first (as boards::DemoWatch does).
		bool         m_leaving{ };
		bool         m_at_menu{ };                       // the last frame was at the menu
		bool         m_left{ };                          // the map was left since
		std::int32_t m_after_leave{ menu_after_leave };  // the chamber to start at the menu, or one of the three above
		std::int32_t m_watch_map{ -1 };
		std::int64_t m_watch_demo{ };

		chamber_list_t m_chamber_list{ chamber_list_t::browser };
		chamber_list_t m_watch_list{ chamber_list_t::browser };  // after the demo this screen played

		// bound values.
		finish_view_t m_view{ };
		bool          m_can_next{ };
		bool          m_can_watch{ };
		bool          m_board_coop{ };  // the board is a coop chamber's: its players have their own buttons
		bool          m_has_eyebrow{ };
		bool          m_has_fix{ };
		char          m_submit_line[ 96 ]{ };

		// the level select.
		std::int32_t                          m_column{ static_cast< std::int32_t >( finish_column_t::summary ) };
		std::int32_t                          m_chapter{ };
		std::int32_t                          m_cursor{ -1 };
		std::int32_t                          m_current{ -1 };  // the chamber just run
		std::array< chamber_row_t, max_rows > m_levels{ };
		std::size_t                           m_level_count{ };
		Dropdown                              m_dropdown;
		choice_row_t                          m_choice{ };
		std::size_t                           m_choice_count{ 1 };

		// the summary and the splits.
		char         m_picked[ 48 ]{ };
		bool         m_picking{ };
		bool         m_details{ };
		std::int32_t m_split_cursor{ };
		std::int32_t m_comparison{ };  // the Splits tab's, a timer::comparison_t

		// the timer's own, whose run the board marks.
		timer::comparison_t m_raced{ timer::comparison_t::personal_best };
		bool                m_picked_run{ };      // the timer races a run picked on the board
		bool                m_compare_turned{ };  // flips with each pick, so the columns fade in again

		// the board, and how it is shown.
		std::vector< std::uint64_t > m_friends;
		AvatarCache                  m_avatars;
		bool                         m_steam{ };
		setting_id_t                 m_start{ invalid_setting };
		finish_list_t                m_list;
		bool                         m_friends_only{ };
		bool                         m_start_wr{ };
		bool                         m_has_pb{ };
		bool                         m_can_wr{ };
		std::uint32_t                m_cache_revision{ };
		bool                         m_nearest{ };
		std::int32_t                 m_serial{ };
		std::int32_t                 m_first{ };
		std::int32_t                 m_total{ };
		std::int32_t                 m_capacity{ static_cast< std::int32_t >( max_finish_board_rows ) };
		std::int32_t                 m_pb{ no_time };
		std::int32_t                 m_board_tab{ };
		std::int32_t                 m_board_cursor{ };

		std::array< finish_board_row_t, max_finish_board_rows > m_board_rows{ };
		std::size_t                                             m_board_count{ };
		boards::board_panel_t                                   m_panel{ };

		char m_board_note[ 96 ]{ };  // why the board is empty, or how fresh it is
		bool m_has_board{ };

		// the PB history's bars.
		std::array< finish_bar_t, max_pb_bars > m_spark{ };
		std::size_t                             m_spark_count{ };
		char                                    m_spark_note[ 64 ]{ };  // "12 PBs · 24.85 to 24.40"
		bool                                    m_has_spark{ };
		std::uint32_t                           m_built_revision{ };
	};
}
