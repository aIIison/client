#pragma once

#include "config.h"
#include "events.h"
#include "sample_game_options.h"
#include "import/sar_import_screen.h"
#include "ui.h"

#include <string>

// ui_sandbox --sar-import: Settings at its Import section with the SAR setup import's review over it. the review
// reads cfg files written once to a "sar import" folder under the system's temp folder. Apply only says what it
// would do; Add file opens the system's picker.
namespace p2sr::sandbox {
	class SampleSarImport {
	public:
		SampleSarImport( Ui& ui, Config& config, SampleGameOptions& options );
		SampleSarImport( const SampleSarImport& )            = delete;
		SampleSarImport& operator=( const SampleSarImport& ) = delete;

		// with the settings screen and the game options pages installed: opens the review over srconfigs (the tests'
		// copy) and a big hand-made setup, or over an empty folder or a file that changes nothing (empty, nothing).
		// expanded opens every file and section, off switches a few lines off, search searches for query.
		bool start( const std::string& state, const std::string& query );

	private:
		// start's steps.
		bool open_review( );
		void show_state( const std::string& state, const std::string& query );
		void expand_all( );
		void switch_some_off( );

		// the review's sources.
		std::string                           folder( ) const;
		std::vector< sar_import::cfg_file_t > find_files( ) const;
		sar_import::plan_t                    plan( const std::vector< sar_import::cfg_file_t >& files );

		Ui&                         m_ui;
		Config&                     m_config;
		SampleGameOptions&          m_options;
		Events                      m_events;
		sar_import::SarImportScreen m_screen;
		std::string                 m_folder;
	};
}
