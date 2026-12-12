#pragma once

#include "avatar_cache.h"
#include "chamber_panel.h"
#include "cm_finish.h"
#include "cm_finish_board.h"
#include "events.h"
#include "store.h"
#include "ui.h"

#include <array>
#include <cstdint>

// the run-finished screen (#326, #1078): in place of the game's own
// scoreboard, it opens over the chamber with the screen fade once a
// challenge mode attempt is finished, in three columns: the level select (the
// browser's chapter tabs and chamber table, with the chamber just run
// marked), what cm_finish builds for the run, and the chamber's board (Top
// and Around me, with this run at its rank, and the PB history's
// sparkline), with an action bar under them: Restart, Next (named for the
// next chamber), Watch my demo and Main menu, with the keys R, N, W and M.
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
		top,
		around,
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
			const Store* m_store = nullptr;
			cm_actions_t m_browser{ };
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
		// board's view, Enter acts on the focused column, Esc closes.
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

		// the level select: the chapter shown (into cm_chapters), the chamber
		// the cursor is on (into cm_maps; -1 for none) and its rows.
		std::size_t chapter( ) const noexcept {
			return static_cast< std::size_t >( m_chapter );
		}

		void select_chapter( std::int32_t chapter );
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

		const finish_board_row_t* board_rows( ) const noexcept {
			return m_board_rows.data( );
		}

		std::size_t board_count( ) const noexcept {
			return m_board_count;
		}

		std::int32_t board_cursor( ) const noexcept {
			return m_board_cursor;
		}

		void pick_board( std::int32_t row );

		// this run's place on the board, 0 when the boards don't say.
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
		void publish( );
		void notice( const char* text );
		void resume( );
		void move_column( std::int32_t step );
		void step( std::int32_t step );
		// runner: on a coop board row, the player whose demo Watch plays;
		// -1 the first with one.
		void act_on_column( std::int32_t runner = -1 );
		void build_levels( );
		void build_board( );
		void build_spark( const cm_map_t& map );
		void fill_board_rows( );
		void show_own_avatar( );
		void reset_board_cursor( );
		void refresh_boards( );

		// what leave( ) does at the menu: a chamber to start (an index into
		// cm_maps), or one of these.
		static constexpr std::int32_t menu_after_leave        = -1;
		static constexpr std::int32_t watch_after_leave       = -2;
		static constexpr std::int32_t board_watch_after_leave = -3;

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
		std::int32_t   m_watch_row{ };                     // board_watch_after_leave: the panel's row and its runner
		std::int32_t   m_watch_runner{ };
		chamber_list_t m_chamber_list{ chamber_list_t::browser };
		chamber_list_t m_watch_list{ chamber_list_t::browser };  // after the demo this screen played

		// bound values.
		finish_view_t m_view{ };
		bool          m_can_next{ };
		bool          m_can_watch{ };
		bool          m_has_eyebrow{ };
		bool          m_has_fix{ };

		std::int32_t                                            m_column{ static_cast< std::int32_t >( finish_column_t::summary ) };
		std::int32_t                                            m_chapter{ };
		std::int32_t                                            m_cursor{ -1 };
		std::int32_t                                            m_current{ -1 };  // the chamber just run
		std::array< chamber_row_t, max_rows >                   m_levels{ };
		std::size_t                                             m_level_count{ };
		std::array< chapter_tab_t, chapter_count >              m_tabs{ };
		std::size_t                                             m_single_player_count{ };
		std::size_t                                             m_coop_count{ };
		std::int32_t                                            m_board_tab{ };
		std::int32_t                                            m_board_cursor{ };
		std::array< finish_board_row_t, max_finish_board_rows > m_board_rows{ };
		std::size_t                                             m_board_count{ };
		boards::board_panel_t                                   m_panel{ };
		std::uint64_t                                           m_own_id{ };            // the player's SteamID64; never logged
		AvatarCache                                             m_avatars;              // the board's runners' pictures, while it is open
		char                                                    m_board_head[ 64 ]{ };  // "2311 runs on the board"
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
