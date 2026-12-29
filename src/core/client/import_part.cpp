#include "import_part.h"

#include "config.h"
#include "console.h"
#include "custom_actions/step_rows.h"
#include "demos/demos.h"
#include "display_format.h"
#include "feature_table.h"
#include "find_or_add.h"
#include "fullgame/fullgame.h"
#include "game_part.h"
#include "run/run_mode.h"
#include "settings/button_row.h"
#include "settings/settings_model.h"
#include "settings_part.h"
#include "ui.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

// bringing over a SAR setup or LiveSplit splits: the rows in Settings, the runner checklist's lines and the import
// itself.
namespace p2sr {

	namespace {
		constexpr const char* import_setting{ "tool_sar_import" };
	}

	void ImportPart::install_imports( ) {
		refresh_import( );

		// the SAR setup's row comes first, so it is listed first.
		if( !add_sar_row( ) )
			return;

		if( m_client->get< fullgame::Timer >( ).works( ) )
			install_livesplit( );
	}

	// -- the runner checklist's lines --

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

	menu::checklist_state_t ImportPart::livesplit_state( ) const {
		const bool imported = m_livesplit_import.imported( );

		return { m_livesplit_import.installed( ), imported, false,
		         imported ? m_livesplit_import.imported_note( ) : "Your PBs, golds and every attempt, from your splits files.",
		         "Import…" };
	}

	void ImportPart::open_sar_review( ) {
		if( m_sar_import.open( ) )
			return;

		m_client->ui( ).toast( "The SAR setup import can't open right now. Settings > Import has it too.",
		                       toast_t::warning );
	}

	// -- the SAR setup's row, and the review screen it opens --

	bool ImportPart::add_sar_row( ) {
		const setting_info_t row =
		    settings::button_row( import_setting, livesplit_import::row_section, "SourceAutoRecord or srconfigs",
		                          "Binds, settings and split triggers. You see everything before it is applied." );

		if( find_or_add( m_client->config( ), row ) == invalid_setting ) {
			m_client->require( false, "the SAR setup import's row couldn't be added" );
			return false;
		}

		install_sar_screen( );

		// its buttons. Undo shows only while there is an import.
		settings::row_tool_t tool{ };

		tool.m_setting      = import_setting;
		tool.m_context      = m_client;
		tool.m_labels[ 0 ]  = "Import…";
		tool.m_labels[ 1 ]  = "Undo";
		tool.m_act          = import_callback< &ImportPart::sar_row_action >;
		tool.m_second_shown = import_callback< &ImportPart::sar_imported >;
		tool.m_note         = import_callback< &ImportPart::sar_note >;

		m_client->settings( ).m_settings.set_row_tool( tool );
		return true;
	}

	void ImportPart::sar_row_action( std::int32_t action ) {
		if( action == 0 )
			m_sar_import.open( );
		else
			undo_import( );
	}

	bool ImportPart::sar_imported( ) const {
		return m_import.m_undo;
	}

	const char* ImportPart::sar_note( ) const {
		return m_import_note.c_str( );
	}

	void ImportPart::install_sar_screen( ) {
		// can the UI draw, and is the screen's document there?
		if( !m_client->game( ).m_render.installed( ) )
			return;

		const std::filesystem::path folder   = std::filesystem::u8path( m_client->ui_folder( ) );
		const std::filesystem::path document = folder / sar_import::SarImportScreen::document;
		std::error_code             error;

		if( !std::filesystem::is_regular_file( document, error ) )
			return;

		sar_import::import_sources_t sources{ };

		// what the screen works with.
		sources.m_ui      = &m_client->ui( );
		sources.m_events  = &m_client->events( );
		sources.m_context = m_client;

		// the import's steps: find the files, plan the changes, apply them.
		sources.m_folder = []( void* ) { return cfg_folder( ); };
		sources.m_find   = import_callback< &ImportPart::cfg_files >;
		sources.m_plan   = import_callback< &ImportPart::cfg_plan >;
		sources.m_apply  = import_callback< &ImportPart::apply_import >;

		const bool installed = m_sar_import.install( sources );

		m_client->require( installed,
		                   "the SAR setup import's screen couldn't start: the UI refused its document or data" );
	}

	// -- the LiveSplit import's row --

	void ImportPart::install_livesplit( ) {
		livesplit_import::LivesplitImport::sources_t sources{ };

		// what the import works with; it asks for a file through the system's picker.
		sources.m_ui     = &m_client->ui( );
		sources.m_events = &m_client->events( );
		sources.m_store  = &m_client->store( );
		sources.m_config = &m_client->config( );

		const bool installed = m_livesplit_import.install( sources );

		m_client->require( installed, "the LiveSplit import couldn't start: the UI refused its document or data" );

		if( !m_livesplit_import.installed( ) )
			return;

		// its buttons, as the SAR setup's.
		settings::row_tool_t tool{ };

		tool.m_setting      = livesplit_import::row_setting;
		tool.m_context      = &m_livesplit_import;
		tool.m_labels[ 0 ]  = "Import…";
		tool.m_labels[ 1 ]  = "Undo";
		tool.m_act          = member_callback< &livesplit_import::LivesplitImport::row_action >;
		tool.m_second_shown = member_callback< &livesplit_import::LivesplitImport::imported >;
		tool.m_note         = member_callback< &livesplit_import::LivesplitImport::imported_note >;

		m_client->settings( ).m_settings.set_row_tool( tool );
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
