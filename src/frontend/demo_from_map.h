#pragma once

#include "component.h"
#include "console_commands.h"
#include "events.h"
#include "menu_start.h"

namespace p2sr {

	// the game's own `playdemo`, run while a map plays, stops the demo at once or ends the game: its server still runs
	// in that frame (docs/re/demo_playback.md). so this wraps the command, leaves the map first and plays the demo at
	// the menu. from the menu, and over another demo, it goes through unchanged. game thread only.
	class DemoFromMap : public SelfAdding< DemoFromMap, Component > {
	public:
		DemoFromMap( );

		void first_frame( ) override;
		void remove( ) override;

	private:
		static DemoFromMap* m_instance;
		static void         playdemo( const sdk::CCommand& command );

		// whether the map is being left for this call's demo.
		bool leave_for( const sdk::CCommand& command );

		// only while a demo waits for the menu.
		void on_leaving( const frame_event_t& event );

		CommandWrap m_playdemo;
		MenuStart   m_start;  // the demo that waits
	};

}
