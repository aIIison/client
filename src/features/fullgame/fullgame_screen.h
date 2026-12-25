#pragma once

#include "run/attempt_stats.h"
#include "boards/demo_watch.h"
#include "menus/chamber_backdrop.h"
#include "challenge_mode/cm_model.h"
#include "config.h"
#include "events.h"
#include "fullgame/fullgame.h"
#include "fullgame_board.h"
#include "fullgame_menu_view.h"
#include "fullgame/run_demos.h"
#include "fullgame/speedrun_boards.h"
#include "store.h"
#include "ui.h"
#include "ui_bind.h"
#include "menus/screen_shared.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// the Full game screen: speedrun.com's categories in three groups, and a card with the selected one's numbers, its
// board, and Play, Practice and Continue. what it does to the game goes through fullgame_actions_t. it is built when it
// opens, and while it is closed no frame reaches it. game thread only.
namespace p2sr::fullgame {
	// what the screen asks of the client. any may be null. a run that is going ends once the start of a new one worked,
	// which the starts here see to: the pre-run check may hold them first, and Cancel there keeps the run.
	struct fullgame_actions_t {
		// start an official map, after switching to practice mode when practice is set.
		bool ( *m_start )( void* context, const char* map, bool practice );

		// start from a run save by name; practice as for m_start.
		bool ( *m_load )( void* context, const char* save, bool practice );

		// a coop category's map, played as a campaign run: at once when this game hosts its partner already,
		// else through the coop lobby. category is its name for the lobby; practice as for m_start.
		bool ( *m_coop_lobby )( void* context, const char* map, const char* category, bool practice );

		void* m_context;

		// a Solo Co-op category's map, as a splitscreen game of its own; practice as for m_start. null: Solo
		// Co-op can't start.
		bool ( *m_splitscreen )( void* context, const char* map, bool practice ){ };

		// the Board tab. a demo file played through the client's playback (title names it for the controls);
		// null: no Watch.
		bool ( *m_play_demo )( void* context, const char* path, const char* title ){ };

		// how many demos played to their own end (EngineBridge::demo_ends), so a run's demo that did starts the
		// next; null: the run stops after its first demo.
		std::uint32_t ( *m_demo_ends )( void* context ){ };

		// the demo player's tick, for a watched run's time; null: 0.
		std::int32_t ( *m_demo_tick )( void* context ){ };

		// a web page: a run's video or its speedrun.com page; null: no links.
		bool ( *m_open_url )( void* context, const char* url ){ };

		// coop only, the recorded partner (RP7): practise with a run's downloaded demos as the partner set, or
		// open the partner screen. null: not offered.
		bool ( *m_practise_run )( void* context, const char* run_id, const std::vector< std::string >& demos ){ };
		bool ( *m_practise_partner )( void* context ){ };

		// Play switches to Run mode first, whatever the mode was, through the client's mode switch; null keeps
		// the mode.
		void ( *m_run_mode )( void* context ){ };

		// Continue: load the game's save by name, in the mode the player is in. a run that is going goes on.
		bool ( *m_continue )( void* context, const char* save ){ };
	};

	// the board list's row window (ui/elements/row_window.h), bound as board_window.
	struct board_window_t {
		std::int32_t m_first;     // the first row bound
		std::int32_t m_total;     // the rows the list is tall: the runs, and the loading row while it shows
		std::int32_t m_capacity;  // the rows bound at once
		std::int32_t m_jump;      // the row the list last scrolled to
		std::int32_t m_serial;    // bumped to scroll there
	};

	// the Board tab as the screen binds it.
	struct board_view_t {
		bool m_offered;     // the category has a speedrun.com board
		bool m_loading;     // nothing to show yet
		char m_head[ 64 ];  // "100 runs from speedrun.com"
		char m_note[ 96 ];  // "Offline · last loaded 3 h ago"; empty when fresh

		// the runs from the window's first on, by row_window_slot.
		std::array< board_row_t, board_window_rows > m_rows;
		std::size_t                                  m_count;

		// the row under the runs while the next page loads; it stays at its row while it fades out.
		bool         m_more;
		bool         m_more_failed;  // the page couldn't load: Retry
		std::int32_t m_more_row;

		// the download of a run's demos.
		bool         m_downloading;
		std::int32_t m_download_percent;  // 0 to 100; 0 while the size is unknown
		char         m_download[ 128 ];   // "Downloading the run's demos · 45%", or why the last one failed

		// coop, and the client offers it.
		bool m_can_practise_run;
		bool m_can_practise_partner;
	};

	class FullgameScreen {
	public:
		static constexpr const char* screen_id  = "fullgame";
		static constexpr const char* model_name = "fullgame_menu";
		static constexpr const char* document   = "screens/fullgame_menu/fullgame_menu.rml";

		struct sources_t {
			Ui*     m_ui;
			Store*  m_store;   // may be null: no PB or sum of best
			Config* m_config;  // the category and start (the fullgame timer's settings); may be null: the defaults
			Events* m_events;  // may be null: it never closes by itself

			const char* m_saves;      // the game's save folder; null or empty: no Continue
			const char* m_run_saves;  // the bundled run saves' folder; null or empty: no save starts

			fullgame_actions_t m_actions;

			// the fullgame timer: a run's demos played from the board show on it. null: they don't.
			Timer* m_timer{ };

			// the Board tab's cache and downloads live in the user data folder; null or empty: no Board tab.
			const char* m_user_data{ };
			const char* m_user_agent{ };  // P2SR-Client/<version>

			// the game's folder, whose maps judge where a watched run starts and ends; null: the demos' own
			// start, and no end.
			std::string ( *m_game_root )( ){ };
		};

		FullgameScreen( ) = default;
		~FullgameScreen( );
		FullgameScreen( const FullgameScreen& )            = delete;
		FullgameScreen& operator=( const FullgameScreen& ) = delete;

		bool install( const sources_t& sources );
		void remove( );

		// off: it doesn't open, and closes at its next frame if it is up.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool open( );

		// a download going stops too: what it fetched isn't played once the player has left.
		void close( );

		bool showing( ) const noexcept {
			return m_open;
		}

		void set_badge( const run_mode::badge_t& badge );

		// keyboard: Left/Right the group, Up/Down the category, Enter Play, P Practice, C Continue, B the board,
		// Tab the next start the client has (while the start choice shows), Page Up/Down a run, Delete deletes it (it
		// asks, then confirms), Escape back to the menu.
		void key( std::int32_t key );

		// a group picks its first offered category.
		void select_group( std::int32_t group );

		// the category and the start are the fullgame timer's settings, so the timer follows them.
		void select_category( std::int32_t index );

		// opens the screen on a category's board; false, saying why, for one that isn't offered.
		bool open_board( const char* category );

		// a start choice the client can start from; else it says why not.
		bool select_start( std::int32_t index );

		// the next start choice after the selected one the client has, round the list; false without another.
		bool next_start( );

		// the selected category from its start (a map, a run save or the coop lobby): Play as a timed run in
		// Run mode, Practice in practice mode. Continue loads the newest save in the mode the player is in.
		bool play( );
		bool practice( );
		bool resume( );

		// the selected category's attempt stats, on the card's runs page; they follow the selection while it
		// shows.
		const attempts::stats_view_t& stats( ) const noexcept {
			return m_stats.view( );
		}

		const menu_view_t& view( ) const noexcept {
			return m_view;
		}

		// -- the player's finished runs (fullgame_screen_runs.cpp) --

		// a run is named by its row. one that is deleted already changes nothing.
		void select_run( std::int32_t row );
		void step_run( std::int32_t step );

		// asks before a run goes. only the question's own Delete deletes it, and only while the question is open.
		void ask_delete( std::int32_t row );
		void delete_asked( );
		void keep_asked( );

		const run_rows_t& runs( ) const noexcept {
			return m_run_rows;
		}

		// the selected run's row; -1 for none.
		std::int32_t selected_run( ) const noexcept {
			return m_run_selected;
		}

		bool asks_delete( ) const noexcept {
			return m_run_asks;
		}

		// the Board tab in place of the category's card; it loads the selected category's board and follows the
		// selection.
		void show_board( bool shown );

		bool board_shown( ) const noexcept {
			return m_board_shown;
		}

		const board_view_t& board( ) const noexcept {
			return m_board;
		}

		// the board's runs held, and where its pages are.
		std::size_t board_runs( ) const noexcept {
			return m_runs.size( );
		}

		const board_pages_t& board_pages( ) const noexcept {
			return m_pages;
		}

		// the list's row window bound from first on, as it scrolled; the next page loads as it nears the end.
		void scroll_board( std::int32_t first );

		// the list scrolls to a run's row (centred).
		void jump_board( std::int32_t row );

		// asks the page that failed again.
		void retry_board( );

		// a row's run (a row is its index in the board's runs): Watch downloads its demos and plays them in
		// order, then the screen comes back; Video opens in the browser; the practise actions as
		// fullgame_actions_t says. false, with a notice, when it can't.
		bool watch_run( std::int32_t row );
		bool watch_video( std::int32_t row );
		bool practise_run( std::int32_t row );
		bool practise_partner( );

		// plays a run's demo files as one list, shown on the fullgame timer from and to bounds (watch_bounds):
		// Watch's, and p2sr_fullgame_watch_list's for the game tests. false when none played.
		bool watch_list( const std::vector< std::string >& paths, const char* title, const watch_bounds_t& bounds );

		// the list that plays: the playback controls' Previous, Next and maps.
		boards::DemoWatch& watch( ) noexcept {
			return m_watch;
		}

		// stops a download going; what it fetched stays unplayed.
		void cancel_download( );

		// whether a run's demos are downloading.
		bool downloading( ) const noexcept {
			return m_fetching;
		}

		// for ui_sandbox and the tests, before the Board tab first loads: what answers speedrun.com's and the
		// demo hosts' requests.
		void set_board_transport( speedrun::Boards::transport_fn_t transport, void* context ) noexcept;
		void set_demo_transport( run_demos::transport_fn_t transport, void* context ) noexcept;

	private:
		bool bind_model( );
		void bind_board( model_binder_t& bind );
		void bind_events( model_binder_t& bind );
		void bind_runs( model_binder_t& bind );

		// closes the screen when a map runs or it is switched off, and publishes what came in.
		void on_frame( const frame_event_t& event );

		// -- the fullgame timer's settings, so both always agree --

		// invalid_setting when it isn't there.
		setting_id_t          setting( const char* name ) const noexcept;
		const category_t&     current( ) const noexcept;
		const start_choice_t& start( ) const noexcept;
		bool                  experimental( ) const noexcept;

		// a chapter setup is on unless its setting says no.
		bool setup_on( const char* name ) const noexcept;

		// -- showing --

		void refresh( );
		void refresh_card( const category_t& category );
		void refresh_runs( const char* map, const char* category );

		// the store's id of the selected run; 0 for none.
		std::int64_t selected_id( ) const noexcept;

		void publish( );
		void notice( const char* text );

		// starts the category's run as its start plan says; false, with a notice, when it can't.
		bool launch( bool practice );

		// the keys of the runs list and its question; false for any other key.
		bool run_key( std::int32_t key );

		// -- the Board tab --

		// the card's tabs: 0 the category's runs, 1 its board.
		void pick_tab( std::int32_t board );

		// the run of a row; null past the runs.
		const speedrun::run_t* row_run( std::int32_t row ) const noexcept;

		// asks for the selected category's board, unless it is the one shown or asked for.
		void request_board( );
		void ask_page( std::int32_t top );

		// the answer to the board asked for; older answers are dropped. whether anything changed.
		bool poll_board( );
		void take_answer( speedrun::result_t& result );
		void show_board_note( const speedrun::result_t& result );

		// the row under the runs, while a page after the first is out or failed.
		void show_more( );

		// the rows of the window, from its first on.
		void fill_rows( );
		void publish_rows( );

		// -- a run's demos --

		enum class after_fetch_t : std::uint8_t {
			watch,
			practise,
		};

		// downloads the row's demos on a thread of their own.
		bool start_fetch( std::int32_t row, after_fetch_t after );

		// the thread: the download, and what Watch plays of it.
		void run_fetch( );
		bool fetch_progress( std::uint64_t received, std::uint64_t total );

		// the download's progress while it runs, its result once it is done. whether anything changed.
		bool poll_fetch( );
		void finish_fetch( );
		void practise_fetched( );
		void watch_fetched( );

		// waits for the thread: only when the screen goes away.
		void stop_fetch( );

		// what the list that plays asks for (DemoWatch and the timer).
		bool          play_watched( const char* path, const char* title );
		std::uint32_t watch_ends( );
		bool          watched_run( watched_t& run );
		void          watch_back( );

		std::atomic_bool m_enabled{ true };

		sources_t   m_sources{ };
		std::string m_saves;
		std::string m_run_saves;
		std::string m_user_data;
		std::string m_user_agent;

		ui_model_t m_model{ invalid_model };
		bool       m_open{ };
		bool       m_installed{ };

		// the saves there were when it opened.
		save_t        m_save{ };
		saves_found_t m_found{ };

		// bound values.
		menu_view_t         m_view{ };
		attempts::StatsView m_stats;  // read only while the runs page shows
		screen_badge_t      m_badge;
		ChamberBackdrop     m_backdrop;  // the picture of the selected category's chapter

		// the finished runs as bound, and the store's revision the card was built from.
		run_rows_t    m_run_rows{ };
		std::int32_t  m_run_selected{ -1 };
		bool          m_run_asks{ };  // the question about the selected run is open
		std::uint32_t m_built_revision{ };

		// the Board tab as bound.
		bool           m_board_shown{ };
		board_view_t   m_board{ };
		board_window_t m_window{ };
		std::size_t    m_window_count{ 1 };

		// the board asked for and its runs.
		speedrun::Boards                 m_speedrun;  // installed when the tab first shows
		speedrun::Boards::transport_fn_t m_board_transport{ };
		void*                            m_board_transport_context{ };
		speedrun::request_id_t           m_board_request{ speedrun::invalid_request };
		std::string                      m_board_category;  // the client category of m_runs or the request
		std::vector< speedrun::run_t >   m_runs;
		board_pages_t                    m_pages{ };

		// a run's demos, fetched on a thread of their own: what it is asked.
		std::thread               m_fetch;
		bool                      m_fetching{ };
		after_fetch_t             m_after{ };
		speedrun::run_t           m_fetch_run;
		std::string               m_fetch_root;  // the game's folder, for the watch's bounds
		const category_t*         m_fetch_category{ };
		run_demos::transport_fn_t m_demo_transport{ };
		void*                     m_demo_transport_context{ };

		// what it answers; m_fetch_done hands that over to the game thread.
		run_demos::result_t        m_fetch_result;
		std::vector< std::string > m_fetch_paths;  // what Watch plays
		watch_bounds_t             m_fetch_bounds{ };
		std::atomic_bool           m_fetch_done{ };

		std::atomic_bool             m_fetch_cancel{ };
		std::atomic< std::uint64_t > m_fetch_bytes{ };
		std::atomic< std::uint64_t > m_fetch_total{ };
		std::int32_t                 m_shown_percent{ -1 };

		boards::DemoWatch m_watch;  // the run's demos in order, then back here
	};
}
