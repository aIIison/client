#pragma once

#include "config.h"
#include "events.h"
#include "ui.h"
#include "viewsnaps/viewsnaps.h"
#include "settings/settings_screen.h"
#include "viewsnaps/viewsnaps_page.h"
#include "viewsnaps/viewsnaps_panel.h"

#include <string>

// ui_sandbox --viewsnaps: the viewsnap route editor's panel, or the Viewsnaps page, over the base routes, in Crazy
// Box in challenge mode (docs/viewsnaps-plan.md, V7). nothing arms here.
namespace p2sr::sandbox {
	class SampleViewsnaps {
	public:
		SampleViewsnaps( Ui& ui, Config& config, settings::SettingsScreen& settings );
		~SampleViewsnaps( );
		SampleViewsnaps( const SampleViewsnaps& )            = delete;
		SampleViewsnaps& operator=( const SampleViewsnaps& ) = delete;

		// clang-format off
		// adds the panel and shows the state:
		//   builtin: the map's base set, its first route open; edit: the set made the player's own by a recorded
		//   snap; long: that with the longest name a route takes; unread: the player's own file can't be read;
		//   reset: Reset to community asking to confirm; share: the Share panel's export side; import, import-own:
		//   its import side with someone's routes, over the base set or the player's own; record: a snap's start kept
		//   by Record snap; run: Run mode, where Record snap works too.
		//   page, page-revert, page-broken: the Viewsnaps page in Settings, over the base routes and a file of the
		//   player's own for the map (page-revert: asking before it is deleted; page-broken: two that can't be read).
		//   menu: no map loaded; left, collapsed: the panel on the left, or folded; empty: a map with no route.
		// clang-format on
		bool start( const std::string& state );

	private:
		// start's steps.
		void write_own_routes( );
		void write_broken_routes( );
		bool install_viewsnaps( );
		bool show_page( const std::string& state );
		bool show_panel( const std::string& state );
		void record_snap( );
		void preview_import( );
		bool open_named( const char* name );

		// the made-up game's answers to the viewsnaps.
		void toast( const char* text, bool warning );
		void where( settings::here_t& here, bool& challenge, std::string& category ) const;
		bool view( float& pitch, float& yaw ) const;

		Ui&                       m_ui;
		Config&                   m_config;
		settings::SettingsScreen& m_settings;
		std::string               m_user_folder;
		Events                    m_events;
		std::string               m_base_folder;
		std::string               m_map{ "sp_a3_crazy_box" };
		float                     m_pitch{ -89.0f };
		float                     m_yaw{ 90.0f };
		settings::HeldValues      m_held;  // holds nothing: no game
		viewsnaps::Viewsnaps      m_viewsnaps;
		viewsnaps::ViewsnapsPanel m_page;
		viewsnaps::ViewsnapsPage  m_settings_page;
	};
}
