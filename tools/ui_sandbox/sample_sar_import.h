#pragma once

#include "../../tests/fake_game/fake_game.h"
#include "client.h"
#include "game_options/remembered_cvar.h"
#include "import/sar_import_screen.h"

#include <string>

// ui_sandbox --sar-import: Settings at its Import section with the SAR setup import's review over it. the review
// reads cfg files written once to a "sar import" folder under the system's temp folder. Apply changes the sandbox's
// own client; Add file opens the system's picker.
namespace p2sr::sandbox {
	class SampleSarImport {
	public:
		SampleSarImport( Client& client, tests::FakeGame& game );
		SampleSarImport( const SampleSarImport& )            = delete;
		SampleSarImport& operator=( const SampleSarImport& ) = delete;

		// opens the review over srconfigs (the tests' copy) and a big hand-made setup, over Settings. the states:
		// empty (no file), nothing (a file that changes nothing), expanded (every file and section open), off (a few
		// lines off), search (for query) and aliases (all of them).
		bool start( const std::string& state, const std::string& query );

	private:
		// start's steps.
		bool open_review( const std::string& folder );
		void show_state( const std::string& state, const std::string& query );
		void expand_all( );
		void switch_some_off( );

		Client&                      m_client;
		tests::FakeGame&             m_game;
		sar_import::SarImportScreen& m_screen;
		game_options::RememberedCvar m_fps_cap;  // the kept setting, which can change by place
	};
}
