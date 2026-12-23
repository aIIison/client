#pragma once

#include "config.h"
#include "console/console.h"
#include "console_log.h"
#include "events.h"
#include "game_state.h"
#include "ui.h"

#include <string>

// ui_sandbox --console: the client's console, a bar at the top over a stand-in for the game's frame, showing
// made-up game output. typed commands echo and answer as the game's console would, for the few the sample knows.
namespace p2sr::sandbox {
	class SampleConsole {
	public:
		explicit SampleConsole( Ui& ui );
		~SampleConsole( );
		SampleConsole( const SampleConsole& )            = delete;
		SampleConsole& operator=( const SampleConsole& ) = delete;

		// the states:
		// clang-format off
		// output:      the output alone.
		// complete:    the start of a variable is typed, so the completions show.
		// search:      the output is filtered.
		// select:      part of the output and of a typed line is selected.
		// drag:        the same through the UI's own input; prints what got selected.
		// tall, short: the bottom edge is dragged past its limits; prints the height left.
		// hover:       the mouse rests on that edge.
		// clang-format on
		bool start( const std::string& state );

		// once per frame: the console's frame, and now and then a new line.
		void frame( );

	private:
		bool        install_console( );
		void        show_state( const std::string& state );
		ConsoleLog* log( );
		void        run( const char* line );
		void        drag( );
		void        edge( );

		enum class edge_t : std::uint8_t {
			none,
			tall,
			low,
			hover,
		};

		Ui&              m_ui;
		Events           m_events;
		Config           m_config;
		game_state_t     m_state{ };
		ConsoleLog       m_log;
		console::Console m_console;
		std::uint32_t    m_frames{ };
		bool             m_drag{ };  // --console drag
		edge_t           m_edge{ edge_t::none };
	};
}
