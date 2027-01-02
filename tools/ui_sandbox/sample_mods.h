#pragma once

#include "client.h"
#include "config.h"
#include "mod_loader.h"
#include "mods_screen.h"

#include <string>
#include <vector>

// ui_sandbox --mods: Mods & modpacks in Settings over made-up mods, one in each state the page shows, with switches
// in the sandbox's own config, two of them with settings.
namespace p2sr::sandbox {
	class SampleMods {
	public:
		explicit SampleMods( Client& client );
		SampleMods( const SampleMods& )            = delete;
		SampleMods& operator=( const SampleMods& ) = delete;

		// the settings screen is installed already; this adds the page and
		// opens it, on a mod's settings when view names one.
		bool start( const std::string& view = { } );

	private:
		// start's steps.
		void add_sample_mods( );
		void add_sample_mod_settings( );

		Config&                            m_config;
		mods::ModLoader&                   m_loader;
		mods::ModsScreen&                  m_screen;
		std::vector< mods::mod_status_t >& m_mods;  // what the loader says of the mods it didn't load: here of them all
	};
}
