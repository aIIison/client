#pragma once

#include "config.h"
#include "sample_game_options.h"
#include "sar_import/sar_import_screen.h"
#include "ui.h"

#include <string>

// ui_sandbox --sar-import [empty] (#1243): Settings at its Import section
// with the SAR setup import's review over it. The review reads made-up cfg
// files written once to a "sar import" folder under the system's temp
// folder: a hand-made autoexec with toggles, a hold, a value switch, a scroll
// redirect, a challenge mode only bind, a trigger set and a map rule, and a
// file run by hand; empty reads an empty folder. Apply only says what it
// would do; Add file opens the system's picker.
namespace p2sr::sandbox {
	class SampleSarImport {
	public:
		SampleSarImport( Ui& ui, Config& config, SampleGameOptions& options );
		SampleSarImport( const SampleSarImport& )            = delete;
		SampleSarImport& operator=( const SampleSarImport& ) = delete;

		// the settings screen and the game options pages are installed
		// already; this opens the review.
		bool start( bool empty );

	private:
		Ui&                         m_ui;
		Config&                     m_config;
		SampleGameOptions&          m_options;
		sar_import::SarImportScreen m_screen;
		std::string                 m_folder;
	};
}
