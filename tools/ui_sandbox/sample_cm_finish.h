#pragma once

#include "cm/cm_finish_screen.h"
#include "events.h"
#include "game_state.h"
#include "sample_cm.h"
#include "ui.h"

#include <string>

// ui_sandbox --cm-finish [pb|slower|noboard|cheated|unguarded|guest|partner]: the
// run-finished screen (#326, #1078) over a finished Portal Gun, with the
// sample chambers' times and boards. pb (the default) is a new PB with two
// new golds and the boards known; slower is behind the PB, so its time only
// shows where it would rank; noboard has no board data, and the board column
// says why; cheated is a faster run that isn't saved; unguarded is the
// same where the game's upload couldn't be blocked; guest is a coop guest's
// Doors; partner is the host's Doors with a recorded partner that waited
// 12 s (#974). Every button says what the game would do; a closed panel opens
// again after a moment.
namespace p2sr::sandbox {
	class SampleCmFinish {
	public:
		explicit SampleCmFinish( Ui& ui );
		~SampleCmFinish( );
		SampleCmFinish( const SampleCmFinish& )            = delete;
		SampleCmFinish& operator=( const SampleCmFinish& ) = delete;

		bool start( const std::string& state );

		// once per frame: a closed panel opens again after about a second.
		void frame( );

	private:
		static bool say( void* context, const char* text );

		Ui&                m_ui;
		Events             m_events;
		game_state_t       m_state{ };
		SampleChambers     m_chambers;
		cm::CmFinishScreen m_screen;
		cm::finish_view_t  m_view{ };
		bool               m_can_watch{ };  // a coop guest's demo isn't shown as recorded
		int                m_closed_frames{ };
	};
}
