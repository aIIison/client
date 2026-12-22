#pragma once

#include "run/attempt_stats.h"
#include "boards/demo_watch.h"
#include "menus/chamber_backdrop.h"
#include "challenge_mode/cm_model.h"
#include "config.h"
#include "events.h"
#include "fullgame/fullgame.h"
#include "fullgame_board.h"
#include "fullgame/run_demos.h"
#include "fullgame/speedrun_boards.h"
#include "store.h"
#include "ui.h"
#include "menus/screen_shared.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// the Full game screen the main menu opens: speedrun.com's categories in
// three groups (Full game, Chapters, Courses), the selected one's PB, sum
// of best and attempts, single player's start choice (a new game or one of
// the client's run saves), Play, Practice and Continue (the game's newest
// save), on one card like the challenge mode browser's chamber panel
// (#1485): Your runs (the numbers and the category's attempt stats, #614)
// and Board. Play starts a timed run of the category in Run mode (#1485),
// ending a run going as a reset; Practice switches to practice mode first. A coop category needs a
// partner, so it goes to the coop lobby for a campaign run instead of
// starting the map. A category with a speedrun.com fullgame board has a
// Board tab (#1426): its runs, a page more as the list nears its end
// (#1510); Watch downloads a run's demos (FB2) and
// plays them in order (FB3), and the screen comes back after. What it does
// to the game goes through
// fullgame_actions_t, which the client provides. Built when it opens; while
// it is closed no frame reaches it. Everything on the game thread.
namespace p2sr::fullgame {
	// the game's newest save.
	struct save_t {
		bool         m_found;
		char         m_name[ 64 ];   // the file's name without .sav, what `load` takes
		std::int64_t m_age_seconds;  // since it was written
	};

	// the newest .sav in folder or one folder below it (the game keeps one
	// per account); m_found is false without one. It reads the folder, so
	// it runs when the screen opens, never per frame.
	save_t newest_save( const char* folder );

	// a save's name as players know it: the game's quick and auto saves as
	// "Quicksave" and "Autosave", any other save by its file name.
	const char* save_label( const char* name ) noexcept;

	// speedrun.com's groups of the categories.
	enum class group_t : std::int32_t {
		full_game,  // a run from a campaign's start to its end
		chapters,   // single player chapters
		courses,    // coop courses, online and Solo Co-op
	};

	inline constexpr std::size_t group_count{ 3 };

	// the group a category belongs to: a full game run starts where its
	// campaign starts (single player's start choice, coop's calibration
	// course) and ends where the campaign ends (single player's moon shot);
	// the rest are single player chapters or coop courses.
	group_t category_group( const category_t& category ) noexcept;

	// what Play and Practice say on a Solo Co-op category until splitscreen
	// runs can start (#401).

	// one category as the list shows it.
	struct category_row_t {
		std::int32_t m_index;  // into categories
		char         m_name[ 64 ];
		char         m_pb[ 24 ];  // "PB 1:23:45.67", "No PB yet"
	};

	// one of single player's start choices as the screen shows it.
	struct start_row_t {
		std::int32_t m_index;  // into start_choices
		char         m_name[ 32 ];
		bool         m_available;  // a new game always; a save once the client has it
	};

	// which start choices the client can start from, in start_choices'
	// order: a new game always, a save when its file is there.
	using saves_found_t = std::array< bool, start_choice_count >;

	// the run saves (#393) in run_saves, the client folder's saves/, where
	// the packages and install.ps1 bundle the approved ones (#398); a
	// folder that is null, empty or missing has none. It reads the folder,
	// so it runs when the screen opens, never per frame.
	saves_found_t find_run_saves( const char* run_saves );

	struct menu_view_t {
		std::int32_t                                  m_group;       // the selected category's group_t
		std::array< category_row_t, category_count >  m_categories;  // the group's
		std::size_t                                   m_category_count;
		std::int32_t                                  m_category;  // into categories
		char                                          m_name[ 64 ];
		bool                                          m_has_pb;
		char                                          m_pb[ 16 ];  // "—" without one
		bool                                          m_has_sum_of_best;
		char                                          m_sum_of_best[ 16 ];  // "—" without a gold for every split
		std::int32_t                                  m_attempts;
		bool                                          m_start_choice;  // the category starts as the start choice says, which then shows
		std::array< start_row_t, start_choice_count > m_starts;
		std::size_t                                   m_start_count;
		std::int32_t                                  m_start;  // the chosen start, into start_choices
		bool                                          m_has_start_note;
		char                                          m_start_note[ 640 ];  // which saves this client is missing
		bool                                          m_has_continue;
		char                                          m_continue[ 96 ];  // "autosave · 5 min ago", or why it's off
	};

	// the view from the store: the current category's group and that
	// group's categories (experimental ones only with experimental), the
	// current one's PB, sum of best and attempts, the start choice with the
	// saves the client has (found), and the save Continue loads.
	// a chapter's PB is its setups' variant's (#402): bets and fly say which.
	void build_menu_view( const Store& store, const category_t& current, bool experimental, const start_choice_t& start, const saves_found_t& found, const save_t& save,
	                      menu_view_t& view, bool bets = true, bool fly = true );

	// what the screen asks of the client. any may be null.
	struct fullgame_actions_t {
		// start an official map, after switching to practice mode when practice is set.
		bool ( *m_start )( void* context, const char* map, bool practice );
		// load a save by name, after switching to practice mode when practice is set.
		bool ( *m_load )( void* context, const char* save, bool practice );
		// a coop category's map, played as a campaign run: at once when this
		// game hosts its partner already, else through the coop lobby
		// (#390). category is its name for the lobby; practice as for m_start.
		bool ( *m_coop_lobby )( void* context, const char* map, const char* category, bool practice );
		void* m_context;
		// a Solo Co-op category's map, as a splitscreen game of its own
		// (#401); practice as for m_start. null: Solo Co-op can't start.
		bool ( *m_splitscreen )( void* context, const char* map, bool practice ){ };
		// the Board tab (#1426). a demo file played through the client's
		// playback (title names it for the controls); null: no Watch.
		bool ( *m_play_demo )( void* context, const char* path, const char* title ){ };
		// how many demos played to their own end (EngineBridge::demo_ends),
		// so a run's demo that did starts the next; null: the run stops after
		// its first demo.
		std::uint32_t ( *m_demo_ends )( void* context ){ };
		// the demo player's tick, for a watched run's time (#1478); null: 0.
		std::int32_t ( *m_demo_tick )( void* context ){ };
		// a web page: a run's video or its speedrun.com page; null: no links.
		bool ( *m_open_url )( void* context, const char* url ){ };
		// coop only, the recorded partner (RP7): practise with a run's
		// downloaded demos as the partner set, or open the partner screen.
		// null: not offered.
		bool ( *m_practise_run )( void* context, const char* run_id, const std::vector< std::string >& demos ){ };
		bool ( *m_practise_partner )( void* context ){ };
		// Play switches to Run mode first, whatever the mode was (#1485),
		// through the client's mode switch; null keeps the mode.
		void ( *m_run_mode )( void* context ){ };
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
		bool                                         m_offered;     // the category has a speedrun.com board
		bool                                         m_loading;     // nothing to show yet
		char                                         m_head[ 64 ];  // "100 runs from speedrun.com"
		char                                         m_note[ 96 ];  // "Offline · last loaded 3 h ago"; empty when fresh
		std::array< board_row_t, board_window_rows > m_rows;        // the runs from the window's first on, by row_window_slot
		std::size_t                                  m_count;
		// the row under the runs while the next page loads (#1510); it stays
		// at its row while it fades out.
		bool         m_more;
		bool         m_more_failed;  // the page couldn't load: Retry
		std::int32_t m_more_row;
		bool         m_downloading;
		std::int32_t m_download_percent;  // 0 to 100; 0 while the size is unknown
		char         m_download[ 128 ];   // "Downloading the run's demos · 45%", or why the last one failed
		bool         m_can_practise_run;  // coop, and the client offers it
		bool         m_can_practise_partner;
	};

	class FullgameScreen {
	public:
		static constexpr const char* screen_id  = "fullgame";
		static constexpr const char* model_name = "fullgame_menu";
		static constexpr const char* document   = "screens/fullgame_menu/fullgame_menu.rml";

		struct sources_t {
			Ui*                m_ui;
			Store*             m_store;      // may be null: no PB or sum of best
			Config*            m_config;     // the category and start (the fullgame timer's settings); may be null: the defaults
			Events*            m_events;     // may be null: it never closes by itself
			const char*        m_saves;      // the game's save folder; null or empty: no Continue
			const char*        m_run_saves;  // the bundled run saves' folder (#393, #398); null or empty: no save starts
			fullgame_actions_t m_actions;
			// the fullgame timer: Play and Practice end the run going as a
			// reset, since the category starts again (#490), and a run's
			// demos played from the board show on it (#1478). null: neither.
			Timer* m_timer{ };
			// the Board tab's cache and downloads live in the user data
			// folder; null or empty: no Board tab.
			const char* m_user_data{ };
			const char* m_user_agent{ };  // P2SR-Client/<version>
			// the game's folder, whose maps judge where a watched run starts
			// and ends (#1478); null: the demos' own start, and no end.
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
		void close( );
		bool showing( ) const noexcept {
			return m_open;
		}

		void set_badge( const run_mode::badge_t& badge );

		// keyboard: Left/Right the group, Up/Down the category, Enter Play,
		// P Practice, C Continue, S the stats, Tab the next start the client
		// has (while the start choice shows), Escape back to the menu.
		void key( std::int32_t key );

		// a group picks its first offered category.
		void select_group( std::int32_t group );
		void select_category( std::int32_t index );
		// a start choice the client can start from; else it says why not.
		bool select_start( std::int32_t index );
		// the next start choice after the selected one the client has, round
		// the list; false without another.
		bool next_start( );

		// the selected category from its start (a map, a run save or the
		// coop lobby): Play as a timed run in Run mode (#1485), Practice in
		// practice mode. Continue loads the newest save in the mode the
		// player is in.
		bool play( );
		bool practice( );
		bool resume( );

		// the selected category's attempt stats, on the card's runs page
		// (#1485); they follow the selection while it shows.
		const attempts::stats_view_t& stats( ) const noexcept {
			return m_stats.view( );
		}

		const menu_view_t& view( ) const noexcept {
			return m_view;
		}

		// the Board tab (#1426) in place of the category's card; it loads
		// the selected category's board and follows the selection.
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

		// the list's row window bound from first on, as it scrolled; the
		// next page loads as it nears the end (#1510).
		void scroll_board( std::int32_t first );
		// the list scrolls to a run's row (centred).
		void jump_board( std::int32_t row );
		// asks the page that failed again.
		void retry_board( );

		// a row's run (a row is its index in the board's runs): Watch
		// downloads its demos and plays them in order, then the screen comes
		// back; Video and the run's page open in the browser; the practise
		// actions as fullgame_actions_t says. false, with a notice, when it
		// can't.
		bool watch_run( std::int32_t row );
		bool watch_video( std::int32_t row );
		bool open_run( std::int32_t row );
		bool practise_run( std::int32_t row );
		bool practise_partner( );
		// plays a run's demo files as one list, shown on the fullgame timer
		// from and to bounds (watch_bounds, #1478): Watch's, and
		// p2sr_fullgame_watch_list's for the game tests. false when none
		// played.
		bool watch_list( const std::vector< std::string >& paths, const char* title, const watch_bounds_t& bounds );
		// the list that plays: the playback controls' Previous, Next and maps (#1486).
		boards::DemoWatch& watch( ) noexcept {
			return m_watch;
		}
		// stops a download going; what it fetched stays unplayed.
		void cancel_download( );

		// whether a run's demos are downloading.
		bool downloading( ) const noexcept {
			return m_fetching;
		}

		// for ui_sandbox and the tests, before the Board tab first loads:
		// what answers speedrun.com's and the demo hosts' requests.
		void set_board_transport( speedrun::Boards::transport_fn_t transport, void* context ) noexcept;
		void set_demo_transport( run_demos::transport_fn_t transport, void* context ) noexcept;

	private:
		const category_t&     current( ) const noexcept;
		const start_choice_t& start( ) const noexcept;
		bool                  experimental( ) const noexcept;
		void                  refresh( );
		void                  publish( );
		void                  notice( const char* text );
		bool                  launch( bool practice );

		static void on_frame( void* context, const frame_event_t& event );

		// the Board tab.
		enum class after_fetch_t : std::uint8_t {
			watch,
			practise,
		};
		const speedrun::run_t* row_run( std::int32_t row ) const noexcept;
		void                   request_board( );
		bool                   poll_board( );
		void                   ask_page( std::int32_t top );
		void                   show_more( );
		void                   publish_rows( );
		bool                   start_fetch( std::int32_t row, after_fetch_t after );
		bool                   poll_fetch( );
		void                   finish_fetch( );
		void                   stop_fetch( );
		static bool            play_watched( void* context, const char* path, const char* title );
		static std::uint32_t   watch_ends( void* context );
		static std::int32_t    watched_tick( void* context );
		static bool            watched_run( void* context, watched_t& run );
		static void            watch_back( void* context );

		std::atomic_bool m_enabled{ true };

		sources_t     m_sources{ };
		std::string   m_saves;
		std::string   m_run_saves;
		ui_model_t    m_model{ invalid_model };
		bool          m_open{ };
		bool          m_installed{ };
		save_t        m_save{ };
		saves_found_t m_found{ };

		// bound values.
		menu_view_t         m_view{ };
		attempts::StatsView m_stats;  // read only while the runs page shows
		screen_badge_t      m_badge;
		ChamberBackdrop     m_backdrop;  // the picture of the selected category's chapter

		// the Board tab: the board asked for and its runs.
		bool                             m_board_shown{ };
		board_view_t                     m_board{ };
		speedrun::Boards                 m_speedrun;  // installed when the tab first shows
		speedrun::Boards::transport_fn_t m_board_transport{ };
		void*                            m_board_transport_context{ };
		speedrun::request_id_t           m_board_request{ speedrun::invalid_request };
		std::string                      m_board_category;  // the client category of m_runs or the request
		std::vector< speedrun::run_t >   m_runs;
		board_pages_t                    m_pages{ };
		board_window_t                   m_window{ };
		std::size_t                      m_window_count{ 1 };
		std::string                      m_user_data;
		std::string                      m_user_agent;

		// a run's demos, fetched on a thread of their own; m_fetch_done
		// hands the result over to the game thread.
		std::thread                  m_fetch;
		bool                         m_fetching{ };
		after_fetch_t                m_after{ };
		speedrun::run_t              m_fetch_run;
		run_demos::result_t          m_fetch_result;
		std::string                  m_fetch_root;  // the game's folder, for the watch's bounds
		const category_t*            m_fetch_category{ };
		std::vector< std::string >   m_fetch_paths;  // what Watch plays
		watch_bounds_t               m_fetch_bounds{ };
		run_demos::transport_fn_t    m_demo_transport{ };
		void*                        m_demo_transport_context{ };
		std::atomic_bool             m_fetch_done{ };
		std::atomic_bool             m_fetch_cancel{ };
		std::atomic< std::uint64_t > m_fetch_bytes{ };
		std::atomic< std::uint64_t > m_fetch_total{ };
		std::int32_t                 m_shown_percent{ -1 };
		boards::DemoWatch            m_watch;  // the run's demos in order, then back here
	};
}
