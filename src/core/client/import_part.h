#pragma once

#include "client.h"
#include "import/livesplit_import.h"
#include "import/sar_import_screen.h"
#include "menus/runner_checklist.h"

#include <cstdint>
#include <string>
#include <vector>

namespace p2sr {

	// Settings > Import: the SAR setup and LiveSplit imports.
	struct ImportPart {
		explicit ImportPart( Client* client ) : m_client( client ) {
		}

		// -- the install steps --

		void install_imports( );
		void install_sar_screen( );
		void install_livesplit( );
		void add_commands( );

		// -- the runner checklist's lines --

		void look_for_setup( );  // reads the cfg files, so only as the checklist opens
		void open_sar_review( );

		menu::checklist_state_t sar_state( ) const;
		menu::checklist_state_t livesplit_state( ) const;

		// -- the SAR setup's row --

		bool add_sar_row( );
		void sar_row_action( std::int32_t action );
		bool sar_imported( ) const;

		const char* sar_note( ) const;

		// -- the import itself --

		void refresh_import( );       // m_import from the snapshot: at start, after Apply and Undo
		void keep_imported_binds( );  // the import's binds over a cfg's that bound them again

		static std::string                    cfg_folder( );
		std::vector< sar_import::cfg_file_t > cfg_files( ) const;

		sar_import::plan_t import_plan( const std::string& folder, const std::vector< sar_import::cfg_file_t >& files );
		sar_import::plan_t cfg_plan( const std::vector< sar_import::cfg_file_t >& files );

		bool apply_import( const sar_import::plan_t& plan, sar_import::applied_t& result, std::string& error );
		bool undo_import( );

		// -- what the import reads and writes --

		sar_import::apply_targets_t import_targets( );

		bool placeable( const char* setting ) const;
		bool bind_key( std::int32_t code, const char* command );
		bool store_step( const custom_actions::step_t& step, const char* value );

		std::vector< settings::exception_t > places( const char* setting ) const;

		bool set_places( const char* setting, const std::vector< settings::exception_t >& exceptions );

		Client* m_client{ };

		// the SAR setup's review, the last import, and its row's note: when it was imported.
		sar_import::SarImportScreen m_sar_import;
		sar_import::import_state_t  m_import;
		std::string                 m_import_note;
		std::string                 m_setup_found;  // what the checklist found to import; "" for nothing

		// the LiveSplit import's row and the review screen it opens.
		livesplit_import::LivesplitImport m_livesplit_import;
	};

	// a callback that calls the imports: import_callback< &ImportPart::undo_import >.
	template < auto... path >
	inline constexpr auto import_callback = member_callback< &Client::imports, path... >;

}
