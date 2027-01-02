#pragma once

#include "boards/demo_watch.h"
#include "events.h"
#include "fullgame.h"
#include "fullgame_board.h"
#include "fullgame_menu_view.h"
#include "menus/chamber_backdrop.h"
#include "menus/screen.h"
#include "run/attempt_stats.h"
#include "run_demos.h"
#include "speedrun_boards.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

// the Full game screen: speedrun.com's categories in three groups, and a card with the selected one's numbers, its
// board, and Play, Practice and Continue. it is built when it opens, and while it is closed no frame reaches it. game
// thread only.
namespace p2sr::fullgame {
	// the board list's row window (ui/elements/row_window.h), bound as board_window.
	struct board_window_t {
		std::int32_t m_first;     // the first row bound
		std::int32_t m_total;     // the rows the list is tall
		std::int32_t m_capacity;  // the rows bound at once
		std::int32_t m_jump;      // the row the list last scrolled to
		std::int32_t m_serial;    // bumped to scroll there
	};

	// the Board tab as the screen binds it.
	struct board_view_t {
		bool m_offered;     // the category has a speedrun.com board
		bool m_loading;     // nothing to show yet
		char m_head[ 64 ];  // "1,377 runs from speedrun.com"
		char m_note[ 96 ];  // "Offline · last loaded 3 h ago"; empty when fresh

		// the runs from the window's first on, by row_window_slot.
		std::array< board_row_t, board_window_rows > m_rows;
		std::size_t                                  m_count;

		// the download of a run's demos.
		bool         m_downloading;
		std::int32_t m_download_percent;  // 0 to 100; 0 while the size is unknown
		char         m_download[ 128 ];   // "Downloading the run's demos · 45%", or why the last one failed

		// the recorded partner plays runs of this category.
		bool m_can_practise_partner;
	};

	class FullgameScreen : public Screen< FullgameScreen > {
	public:
		static constexpr const char* screen_id = "fullgame_menu";

		FullgameScreen( );

		void install( ) override;
		void remove( ) override;

		// an open one reads the saves again.
		bool open( );

		// keyboard: Left/Right the group, Up/Down the category, Enter Play, P Practice, C Continue, B the board,
		// R the partner screen, Tab the next start the client has (while the start choice shows), Page Up/Down a run,
		// Delete deletes it (it asks, then confirms), Escape back to the menu.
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

		// what the selected chapter's runs start with: 1 for on, 0 for off. false where the chapter doesn't offer it.
		bool select_betsrighter( std::int32_t on );
		bool select_fly( std::int32_t on );

		// the selected category from its start (a map, a run save or the coop lobby): Play as a timed run in
		// Run mode, Practice in practice mode. Continue loads the newest save in the mode the player is in.
		bool play( );
		bool practice( );
		bool resume( );

		// a run from a map, from one of the client's run saves, with a partner or as Solo Co-op, once the pre-run check lets
		// it go: Cancel there keeps the run that is going, which ends once the new one's start worked.
		bool play_fullgame( const char* map );
		bool play_run_save( const char* save );
		bool play_coop_fullgame( const char* map, const char* category );
		bool play_solo_coop( const char* map );

		// -- the player's finished runs (fullgame_screen_runs.cpp) --

		// a run is named by its row. one that is deleted already changes nothing.
		void select_run( std::int32_t row );
		void step_run( std::int32_t step );

		// asks before a run goes. only the question's own Delete deletes it, and only while the question is open.
		void ask_delete( std::int32_t row );
		void delete_asked( );
		void keep_asked( );

		// the Board tab in place of the category's card; it loads the selected category's board and follows the
		// selection.
		void show_board( bool shown );

		// the list's row window bound from first on, as it scrolled.
		void scroll_board( std::int32_t first );

		// a row's run (a row is its index in the board's runs): Watch downloads its demos and plays them in
		// order, then the screen comes back. false, with a notice, when it can't.
		bool watch_run( std::int32_t row );

		// the recorded partner's screen, for a category it plays.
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

		// for ui_sandbox and the tests, before the Board tab first loads: what answers speedrun.com's and the
		// demo hosts' requests.
		void set_board_transport( speedrun::Boards::transport_fn_t transport, void* context ) noexcept;
		void set_demo_transport( run_demos::transport_fn_t transport, void* context ) noexcept;

	private:
		void bind_values( model_binder_t& bind ) override;
		void bind_board( model_binder_t& bind );
		void bind_events( model_binder_t& bind );
		void bind_runs( model_binder_t& bind );

		void prepare( bool again ) override;
		void read_saves( );

		// closes the screen when a map runs, and publishes what came in.
		void frame( const frame_event_t& event ) override;

		// a download going stops too: what it fetched isn't played once the player has left.
		void closing( ) override;

		// -- the fullgame timer's settings, so both always agree --

		const category_t&     current( ) const noexcept;
		const start_choice_t& start( ) const noexcept;
		bool                  experimental( ) const noexcept;

		// a chapter setup is on unless its setting says no.
		bool setup_on( const char* name ) const noexcept;
		bool choose_setup( const char* name, bool on );

		// -- showing --

		void refresh( );
		void refresh_card( const category_t& category );
		void refresh_runs( const char* map, const char* category );

		// the store's id of the selected run; 0 for none.
		std::int64_t selected_id( ) const noexcept;

		void notice( const char* text );

		// starts the category's run as its start plan says; false, with a notice, when it can't.
		bool launch( bool practice );

		// a finished run that doesn't count says why.
		void on_finish( const timer_finish_event_t& event );

		// what the pre-run check lets go (fullgame_screen_play.cpp).
		bool start_run( const char* map, const char* );
		bool start_run_save( const char* save, const char* );
		bool start_coop_run( const char* map, const char* category );
		bool start_solo_coop_run( const char* map, const char* );
		bool load_save( const char* save, const char* );

		// the keys of the runs list and its question; false for any other key.
		bool run_key( std::int32_t key );

		// -- the Board tab --

		// the card's tabs: 0 the category's runs, 1 its board.
		void pick_tab( std::int32_t board );

		// the run of a row; null past the runs.
		const speedrun::run_t* row_run( std::int32_t row ) const noexcept;

		// asks for the selected category's board, unless it is the one shown or asked for.
		void request_board( );

		// the answer to the board asked for; older answers are dropped. whether anything changed.
		bool poll_board( );
		void take_answer( speedrun::result_t& result );
		void show_board_note( const speedrun::result_t& result );

		// the rows of the window, from its first on.
		void fill_rows( );
		void publish_rows( );

		// -- a run's demos --

		// the thread: the download, and what Watch plays of it.
		void run_fetch( );
		bool fetch_progress( std::uint64_t received, std::uint64_t total );

		// the download's progress while it runs, its result once it is done. whether anything changed.
		bool poll_fetch( );
		void finish_fetch( );
		void watch_fetched( );

		// waits for the thread: only when the screen goes away.
		void stop_fetch( );

		// what the list that plays asks for (DemoWatch and the timer).
		bool          play_watched( const char* path, const char* title );
		std::uint32_t watch_ends( );
		bool          watched_run( watched_t& run );
		void          watch_back( );

		std::string m_saves;      // the game's save folder
		std::string m_run_saves;  // the bundled run saves'

		// the saves there were when it opened.
		save_t        m_save{ };
		saves_found_t m_found{ };

		// bound values.
		menu_view_t         m_view{ };
		attempts::StatsView m_stats;     // read only while the runs page shows
		ChamberBackdrop     m_backdrop;  // the main menu's picture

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

		// a run's demos, fetched on a thread of their own: what it is asked.
		std::thread               m_fetch;
		bool                      m_fetching{ };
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
