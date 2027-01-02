#pragma once

#include "../../tests/fake_game/fake_game.h"
#include "client.h"
#include "sample_workshop.h"
#include "workshop/workshop_finish.h"
#include "workshop/workshop_run.h"

#include <string>

// ui_sandbox --workshop-finish: the panel at a workshop map's end. every button says what the game would do; a closed
// panel opens again after a moment.
namespace p2sr::sandbox {
	class SampleWorkshopFinish {
	public:
		// page: what a map has to be started from for a next one.
		SampleWorkshopFinish( Client& client, tests::FakeGame& game, SampleWorkshop& page );
		~SampleWorkshopFinish( );
		SampleWorkshopFinish( const SampleWorkshopFinish& )            = delete;
		SampleWorkshopFinish& operator=( const SampleWorkshopFinish& ) = delete;

		// the states: pb (the default) and slower: against a PB. first: without one. cheated and save: an attempt that
		// isn't kept. long: a long map name. black: nothing to go on with. next: with a map to go on to. away: that one isn't
		// on this PC.
		bool start( const std::string& state );

		// once per frame: a closed panel opens again after about a second.
		void frame( );

	private:
		Client&                 m_client;
		tests::FakeGame&        m_game;
		SampleWorkshop&         m_page;
		workshop::FinishScreen& m_screen;
		workshop::result_t      m_result{ };
		int                     m_closed_frames{ };
	};
}
