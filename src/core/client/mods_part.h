#pragma once

#include "client.h"
#include "mod_loader.h"
#include "modpacks/modpacks.h"
#include "modpacks/modpacks_page.h"
#include "mods_screen.h"

namespace p2sr {

	// native mods and modpacks, and their page in Settings.
	struct ModsPart {
		explicit ModsPart( Client* client ) : m_client( client ) {
		}

		// -- the install steps, in the order Client runs them --

		void install_modpacks( );
		void install_mods( );  // last of the features, so mods see every client setting and HUD element
		void install_page( );
		void add_commands( );

		// -- the mods --

		mods::mod_services_t mod_services( );
		void                 tell_failed_mods( );

		// -- the modpacks --

		void        install_modpacks_list( );
		void        modpacks_changed( );
		const char* modpacks_off_reason( ) const;  // null while they are on

		Client* m_client{ };

		// native mods from <user data>/mods.
		mods::ModLoader  m_mods;
		mods::ModsScreen m_mods_screen;

		// modpacks from <user data>/modpacks, mounted through the engine bridge in Practice mode.
		modpacks::Modpacks     m_modpacks;
		modpacks::ModpacksPage m_modpacks_page;
	};

	// a callback that calls the mods: mods_callback< &ModsPart::modpacks_changed >.
	template < auto... path >
	inline constexpr auto mods_callback = member_callback< &Client::mods, path... >;

}
