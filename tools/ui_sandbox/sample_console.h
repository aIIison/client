#pragma once

#include "config.h"
#include "console/console.h"
#include "console_log.h"
#include "events.h"
#include "game_state.h"
#include "ui.h"

#include <string>

// ui_sandbox --console [output|complete|search|select|drag]: the client's console,
// a bar at the top over a stand-in for the game's frame, showing made-up
// game output, coloured and developer lines among it. complete types the
// start of a variable so the completions show; search filters the output;
// select selects part of the output across lines and part of a typed line;
// drag does the same through the mouse, feeding a drag into the UI's own
// input (never the desktop's), and prints what got selected. Typed commands echo and answer as the game's console would, for the few
// variables the sample knows.
namespace p2sr::sandbox {
	class SampleConsole {
	public:
		explicit SampleConsole( Ui& ui );
		~SampleConsole( );
		SampleConsole( const SampleConsole& )            = delete;
		SampleConsole& operator=( const SampleConsole& ) = delete;

		bool start( const std::string& state );

		// once per frame: the console's frame, and now and then a new line.
		void frame( );

	private:
		static void run( void* context, const char* line );
		void        drag( );

		Ui&              m_ui;
		Events           m_events;
		Config           m_config;
		game_state_t     m_state{ };
		ConsoleLog       m_log;
		console::Console m_console;
		std::uint32_t    m_frames{ };
		bool             m_drag{ };  // --console drag
	};
}
