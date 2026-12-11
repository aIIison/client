#pragma once

#include "asset_mounts.h"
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
// collision file, one switched off, and as in Run mode, one approved and
// one not loaded as it isn't approved (#1013). Nothing mounts: the engine's
// mounts are a stand-in with no file system.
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
		AssetMounts               m_mounts;
		modpacks::Modpacks        m_modpacks;
		modpacks::ModpacksPage    m_page;
		// the approved list: HD portal gun as the sample writes it.
		std::string               m_hashes[ 3 ];
		modpacks::approved_file_t m_approved_files[ 3 ]{ };
		modpacks::approved_pack_t m_approved[ 2 ]{ };
	};
}
