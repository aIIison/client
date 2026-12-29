#pragma once

#include "client.h"
#include "import/sar_apply.h"
#include "import/sar_files.h"
#include "import/sar_plan.h"
#include "menus/runner_checklist.h"

#include <cstdint>
#include <string>
#include <vector>

namespace p2sr {

	// the SAR setup import: what its review screen, the runner checklist, the binds and the command share.
	struct ImportPart {
		explicit ImportPart( Client* client ) : m_client( client ) {
		}

		void add_commands( );

		// -- the runner checklist's line --

		void                    look_for_setup( );  // reads the cfg files, so only as the checklist opens
		menu::checklist_state_t sar_state( ) const;

		// -- the last import --

		bool imported( ) const noexcept {
			return m_import.m_undo;
		}

		// when it was made, "" for none.
		const char* note( ) const noexcept {
			return m_import_note.c_str( );
		}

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

		sar_import::import_state_t m_import;
		std::string                m_import_note;
		std::string                m_setup_found;  // what the checklist found to import; "" for nothing
	};

	// a callback that calls the imports: import_callback< &ImportPart::undo_import >.
	template < auto... path >
	inline constexpr auto import_callback = member_callback< &Client::imports, path... >;

}
