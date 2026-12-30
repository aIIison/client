#include "bridge/engine_bridge.h"
#include "client.h"
#include "client_callbacks.h"
#include "console.h"
#include "menus/game_menu.h"
#include "mods_screen.h"
#include "settings/open_settings.h"

#include <string>

// what the Mods & modpacks page asks of the client, and its console command.
namespace p2sr::mods {
	namespace {
		// the page over whatever shows, for the game test that clicks its switch.
		void page_command( const sdk::CCommand& ) {
			if( !g_client.get< ModsScreen >( ).open( ) )
				console_print( "[p2sr] modpacks: the Mods & modpacks page isn't there\n" );
		}
	}

	void ModsScreen::install( ) {
		const std::string mods_folder = client( ).user_data( ) + "/mods";
		mods_sources_t    sources{ };

		// what the page works with.
		sources.m_ui        = &ui( );
		sources.m_config    = &config( );
		sources.m_events    = &events( );
		sources.m_settings  = &get< settings::OpenSettings >( ).screen( );
		sources.m_folder    = mods_folder.c_str( );
		sources.m_safe_mode = client( ).safe_mode( );

		// the mods and modpacks it lists.
		sources.m_status   = member_callback< &ModLoader::mods >;
		sources.m_context  = &get< ModLoader >( );
		sources.m_modpacks = &get< modpacks::ModpacksPage >( );

		// a mod's switch applies at the next start, so the page offers to quit.
		sources.m_quit         = component_callback< &menu::GameMenu::quit_game >;
		sources.m_quit_context = &client( );

		if( !install( sources ) )
			fail( "the UI refused its document or data" );
	}

	void ModsScreen::first_frame( ) {
		game( ).add_command( "p2sr_modpacks_page", "Open the Mods & modpacks page.", &page_command );
	}
}
