#pragma once

#include "config.h"
#include "events.h"
#include "fullgame_screen/fullgame_screen.h"
#include "store.h"
#include "ui.h"

#include <string>

// ui_sandbox --fullgame-menu: the Fullgame screen over a throwaway store and
// save folders (in a temp folder, deleted on exit) with a few Single Player
// runs split by chapter, a Container Ride save, and the player's own Vault
// save in the game's save folder for Use your save to copy in. Play,
// Practice, Make one and Continue say what the game would do.
namespace p2sr::sandbox {
	class SampleFullgameMenu {
	public:
		explicit SampleFullgameMenu( Ui& ui );
		~SampleFullgameMenu( );
		SampleFullgameMenu( const SampleFullgameMenu& )            = delete;
		SampleFullgameMenu& operator=( const SampleFullgameMenu& ) = delete;

		// badge: the --badge state the tag shows.
		bool start( const std::string& badge );

	private:
		static bool start_map( void* context, const char* map, bool practice );
		static bool load( void* context, const char* save, bool practice );
		static bool save( void* context, const char* save );

		Ui&                      m_ui;
		Config                   m_config;
		Store                    m_store;
		Events                   m_events;
		fullgame::FullgameScreen m_screen;
		std::string              m_folder;
		std::string              m_saves;
		std::string              m_run_saves;
	};
}
