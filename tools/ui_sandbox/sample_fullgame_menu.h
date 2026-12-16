#pragma once

#include "config.h"
#include "events.h"
#include "fullgame_screen/fullgame_screen.h"
#include "livesplit_import/livesplit_import.h"
#include "store.h"
#include "ui.h"

#include <string>

// ui_sandbox --fullgame-menu: the Fullgame screen over a throwaway store and
// save folders (in a temp folder, deleted on exit) with a few Single Player
// runs split by chapter and a Container Ride save but no Vault save. Play,
// Practice and Continue say what the game would do. Its resets reached a
// few chapters each, which the stats card's reset map shows (#614).
// --fullgame-menu livesplit opens the LiveSplit import's review over two
// made-up splits files with their histories instead (livesplit-one: the
// first only; livesplit-start: before a file is in it); imported shows the
// screen's stats card after Import (#1244, #1255).
namespace p2sr::sandbox {
	class SampleFullgameMenu {
	public:
		explicit SampleFullgameMenu( Ui& ui );
		~SampleFullgameMenu( );
		SampleFullgameMenu( const SampleFullgameMenu& )            = delete;
		SampleFullgameMenu& operator=( const SampleFullgameMenu& ) = delete;

		// badge: the --badge state the tag shows; stats: "stats" opens the
		// stats card, "many" too with 1000 attempts; "livesplit" and
		// "livesplit", "livesplit-one", "livesplit-start" and "imported" the
		// LiveSplit import; empty: none of them.
		bool start( const std::string& badge, const std::string& stats );

	private:
		static bool start_map( void* context, const char* map, bool practice );
		static bool load( void* context, const char* save, bool practice );
		bool        add_runs( const std::string& stats );
		bool        start_import( const std::string& stage );

		Ui&                               m_ui;
		Config                            m_config;
		Store                             m_store;
		Events                            m_events;
		fullgame::FullgameScreen          m_screen;
		livesplit_import::LivesplitImport m_import;
		std::string                       m_folder;
		std::string                       m_saves;
		std::string                       m_run_saves;
	};
}
