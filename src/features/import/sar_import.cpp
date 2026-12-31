#include "sar_import.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "client_callbacks.h"
#include "config.h"
#include "console.h"
#include "custom_actions/custom_actions.h"
#include "custom_actions/step_rows.h"
#include "display_format.h"
#include "game_options/game_options_screen.h"
#include "settings/feature_settings.h"
#include "ui.h"

#include <cstddef>
#include <cstdint>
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

		const std::size_t bound = keep_binds( m_import.m_keep, import_targets( ) );

		if( bound > 0 )
			console_detail( "[p2sr] sar import: kept %zu imported binds over the cfg's\n", bound );
	}

	// the game's cfg folder; "" before the engine is loaded.
	std::string SarImport::cfg_folder( ) {
		const std::string root = Client::game_root( );

		if( root.empty( ) )
			return { };

		return ( std::filesystem::u8path( root ) / "portal2" / "cfg" ).u8string( );
	}

	std::vector< cfg_file_t > SarImport::cfg_files( ) const {
		const std::string folder = cfg_folder( );

		if( folder.empty( ) )
			return { };

		return find_cfg_files( folder );
	}

	plan_t SarImport::cfg_plan( const std::vector< cfg_file_t >& files, bool all_aliases ) {
		return import_plan( cfg_folder( ), files, all_aliases );
	}

	// what importing the files would change; changes nothing.
	plan_t SarImport::import_plan( const std::string& folder, const std::vector< cfg_file_t >& files,
	                               bool all_aliases ) {
		// every row there is, with its value now.
		const std::vector< custom_actions::step_row_t > rows =
		    custom_actions::step_rows( config( ), get< game_options::GameOptionsScreen >( ).model( ) );

		// what the plan compares the files with.
		plan_sources_t sources{ };

		sources.m_rows      = &rows;
		sources.m_context   = &client( );
		sources.m_binding   = engine_callback< &EngineBridge::key_binding >;
		sources.m_placeable = component_callback< &SarImport::placeable >;

		sources.m_all_aliases = all_aliases;

		return plan_setup( folder, files, sources );
	}

	bool SarImport::apply_import( const plan_t& plan, applied_t& result, std::string& error ) {
		const bool applied = apply_plan( plan, import_targets( ), result, error );

		refresh_import( );
		return applied;
	}

	bool SarImport::undo_import( ) {
		std::string error;

		if( !sar_import::undo_import( import_targets( ), error ) ) {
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

	// -- what the import reads and writes --

	apply_targets_t SarImport::import_targets( ) {
		apply_targets_t targets{ };
		targets.m_context = &client( );

		// the game's binds.
		targets.m_binding = engine_callback< &EngineBridge::key_binding >;
		targets.m_bind    = component_callback< &SarImport::bind_key >;

		// the settings rows.
		targets.m_read  = component_callback< &custom_actions::CustomActions::read_step >;
		targets.m_write = component_callback< &custom_actions::CustomActions::write_step >;
		targets.m_store = component_callback< &SarImport::store_step >;

		// their values by place.
		targets.m_places     = component_callback< &SarImport::places >;
		targets.m_set_places = component_callback< &SarImport::set_places >;

		// the custom actions, and the folder the triggers and the snapshot for Undo go to.
		targets.m_actions   = &get< custom_actions::CustomActions >( );
		targets.m_user_data = client( ).user_data( );

		return targets;
	}

	bool SarImport::bind_key( std::int32_t code, const char* command ) {
		return get< game_options::GameOptionsScreen >( ).model( ).bind( code, command );
	}

	bool SarImport::store_step( const custom_actions::step_t& step, const char* value ) {
		return custom_actions::store_row( config( ), step, value );
	}

	bool SarImport::placeable( const char* setting ) const {
		const setting_id_t id = config( ).find( setting );

		return get< settings::FeatureSettings >( ).placeable( id );
	}

	std::vector< settings::exception_t > SarImport::places( const char* setting ) const {
		const setting_id_t id = config( ).find( setting );

		return get< settings::FeatureSettings >( ).places( id );
	}

	bool SarImport::set_places( const char* setting, const std::vector< settings::exception_t >& exceptions ) {
		const setting_id_t id = config( ).find( setting );

		return get< settings::FeatureSettings >( ).set_places( id, exceptions );
	}
}
