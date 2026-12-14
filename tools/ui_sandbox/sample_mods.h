#pragma once

#include "config.h"
#include "events.h"
#include "mod_loader.h"
#include "mods_screen.h"
#include "settings/settings_screen.h"
#include "ui.h"

#include <string>
#include <vector>

// ui_sandbox --mods: the Mods page in Settings over made-up mods, one in each
// state the page shows (loaded, off in Run mode, off, an error, a switch
// changed since the start), with switches in the sandbox's own config, two of
// them with settings (#1150). --mods <id> opens that mod's settings.
namespace p2sr::sandbox {
	class SampleMods {
	public:
		SampleMods( Ui& ui, Config& config, settings::SettingsScreen& settings );
		SampleMods( const SampleMods& )            = delete;
		SampleMods& operator=( const SampleMods& ) = delete;

		// the settings screen is installed already; this adds the page and
		// opens it, on a mod's settings when view names one.
		bool start( const std::string& view = { } );

	private:
		static std::vector< mods::mod_status_t > status( void* context );

		Ui&                               m_ui;
		Config&                           m_config;
		settings::SettingsScreen&         m_settings;
		Events                            m_events;
		std::vector< mods::mod_status_t > m_mods;
		mods::ModsScreen                  m_screen;
	};
}
