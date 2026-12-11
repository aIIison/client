#pragma once

#include "config.h"
#include "custom_actions/custom_actions.h"
#include "custom_actions/custom_actions_page.h"
#include "sample_game_options.h"
#include "settings/settings_screen.h"
#include "ui.h"

#include <string>

// ui_sandbox --custom-actions [list | editor | controls] (#1061): the Custom
// actions page over three made-up actions, two of them on keys of the
// made-up game: the list; the step editor on one of them, with its step
// search open and a second game action refused; or the Controls page at
// its Custom actions section. Keys do nothing here: the steps go nowhere.
namespace p2sr::sandbox {
	class SampleCustomActions {
	public:
		SampleCustomActions( Ui& ui, Config& config, settings::SettingsScreen& settings, SampleGameOptions& options );
		SampleCustomActions( const SampleCustomActions& )            = delete;
		SampleCustomActions& operator=( const SampleCustomActions& ) = delete;

		// the actions and their keys, before the game options pages start,
		// so Controls lists them. false when the config refused them.
		bool prepare( );

		// adds the page, after the game options pages, and shows the state.
		bool start( const std::string& state );

	private:
		Ui&                               m_ui;
		Config&                           m_config;
		settings::SettingsScreen&         m_settings;
		SampleGameOptions&                m_options;
		custom_actions::CustomActions     m_actions;
		custom_actions::CustomActionsPage m_page;
	};
}
