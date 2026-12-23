#pragma once

#include "client.h"
#include "import/livesplit_import.h"
#include "import/sar_import_screen.h"

#include <string>
#include <vector>

namespace p2sr {

	// Settings > General > Import: the SAR setup and LiveSplit imports.
	struct ImportPart {
		explicit ImportPart( Client* client ) : m_client( client ) {
		}

		void install_imports( );
		bool add_sar_row( );  // the SAR setup's row and the review screen it opens
		void install_sar_screen( );
		void install_livesplit( );
		void add_commands( );

		void refresh_import( );       // m_import from the snapshot: at start, after Apply and Undo
		void keep_imported_binds( );  // the import's binds over a cfg's that bound them again

		static std::string cfg_folder( );
		sar_import::plan_t import_plan( const std::string& folder, const std::vector< sar_import::cfg_file_t >& files );
		sar_import::apply_targets_t import_targets( );
		bool                        undo_import( );
		void                        import_command( const char* action, const char* folder );

		Client* m_client{ };

		sar_import::SarImportScreen m_sar_import;   // the SAR setup import's review
		sar_import::import_state_t  m_import;       // the last import, read at start, after Apply and Undo
		std::string                 m_import_note;  // the SAR setup row's note: when it was imported
		// the LiveSplit import's row and the review screen it opens.
		livesplit_import::LivesplitImport m_livesplit_import;
	};

}
