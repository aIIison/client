#pragma once

#include "config.h"
#include "events.h"
#include "mod_loader.h"
#include "mods_screen.h"
#include "modpacks/modpacks_page.h"
#include "settings/settings_screen.h"
#include "ui.h"

#include <string>
#include <vector>

// ui_sandbox --mods: Mods & modpacks in Settings over made-up mods, one in each state the page shows, with switches
// in the sandbox's own config, two of them with settings.
namespace p2sr::sandbox {
	class SampleMods {
	public:
		SampleMods( Ui& ui, Config& config, settings::SettingsScreen& settings, modpacks::ModpacksPage& modpacks );
		SampleMods( const SampleMods& )            = delete;
		SampleMods& operator=( const SampleMods& ) = delete;

		// the settings screen is installed already; this adds the page and
		// opens it, on a mod's settings when view names one.
		bool start( const std::string& view = { } );

	private:
		// start's steps.
		void add_sample_mods( );
		void add_sample_mod_settings( );
		bool install_screen( );

		// the screen's sources.
		std::vector< mods::mod_status_t > status( ) const;
		bool                              quit( );

		Ui&                               m_ui;
		Config&                           m_config;
		settings::SettingsScreen&         m_settings;
		modpacks::ModpacksPage&           m_modpacks;
		Events                            m_events;
		std::vector< mods::mod_status_t > m_mods;
		mods::ModsScreen                  m_screen;
	};
}
