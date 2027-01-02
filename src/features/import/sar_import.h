#pragma once

#include "component.h"
#include "menus/runner_checklist.h"
#include "sar_apply.h"
#include "sar_files.h"
#include "sar_plan.h"

#include <string>
#include <vector>

// the SAR setup import: what its review screen, the runner checklist, the binds and the command share.
namespace p2sr::sar_import {
	class SarImport : public SelfAdding< SarImport, Component > {
	public:
		SarImport( );

		void install( ) override;
		void first_frame( ) override;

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

		void keep_imported_binds( );  // the import's binds over a cfg's that bound them again

		// -- the import itself --

		const std::string&        cfg_folder( );  // the game's; "" before the engine is loaded
		std::vector< cfg_file_t > cfg_files( );

		// what importing the files would change; changes nothing. all_aliases: also those no key runs.
		plan_t cfg_plan( const std::vector< cfg_file_t >& files, bool all_aliases );

		bool apply_import( const plan_t& plan, applied_t& result, std::string& error );
		bool undo_import( );

	private:
		void on_map_loaded( const map_loaded_event_t& );

		void refresh_import( );  // m_import from the snapshot: at start, after Apply and Undo

		std::string    m_cfg_folder;
		import_state_t m_import;
		std::string    m_import_note;
		std::string    m_setup_found;  // what the checklist found to import; "" for nothing
	};
}
