#include "demos_screen.h"

#include "boards/playback.h"
#include "bridge/engine_bridge.h"
#include "client.h"
#include "client/part_callbacks.h"
#include "console.h"
#include "demos.h"
#include "shell.h"
#include "workshop/local_maps.h"

// what the Demos screen asks of the client: playing and deleting a demo, and its command.
namespace p2sr::demos {
	namespace {
		bool open_in_explorer( void*, const char* folder ) {
			return os::open_folder( folder );
		}

		// p2sr_demos_play <file>: the screen's Play, for one demo of the index.
		void play_command( const sdk::CCommand& command ) {
			const char* file   = command.Arg( 1 );
			const bool  played = g_client.get< DemosScreen >( ).play_file( file );

			console_print( played ? "[p2sr] demos screen: playing %s\n" : "[p2sr] demos screen: %s couldn't play\n",
			               file );
		}
	}

	void DemosScreen::install( ) {
		sources_t sources{ };
		sources.m_folder = get< Demos >( ).folder( ).c_str( );
		sources.m_names  = get< workshop::LocalMaps >( ).names( );

		// its buttons.
		sources.m_actions.m_context      = &client( );
		sources.m_actions.m_play         = component_callback< &boards::PlaybackControls::play >;
		sources.m_actions.m_play_problem = engine_callback< &EngineBridge::demo_problem >;
		sources.m_actions.m_delete       = component_callback< &Demos::delete_demo >;
		sources.m_actions.m_open_folder  = &open_in_explorer;

		install( sources );
	}

	void DemosScreen::first_frame( ) {
		game( ).add_command( "p2sr_demos_play", "Play a recorded demo through the Demos screen: p2sr_demos_play <file>.",
		                     &play_command );
	}
}
