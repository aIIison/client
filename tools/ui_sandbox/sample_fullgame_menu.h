#pragma once

#include "config.h"
#include "events.h"
#include "fullgame/fullgame_screen.h"
#include "game_state.h"
#include "http.h"
#include "import/livesplit_import.h"
#include "store.h"
#include "ui.h"

#include <string>

// ui_sandbox --fullgame-menu: the Fullgame screen over a throwaway store and save folders (in a temp folder, deleted
// on exit) with a few Single Player runs split by chapter. Play, Practice and Continue say what the game would do.
namespace p2sr::sandbox {
	class SampleFullgameMenu {
	public:
		explicit SampleFullgameMenu( Ui& ui );
		~SampleFullgameMenu( );
		SampleFullgameMenu( const SampleFullgameMenu& )            = delete;
		SampleFullgameMenu& operator=( const SampleFullgameMenu& ) = delete;

		// clang-format off
		// the stages:
		//   livesplit: the LiveSplit import's review over two made-up splits files with histories; livesplit-one:
		//     the first only; livesplit-start: before a file is in it; imported: the runs page after Import.
		//   board: the Board tab on Cooperative: All Main Courses; board-sp: on Single Player (No SLA), with
		//     speedrun.com's recorded answers from tests/fixtures/speedrun; board-download: a run's demos downloading.
		//   board-long, board-more, board-more-failed: a made-up Single Player board of long_board_runs runs,
		//     scrolled to its end with every page in, with the second page loading for 3 s, and with it failed.
		// badge: the --badge state the tag shows; stats: "stats" gives the runs page its stats, "many" with 1000
		// attempts; "livesplit", "livesplit-one", "livesplit-start" and "imported" the LiveSplit import; empty: none.
		// clang-format on
		bool start( const std::string& badge, const std::string& stats );

		// the screen's frame, as the game sends it: the board's pages come in.
		void frame( );

	private:
		// start's steps.
		void make_folders( );
		void add_settings( );
		bool install_screen( );
		bool add_runs( const std::string& stats );
		void record_reset( const fullgame::category_t& category, const char* key, std::size_t chapters );
		void record_run( const fullgame::category_t& category, const char* key, const double ( &offsets )[ 9 ],
		                 std::int64_t started_at );
		void wait_for_attempts( const char* map, const char* category, std::uint32_t attempts );

		// the LiveSplit stages.
		bool start_import( const std::string& stage );
		bool review_files( bool both );
		bool show_imported( );

		// the board stages.
		bool start_board( const std::string& stage );
		void board_frame( std::uint64_t frame );
		void page_through( const std::string& stage );
		bool start_download( );

		// the screen's actions say what the game would do.
		bool say( const char* format, const char* name );
		bool start_map( const char* map, bool practice );
		bool load( const char* save, bool practice );
		bool resume( const char* save );

		// speedrun.com's answers from the test fixtures, or the made-up long
		// board's pages; a demo download that stays at 45% until it is
		// cancelled.
		os::http_response_t        board_answer( const os::http_request_t& request );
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
