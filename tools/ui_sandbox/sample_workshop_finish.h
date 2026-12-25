#pragma once

#include "events.h"
#include "game_state.h"
#include "ui.h"
#include "workshop/workshop_finish.h"

#include <string>

// ui_sandbox --workshop-finish: the panel at a workshop map's end. every button says what the game would do; a closed
// panel opens again after a moment.
namespace p2sr::sandbox {
	class SampleWorkshopFinish {
	public:
		explicit SampleWorkshopFinish( Ui& ui );
		~SampleWorkshopFinish( );
		SampleWorkshopFinish( const SampleWorkshopFinish& )            = delete;
		SampleWorkshopFinish& operator=( const SampleWorkshopFinish& ) = delete;

		// the states: pb (the default) and slower: against a PB. first: without one. cheated and save: an attempt that
		// isn't kept. long: a long map name. black: nothing to go on with. next: with a map to go on to.
		bool start( const std::string& state );

		// once per frame: a closed panel opens again after about a second.
		void frame( );

	private:
		static bool say( void* context, const char* text );

		Ui&                    m_ui;
		Events                 m_events;
		game_state_t           m_state{ };
		workshop::result_t     m_result{ };
		workshop::FinishScreen m_screen;
		int                    m_closed_frames{ };
	};
}
