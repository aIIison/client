#pragma once

#include "config.h"
#include "events.h"
#include "fullgame_screen/fullgame_screen.h"
#include "game_state.h"
#include "http.h"
#include "livesplit_import/livesplit_import.h"
#include "store.h"
#include "ui.h"

#include <string>

// ui_sandbox --fullgame-menu: the Fullgame screen over a throwaway store and
// save folders (in a temp folder, deleted on exit) with a few Single Player
// runs split by chapter and a Container Ride save but no Vault save. Play,
// Practice and Continue say what the game would do. Its resets reached a
// few chapters each, which the runs page's stats show in their reset map (#614).
// --fullgame-menu livesplit opens the LiveSplit import's review over two
// made-up splits files with their histories instead (livesplit-one: the
// first only; livesplit-start: before a file is in it); imported shows the
// screen's runs page and its stats after Import (#1244, #1255). --fullgame-menu board
// shows the Board tab on Cooperative: All Main Courses, board-sp on Single
// Player (No SLA), with speedrun.com's recorded answers from
// tests/fixtures/speedrun; board-download is the coop board with a run's
// demos downloading (#1426). board-long, board-more and board-more-failed
// page through a made-up Single Player board of long_board_runs runs (#1510):
// scrolled to its end with every page in, with the second page loading for
// three seconds, and with it failed.
namespace p2sr::sandbox {
	class SampleFullgameMenu {
	public:
		explicit SampleFullgameMenu( Ui& ui );
		~SampleFullgameMenu( );
		SampleFullgameMenu( const SampleFullgameMenu& )            = delete;
		SampleFullgameMenu& operator=( const SampleFullgameMenu& ) = delete;

		// badge: the --badge state the tag shows; stats: "stats" gives the
		// runs page its stats, "many" with 1000 attempts; "livesplit" and
		// "livesplit", "livesplit-one", "livesplit-start" and "imported" the
		// LiveSplit import; empty: none of them.
		bool start( const std::string& badge, const std::string& stats );

		// the screen's frame, as the game sends it: the board's pages come in.
		void frame( );

	private:
		static bool start_map( void* context, const char* map, bool practice );
		static bool load( void* context, const char* save, bool practice );
		bool        add_runs( const std::string& stats );
		bool        start_import( const std::string& stage );
		bool        start_board( const std::string& stage );

		// speedrun.com's answers from the test fixtures, or the made-up long
		// board's pages; a demo download that stays at 45% until it is
		// cancelled.
		static os::http_response_t board_answer( void* context, const os::http_request_t& request );
		static os::http_response_t demo_answer( void* context, const os::http_request_t& request );

		Ui&                               m_ui;
		Config                            m_config;
		Store                             m_store;
		Events                            m_events;
		fullgame::FullgameScreen          m_screen;
		livesplit_import::LivesplitImport m_import;
		std::string                       m_folder;
		std::string                       m_saves;
		std::string                       m_run_saves;
		std::string                       m_stage;  // the --fullgame-menu stage
		game_state_t                      m_state{ };
	};
}
