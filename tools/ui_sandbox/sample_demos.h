#pragma once

#include "demos_screen/demos_screen.h"
#include "events.h"
#include "game_state.h"
#include "store.h"
#include "ui.h"

#include <string>

// ui_sandbox --demos: the Demos screen over a throwaway store and demos
// folder (in a temp folder, deleted on exit) with a dozen demos of a few
// chambers, PBs among them and one whose file is gone. Play and Open folder
// say what the game would do; Delete really deletes in the temp folder.
namespace p2sr::sandbox {
	class SampleDemos {
	public:
		explicit SampleDemos( Ui& ui );
		~SampleDemos( );
		SampleDemos( const SampleDemos& )            = delete;
		SampleDemos& operator=( const SampleDemos& ) = delete;

		// badge: the --badge state the tag shows.
		bool start( const std::string& badge );

		// the screen's frame, as the game sends it at the menu: the backdrop
		// fades and the card's verification lines are read (#878).
		void frame( );

	private:
		static bool play( void* context, const char* path, const char* title );
		static bool erase( void* context, const char* file );
		static bool open_folder( void* context, const char* folder );

		Ui&                m_ui;
		Store              m_store;
		Events             m_events;
		game_state_t       m_state{ };
		demos::DemosScreen m_screen;
		std::string        m_folder;
		std::string        m_demos_folder;
	};
}
