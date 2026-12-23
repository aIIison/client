#pragma once

#include "client.h"
#include "mod_loader.h"
#include "modpacks/modpacks.h"
#include "modpacks/modpacks_page.h"
#include "mods_screen.h"

namespace p2sr {

	// native mods and modpacks, and their pages in Settings.
	struct ModsPart {
		explicit ModsPart( Client* client ) : m_client( client ) {
		}

		// the install steps, in the order Client runs them. the mods start last
		// of the features, so they see every client setting and HUD element.
		void install_modpacks( );
		void install_mods( );
		void install_page( );
		void install_modpacks_page( );
		void add_commands( );

		Client* m_client{ };

		mods::ModLoader  m_mods;  // from <user data>/mods
		mods::ModsScreen m_mods_screen;

		// modpacks from <user data>/modpacks, mounted through the engine bridge in Practice mode.
		modpacks::Modpacks     m_modpacks;
		modpacks::ModpacksPage m_modpacks_page;
	};

}
