#pragma once

#include "config.h"
#include "events.h"
#include "game_state.h"
#include "modpacks/modpacks.h"
#include "modpacks/modpacks_page.h"
#include "settings/settings_screen.h"
#include "ui.h"

#include <string>

// ui_sandbox --modpacks: the Modpacks page in Settings over made-up modpacks
// in a "user data" folder under the current folder (written once, so the
// page names no real path): three in the load order, one refused for a
// collision file, one switched off. Nothing mounts: there is no engine.
namespace p2sr::sandbox {
	class SampleModpacks {
	public:
		SampleModpacks( Ui& ui, Config& config, settings::SettingsScreen& settings );
		SampleModpacks( const SampleModpacks& )            = delete;
		SampleModpacks& operator=( const SampleModpacks& ) = delete;

		// the settings screen is installed already; this adds the page and opens it.
		bool start( );

		// each sandbox frame: the folders' scan comes back on a frame.
		void frame( );

	private:
		Ui&                       m_ui;
		Config&                   m_config;
		settings::SettingsScreen& m_settings;
		Events                    m_events;
		game_state_t              m_state{ };
		modpacks::Modpacks        m_modpacks;
		modpacks::ModpacksPage    m_page;
	};
}
