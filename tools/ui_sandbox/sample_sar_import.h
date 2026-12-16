#pragma once

#include "config.h"
#include "sample_game_options.h"
#include "sar_import/sar_import_screen.h"
#include "ui.h"

#include <string>

// ui_sandbox --sar-import [empty | expanded | off | search <text>] (#1243,
// #1254): Settings at its Import section with the SAR setup import's review
// over it. The review reads cfg files written once to a "sar import" folder
// under the system's temp folder: srconfigs (the tests' copy of it) and a
// big hand-made autoexec with toggles, a hold, a value switch, a scroll
// redirect, a challenge mode only bind, a trigger set and map rules, which
// runs a chain of files three deep, and two files run by hand. empty reads
// an empty folder; expanded opens every file and section, off switches a few
// lines off, search runs the search for text. Apply only says what it would
// do; Add file opens the system's picker.
namespace p2sr::sandbox {
	class SampleSarImport {
	public:
		SampleSarImport( Ui& ui, Config& config, SampleGameOptions& options );
		SampleSarImport( const SampleSarImport& )            = delete;
		SampleSarImport& operator=( const SampleSarImport& ) = delete;

		// the settings screen and the game options pages are installed
		// already; this opens the review.
		bool start( const std::string& state, const std::string& query );

	private:
		Ui&                         m_ui;
		Config&                     m_config;
		SampleGameOptions&          m_options;
		sar_import::SarImportScreen m_screen;
		std::string                 m_folder;
	};
}
