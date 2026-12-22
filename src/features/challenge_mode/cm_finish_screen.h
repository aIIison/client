#pragma once

#include "chamber_panel.h"
#include "cm_finish.h"
#include "cm_finish_board.h"
#include "render/avatar_cache.h"
#include "events.h"
#include "store.h"
#include "ui.h"

#include <array>
#include <cstdint>

namespace p2sr::boards {
	class Boards;
}

// the run-finished screen (#326, #1078): in place of the game's own
// scoreboard, it opens over the chamber with the screen fade once a
// challenge mode attempt is finished. The header and Splits stay on that
// run while the leaderboard follows the chamber selection.
// Left and Right move between the columns, Up and Down within one, and
// Enter acts on the focused one: it loads the chamber picked in the level
// select, restarts from the summary (the default, so Enter-mashing
// restarts) and watches the board row's demo. Page Up and Page Down change
// the chapter, Tab the board's view. Esc closes it and leaves the player in
// the chamber. While it is open the game is paused, as behind the stock
// scoreboard, until an action runs or it closes. Next, a picked chamber,
// Main menu and Watch leave the map first and act at the menu. It closes by
// itself when the map ends or loads, or when the pause ends elsewhere. What
// it does to the game goes through finish_actions_t and the browser's
// cm_actions_t, which the client provides. While it is closed no frame
// reaches it. Everything on the game thread.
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
	// ended (#988): the screen its first chamber was started from.
	enum class chamber_list_t : std::uint8_t {
		browser,   // the challenge mode browser
		practice,  // the Practice screen
	};

	// what the screen asks of the client. any may be null; false (or null)
	// shows a notice instead.
	struct finish_actions_t {
		bool ( *m_restart )( void* context );                // a new attempt, like the restart key
		bool ( *m_next )( void* context, const char* map );  // start this chamber from the menu, like the browser's Play
		bool ( *m_leave )( void* context );                  // leave the map; at the menu the screen starts the chamber it was asked for
		// play this attempt's demo, with the title the playback controls
		// show; asked at the menu, after the screen left the map (#426).
		bool ( *m_watch )( void* context, const char* title );

		// the game pauses behind the screen the way it does behind the stock
		// scoreboard (#350): m_pause starts that pause as the screen opens
		// (false: it can't, and the game runs on); m_resume ends it before
		// Restart runs and when the screen is closed (the actions that
		// leave the map end it, unless leaving fails); m_paused says the
		// pause still holds, so one ended elsewhere closes the screen too.
		bool ( *m_pause )( void* context );
		void ( *m_resume )( void* context );
		bool ( *m_paused )( void* context );

		void* m_context;
		// what the Splits tab compares against (#1211): a comparison's
		// splits and final time for the finished chamber, as the timer
		// builds them (Timer::comparison_splits); never waits. null: every
		// comparison time is a dash.
		std::size_t ( *m_comparison )( void* context, timer::comparison_t comparison, split_t* splits, std::size_t capacity, std::int32_t& final_ticks ) = nullptr;
		bool ( *m_friend_ids )( void* context, std::vector< std::uint64_t >& ids )                                                                       = nullptr;
		bool ( *m_watch_board )( void* context, const char* map, std::int64_t demo )                                                                     = nullptr;
		AvatarCache::load_fn_t m_avatar                                                                                                                  = nullptr;
	};

	class CmFinishScreen {
	public:
		static constexpr const char* screen_id  = "cm_finish";
		static constexpr const char* model_name = "cm_finish";
		static constexpr const char* document   = "screens/cm_finish/cm_finish.rml";

		struct sources_t {
			Ui*              m_ui;
			Events*          m_events;  // may be null: it never closes by itself, and a chamber can't start from the menu
			finish_actions_t m_actions;
			// the level select's times and the board column's boards: the
			// browser's own sources. both may be empty: no times, and the
			// board column says why.
			const Store*    m_store = nullptr;
			cm_actions_t    m_browser{ };
			boards::Boards* m_boards = nullptr;
			Config*         m_config = nullptr;
		};

		CmFinishScreen( ) = default;
		~CmFinishScreen( );
		CmFinishScreen( const CmFinishScreen& )            = delete;
		CmFinishScreen& operator=( const CmFinishScreen& ) = delete;

		bool install( const sources_t& sources );
		void remove( );

		// shows the screen for this finish; can_watch: this attempt's demo is
		// recorded. false when not installed or the UI can't show it.
		bool open( const finish_view_t& view, bool can_watch );
		void close( );
		bool showing( ) const noexcept {
			return m_open;
		}

		// the screen is open and has the game paused behind it: nothing else
		// (the pause menu, the stock in-game menu) opens over it.
		bool holding( ) const noexcept {
			return m_holding;
		}

		// keyboard: R restarts, N the next chamber, M the main menu, W
		// watches the demo, Left and Right move between the columns, Up
		// and Down within one, Page Up and Page Down the chapter, Tab the
		// board's view, Space opens the chapter list (the comparison's on
		// the focused Splits tab), Enter acts on the focused column, Esc
		// closes.
		void key( std::int32_t key );
		void activate( finish_action_t action );

		const finish_view_t& view( ) const noexcept {
			return m_view;
		}

		// the button can act.
		bool can( finish_action_t action ) const noexcept;

		// the columns.
		finish_column_t column( ) const noexcept {
			return static_cast< finish_column_t >( m_column );
		}

		void set_column( std::int32_t column );

		// the level select: the chapter shown (into cm_chapters, of the
		// finished chamber's mode only), the chamber
		// the cursor is on (into cm_maps; -1 for none) and its rows.
		std::size_t chapter( ) const noexcept {
			return static_cast< std::size_t >( m_chapter );
		}

		void select_chapter( std::int32_t chapter );

		Dropdown& dropdown( ) noexcept {
			return m_dropdown;
		}

		void pick_level( std::int32_t index );

		std::int32_t cursor( ) const noexcept {
			return m_cursor;
		}

		const chamber_row_t* levels( ) const noexcept {
			return m_levels.data( );
		}

		std::size_t level_count( ) const noexcept {
			return m_level_count;
		}

		// the board column.
		finish_board_tab_t board_tab( ) const noexcept {
			return static_cast< finish_board_tab_t >( m_board_tab );
		}

		void set_board_tab( std::int32_t tab );

		// the bound places, each in its row_window_slot.
		const finish_board_row_t* board_rows( ) const noexcept {
			return m_board_rows.data( );
		}

		std::size_t board_count( ) const noexcept {
			return m_board_count;
		}

		std::int32_t board_cursor( ) const noexcept {
			return m_board_cursor;
		}

		// what the Splits tab compares against (#1211): the timer's
		// Compare against (timer::compare_setting) as the screen opens,
		// then whatever is picked on the tab, for this screen only: it never
		// changes the setting.
		timer::comparison_t comparison( ) const noexcept {
			return static_cast< timer::comparison_t >( m_comparison );
		}

		void choose_comparison( std::int32_t entry );

		// focuses a split of the Splits tab.
		void pick_split( std::int32_t index );

		// focuses a bound place of the board.
		void pick_board( std::int32_t place );
		void jump_board( bool wr );
		void toggle_friends( );
		bool friends_only( ) const noexcept {
			return m_friends_only;
		}
		std::int32_t board_total( ) const noexcept {
			return m_total;
		}
		std::int32_t board_first( ) const noexcept {
			return m_first;
		}

		// Global PB rank for the finished chamber, including a pending local PB.
		std::int32_t run_rank( ) const noexcept {
			return m_run_rank;
		}

		// the sparkline's bars of the PB history.
		std::size_t spark_count( ) const noexcept {
			return m_spark_count;
		}

		// where Watch's demo goes back to once it has ended: the screen the
		// session started from, set at each start from a chamber list and
		// kept through Next and Restart (#988).
		// a board run's player's video, and practice with them as the
		// recorded partner (#1100): at once when the client knows which
		// robot they played, else once a download of their demo says.
		void video_board( std::int32_t place, std::int32_t runner );
		void practice_board( std::int32_t place, std::int32_t runner );
		// the demo whose player's robot practice waits for; 0 for none.
		std::int64_t practice_waiting( ) const noexcept {
			return m_practice_demo;
		}

		void set_chamber_list( chamber_list_t list ) noexcept {
			m_chamber_list = list;
		}

		chamber_list_t chamber_list( ) const noexcept {
			return m_chamber_list;
		}

		// the list to show once the demo this screen played has ended, asked
		// once: the session's when this screen played it, else the browser.
		chamber_list_t take_watch_list( ) noexcept {
			const chamber_list_t list = m_watch_list;
			m_watch_list              = chamber_list_t::browser;
			return list;
		}

	private:
		void          publish( );
		void          publish_rows( );
		void          notice( const char* text );
		void          resume( );
		void          move_column( std::int32_t step );
		void          step( std::int32_t step );
		void          act_on_column( std::int32_t runner = -1 );
		void          build_levels( );
		void          build_board( bool refresh = false );
		void          show_window( std::int32_t first );
		void          focus_place( std::int32_t index, bool nearest );
		void          show_avatars( );
		void          select_level( std::int32_t index );
		std::uint32_t revision( ) const;
		void          build_spark( const cm_map_t& map );
		void          compare_splits( );
		void          refresh_boards( );
		// a board place's row while bound; null outside the window.
		const finish_board_row_t* bound_place( std::int32_t place ) const noexcept;
		void                      start_practice( std::int64_t demo );

		// the dropdowns' owners: the level select's chapter, the Splits tab's comparison.
		static constexpr std::int32_t chapter_owner = 0;
		static constexpr std::int32_t compare_owner = 1;

		// what leave( ) does at the menu: a chamber to start (an index into
		// cm_maps), or one of these.
		static constexpr std::int32_t menu_after_leave           = -1;
		static constexpr std::int32_t watch_after_leave          = -2;
		static constexpr std::int32_t board_watch_after_leave    = -3;
		static constexpr std::int32_t board_practice_after_leave = -4;  // practice with m_watch_demo's player (#1100)

		void leave( std::int32_t next );

		board_source_t board( ) const noexcept {
			return { m_sources.m_browser.m_board, m_sources.m_browser.m_context, m_sources.m_browser.m_board_history };
		}

		static void on_frame( void* context, const frame_event_t& event );
		static void on_leaving( void* context, const frame_event_t& event );

		sources_t  m_sources{ };
		ui_model_t m_model{ invalid_model };
		bool       m_open{ };
		bool       m_installed{ };
		bool       m_holding{ };     // m_pause started the pause, and it isn't over
		bool       m_pause_seen{ };  // m_paused said yes since

		// Next chamber, Main menu or Watch: waiting for the menu, then a
		// frame more so the main menu opens first (as boards::DemoWatch does).
		bool           m_leaving{ };
		bool           m_at_menu{ };                       // the last frame was at the menu
		bool           m_left{ };                          // the map was left since
		std::int32_t   m_after_leave{ menu_after_leave };  // the chamber to start at the menu, or one of the three above
		std::int32_t   m_watch_map{ -1 };
		std::int64_t   m_watch_demo{ };
		std::int64_t   m_practice_demo{ };  // practice waits for this demo's player's robot
		std::int32_t   m_practice_map{ -1 };
		chamber_list_t m_chamber_list{ chamber_list_t::browser };
		chamber_list_t m_watch_list{ chamber_list_t::browser };  // after the demo this screen played

		// bound values.
		finish_view_t m_view{ };
		bool          m_can_next{ };
		bool          m_can_watch{ };
		bool          m_can_practice{ };  // a coop board's players have Practice with this partner
		bool          m_board_coop{ };    // the board is a coop chamber's: its players have their own buttons
		bool          m_has_eyebrow{ };
		bool          m_has_fix{ };

		std::int32_t                                            m_column{ static_cast< std::int32_t >( finish_column_t::summary ) };
		std::int32_t                                            m_chapter{ };
		std::int32_t                                            m_cursor{ -1 };
		std::int32_t                                            m_current{ -1 };  // the chamber just run
		std::array< chamber_row_t, max_rows >                   m_levels{ };
		std::size_t                                             m_level_count{ };
		Dropdown                                                m_dropdown;
		choice_row_t                                            m_choice{ chapter_owner, { }, 0 };
		std::size_t                                             m_choice_count{ 1 };
		char                                                    m_picked[ 48 ]{ };
		bool                                                    m_picking{ };
		bool                                                    m_details{ };
		std::int32_t                                            m_split_cursor{ };
		std::int32_t                                            m_comparison{ };  // a timer::comparison_t
		choice_row_t                                            m_compare_row{ compare_owner, { }, 0 };
		std::size_t                                             m_compare_count{ 1 };
		bool                                                    m_compare_turned{ };  // flips with each pick, so the columns fade in again
		std::vector< std::uint64_t >                            m_friends;
		AvatarCache                                             m_avatars;
		bool                                                    m_steam{ };
		setting_id_t                                            m_start{ invalid_setting };
		finish_list_t                                           m_list;
		bool                                                    m_friends_only{ };
		bool                                                    m_start_wr{ };
		bool                                                    m_has_pb{ };
		bool                                                    m_can_wr{ };
		std::uint32_t                                           m_cache_revision{ };
		bool                                                    m_nearest{ };
		std::int32_t                                            m_serial{ };
		std::int32_t                                            m_first{ };
		std::int32_t                                            m_total{ };
		std::int32_t                                            m_capacity{ static_cast< std::int32_t >( max_finish_board_rows ) };
		std::int32_t                                            m_pb{ no_time };
		std::int32_t                                            m_board_tab{ };
		std::int32_t                                            m_board_cursor{ };
		std::array< finish_board_row_t, max_finish_board_rows > m_board_rows{ };
		std::size_t                                             m_board_count{ };
		boards::board_panel_t                                   m_panel{ };
		char                                                    m_board_note[ 96 ]{ };  // why the board is empty, or how fresh it is
		bool                                                    m_has_board{ };
		std::int32_t                                            m_run_rank{ };
		std::array< finish_bar_t, max_pb_bars >                 m_spark{ };
		std::size_t                                             m_spark_count{ };
		char                                                    m_spark_note[ 64 ]{ };  // "12 PBs · 24.85 to 24.40"
		bool                                                    m_has_spark{ };
		std::uint32_t                                           m_built_revision{ };
	};
}
