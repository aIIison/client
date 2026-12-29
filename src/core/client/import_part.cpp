#include "import_part.h"

#include "config.h"
#include "console.h"
#include "custom_actions/step_rows.h"
#include "display_format.h"
#include "game_part.h"
#include "settings_part.h"
#include "ui.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// bringing over a SAR setup: what it would change, the changes and Undo.
namespace p2sr {

	// -- the runner checklist's line --

	void ImportPart::look_for_setup( ) {
		m_setup_found.clear( );

		// imported already, or nowhere to look?
		if( m_import.m_undo || cfg_folder( ).empty( ) )
			return;

		// any SAR file counts here, also the ones the import screen starts unchosen.
		std::vector< sar_import::cfg_file_t > files = cfg_files( );

		for( sar_import::cfg_file_t& file : files )
			file.m_chosen = true;

		// what it would change.
		const sar_import::plan_t plan = cfg_plan( files );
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

	menu::checklist_state_t ImportPart::sar_state( ) const {
		const bool imported = m_import.m_undo;

		return { imported || !m_setup_found.empty( ), imported, false, imported ? m_import_note : m_setup_found,
		         "Import…" };
	}

	// -- the import itself --

	void ImportPart::refresh_import( ) {
		m_import = sar_import::import_state( m_client->user_data( ) );
		m_import_note.clear( );

		// is there an import, and does it know its day?
		if( !m_import.m_undo || m_import.m_time <= 0 )
			return;

		char date[ 32 ]{ };
		display::format_local_date( m_import.m_time, date, sizeof( date ) );

		m_import_note = std::string{ "Imported " } + date;
	}

	void ImportPart::keep_imported_binds( ) {
		if( m_import.m_keep.empty( ) )
			return;

		const std::size_t bound = sar_import::keep_binds( m_import.m_keep, import_targets( ) );

		if( bound > 0 )
			console_detail( "[p2sr] sar import: kept %zu imported binds over the cfg's\n", bound );
	}

	// the game's cfg folder; "" before the engine is loaded.
	std::string ImportPart::cfg_folder( ) {
		const std::string root = Client::game_root( );

		if( root.empty( ) )
			return { };

		return ( std::filesystem::u8path( root ) / "portal2" / "cfg" ).u8string( );
	}

	std::vector< sar_import::cfg_file_t > ImportPart::cfg_files( ) const {
		const std::string folder = cfg_folder( );

		if( folder.empty( ) )
			return { };

		return sar_import::find_cfg_files( folder );
	}

	sar_import::plan_t ImportPart::cfg_plan( const std::vector< sar_import::cfg_file_t >& files ) {
		return import_plan( cfg_folder( ), files );
	}

	// what importing the files would change; changes nothing.
	sar_import::plan_t ImportPart::import_plan( const std::string&                           folder,
	                                            const std::vector< sar_import::cfg_file_t >& files ) {
		// every row there is, with its value now.
		const std::vector< custom_actions::step_row_t > rows =
		    custom_actions::step_rows( m_client->config( ), m_client->settings( ).m_game_options.model( ) );

		// what the plan compares the files with.
		sar_import::plan_sources_t sources{ };

		sources.m_rows      = &rows;
		sources.m_context   = m_client;
		sources.m_binding   = member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::key_binding >;
		sources.m_placeable = import_callback< &ImportPart::placeable >;

		return sar_import::plan_setup( folder, files, sources );
	}

	bool ImportPart::apply_import( const sar_import::plan_t& plan, sar_import::applied_t& result, std::string& error ) {
		const bool applied = sar_import::apply_plan( plan, import_targets( ), result, error );

		refresh_import( );
		return applied;
	}

	bool ImportPart::undo_import( ) {
		std::string error;

		if( !sar_import::undo_import( import_targets( ), error ) ) {
			m_client->ui( ).toast( error.c_str( ), toast_t::warning );
			return false;
		}

		refresh_import( );

		m_client->ui( ).toast(
		    "The SAR setup import is undone: your binds, settings, values by place, custom actions and trigger "
		    "sets are back.",
		    toast_t::success );

		return true;
	}

	// -- what the import reads and writes --

	sar_import::apply_targets_t ImportPart::import_targets( ) {
		sar_import::apply_targets_t targets{ };
		targets.m_context = m_client;

		// the game's binds.
		targets.m_binding = member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::key_binding >;
		targets.m_bind    = import_callback< &ImportPart::bind_key >;

		// the settings rows.
		targets.m_read  = settings_callback< &SettingsPart::read_step >;
		targets.m_write = settings_callback< &SettingsPart::write_step >;
		targets.m_store = import_callback< &ImportPart::store_step >;

		// their values by place.
		targets.m_places     = import_callback< &ImportPart::places >;
		targets.m_set_places = import_callback< &ImportPart::set_places >;

		// the custom actions, and the folder the triggers and the snapshot for Undo go to.
		targets.m_actions   = &m_client->settings( ).m_custom_actions;
		targets.m_user_data = m_client->user_data( );

		return targets;
	}

	bool ImportPart::bind_key( std::int32_t code, const char* command ) {
		return m_client->settings( ).m_game_options.model( ).bind( code, command );
	}

	bool ImportPart::store_step( const custom_actions::step_t& step, const char* value ) {
		return custom_actions::store_row( m_client->config( ), step, value );
	}

	bool ImportPart::placeable( const char* setting ) const {
		const setting_id_t id = m_client->config( ).find( setting );

		return m_client->settings( ).m_feature_settings.placeable( id );
	}

	std::vector< settings::exception_t > ImportPart::places( const char* setting ) const {
		const setting_id_t id = m_client->config( ).find( setting );

		return m_client->settings( ).m_feature_settings.places( id );
	}

	bool ImportPart::set_places( const char* setting, const std::vector< settings::exception_t >& exceptions ) {
		const setting_id_t id = m_client->config( ).find( setting );

		return m_client->settings( ).m_feature_settings.set_places( id, exceptions );
	}

}
