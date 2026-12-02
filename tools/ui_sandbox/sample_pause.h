#pragma once

#include "events.h"
#include "game_state.h"
#include "pause/pause_screen.h"
#include "sample_cm.h"
#include "ui.h"

#include <string>

// ui_sandbox --pause: the pause menu over a challenge mode chamber (Portal
// Carousel). Every entry says what the game would do; Resume and Exit to
// menu open the menu again after a moment, so it stays on screen. Select
// chamber lists the single player chambers, with the sample chambers'
// panel (sample_cm.h) beside them, and says which would load.
namespace p2sr::sandbox {
	class SamplePause {
	public:
		explicit SamplePause( Ui& ui );
		~SamplePause( );
		SamplePause( const SamplePause& )            = delete;
		SamplePause& operator=( const SamplePause& ) = delete;

		// badge: the --badge state the tag shows.
		bool start( const std::string& badge );

		// once per frame: a closed menu opens again after about a second.
		void frame( );

	private:
		static void say( void* context, const char* text );

		Ui&                m_ui;
		Events             m_events;
		game_state_t       m_state{ };
		SampleChambers     m_chambers;  // the chamber list's PBs and the panel's boards
		pause::PauseScreen m_screen;
		run_mode_t         m_mode{ run_mode_t::run };
		std::string        m_badge;
		int                m_closed_frames{ };
	};
}
