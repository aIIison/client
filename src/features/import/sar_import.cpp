#include "sar_import.h"

#include "client.h"
#include "console.h"
#include "display_format.h"
#include "ui.h"

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

// bringing over a SAR setup: what it would change, the changes and Undo.
namespace p2sr::sar_import {
	SarImport::SarImport( ) : SelfAdding{ "sar_setup", stage_t::menus } {
	}

	// the last import, which the binds need without the screen too.
	void SarImport::install( ) {
		refresh_import( );
		listen< &SarImport::on_map_loaded >( );
	}

	// a cfg the player ran by hand may have bound the imported keys again.
	void SarImport::on_map_loaded( const map_loaded_event_t& ) {
		keep_imported_binds( );
	}

	// -- the runner checklist's line --

	void SarImport::look_for_setup( ) {
		m_setup_found.clear( );

		// imported already, or nowhere to look?
		if( m_import.m_undo || cfg_folder( ).empty( ) )
			return;

		// any SAR file counts here, also the ones the import screen starts unchosen.
		std::vector< cfg_file_t > files = cfg_files( );

		for( cfg_file_t& file : files )
			file.m_chosen = true;

		// what it would change.
		const plan_t plan = cfg_plan( files, false );
		if( plan.empty( ) )
			return;

		std::string found;

		if( !plan.m_binds.empty( ) )
			found = display::count_text( plan.m_binds.size( ), "key bind", "key binds" );

		if( !plan.m_settings.empty( ) ) {
			found += found.empty( ) ? "" : " and ";
			found += display::count_text( plan.m_settings.size( ), "setting", "settings" );
		}

		if( found.empty( ) )
			found = "a setup";

		m_setup_found = "Found " + found + ". You see everything before it is applied.";
	}

	menu::checklist_state_t SarImport::sar_state( ) const {
		const bool imported = m_import.m_undo;

		return { imported || !m_setup_found.empty( ), imported, false, imported ? m_import_note : m_setup_found,
		         "Import…" };
	}

	// -- the import itself --

	void SarImport::refresh_import( ) {
		m_import = sar_import::import_state( client( ).user_data( ) );
		m_import_note.clear( );

		// is there an import, and does it know its day?
		if( !m_import.m_undo || m_import.m_time <= 0 )
			return;

		char date[ 32 ]{ };
		display::format_local_date( m_import.m_time, date, sizeof( date ) );

		m_import_note = std::string{ "Imported " } + date;
	}

	void SarImport::keep_imported_binds( ) {
		if( m_import.m_keep.empty( ) )
			return;

		const std::size_t bound = keep_binds( m_import.m_keep, client( ) );

		if( bound > 0 )
			console_detail( "[p2sr] sar import: kept %zu imported binds over the cfg's\n", bound );
	}

	// it never moves, so it is looked up once.
	const std::string& SarImport::cfg_folder( ) {
		if( !m_cfg_folder.empty( ) )
			return m_cfg_folder;

		const std::string root = Client::game_root( );

		if( !root.empty( ) )
			m_cfg_folder = ( std::filesystem::u8path( root ) / "portal2" / "cfg" ).u8string( );

		return m_cfg_folder;
	}

	std::vector< cfg_file_t > SarImport::cfg_files( ) {
		const std::string& folder = cfg_folder( );

		if( folder.empty( ) )
			return { };

		return find_cfg_files( folder );
	}

	plan_t SarImport::cfg_plan( const std::vector< cfg_file_t >& files, bool all_aliases ) {
		return plan_setup( cfg_folder( ), files, client( ), all_aliases );
	}

	bool SarImport::apply_import( const plan_t& plan, applied_t& result, std::string& error ) {
		const bool applied = apply_plan( plan, client( ), result, error );

		refresh_import( );
		return applied;
	}

	bool SarImport::undo_import( ) {
		std::string error;

		if( !sar_import::undo_import( client( ), error ) ) {
			ui( ).toast( error.c_str( ), toast_t::warning );
			return false;
		}

		refresh_import( );

		ui( ).toast(
		    "The SAR setup import is undone: your binds, settings, values by place, custom actions and trigger "
		    "sets are back.",
		    toast_t::success );

		return true;
	}
}
