#pragma once

#include "config.h"
#include "load_rules/load_rules.h"
#include "load_rules/load_rules_page.h"
#include "sample_game_options.h"
#include "settings/settings_screen.h"
#include "ui.h"

#include <string>

// ui_sandbox --load-rules [list | editor | choice | category | maps | new]
// (#1245): the Load rules page over five made-up rules, in Run mode: the
// list; the editor on the first rule; a choice rule with its value's
// dropdown open; a category rule with the category's dropdown open; the
// first rule's map search on chapter 5; or New rule's setting search, after
// a Practice mode only setting was picked and refused. Nothing loads here:
// the rules set nothing.
namespace p2sr::sandbox {
	class SampleLoadRules {
	public:
		SampleLoadRules( Ui& ui, Config& config, settings::SettingsScreen& settings, SampleGameOptions& options );
		SampleLoadRules( const SampleLoadRules& )            = delete;
		SampleLoadRules& operator=( const SampleLoadRules& ) = delete;

		// the rules, then the page, after the game options pages, at the state.
		bool start( const std::string& state );

	private:
		Ui&                       m_ui;
		Config&                   m_config;
		settings::SettingsScreen& m_settings;
		SampleGameOptions&        m_options;
		load_rules::LoadRules     m_rules;
		load_rules::LoadRulesPage m_page;
	};
}
