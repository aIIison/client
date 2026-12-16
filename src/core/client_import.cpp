#include "client.h"

#include "console.h"
#include "settings/settings_keys.h"

#include <filesystem>
#include <string>
#include <system_error>

// the SAR setup import (#1243): Settings > General > Import opens its
// review, the "Imported SAR setup" row undoes it, and p2sr_import_sar does
// both from the console for development and the game test. The cfg folder
// is only read.
namespace p2sr {
	namespace {
		constexpr const char* import_section{ "Import" };
		constexpr const char* imported_setting{ "tool_sar_import" };
	}

	std::string Client::cfg_folder( ) {
		const std::string root = game_root( );
		return root.empty( ) ? std::string{ } : ( std::filesystem::u8path( root ) / "portal2" / "cfg" ).u8string( );
	}

	sar_import::plan_t Client::import_plan( const std::string& folder, const std::vector< sar_import::cfg_file_t >& files ) {
		const std::vector< custom_actions::step_row_t > rows = custom_actions::step_rows( m_config, m_game_options.model( ) );
		sar_import::plan_sources_t                      sources;
		sources.m_rows    = &rows;
		sources.m_context = this;
		sources.m_binding = []( void* context, std::int32_t code ) {
			return static_cast< Client* >( context )->m_engine.key_binding( code );
		};
		sources.m_conditional = []( void* context, const char* setting ) {
			const auto& client = *static_cast< Client* >( context );
			return ( client.m_feature_settings.offers( client.m_config.find( setting ) ) & settings::row_offer::conditions ) != 0;
		};
		return sar_import::plan_setup( folder, files, sources );
	}

	sar_import::apply_targets_t Client::import_targets( ) {
		sar_import::apply_targets_t targets;
		targets.m_context = this;
		targets.m_binding = []( void* context, std::int32_t code ) {
			return static_cast< Client* >( context )->m_engine.key_binding( code );
		};
		targets.m_bind = []( void* context, std::int32_t code, const char* command ) {
			return static_cast< Client* >( context )->m_game_options.model( ).bind( code, command );
		};
		targets.m_read = []( void* context, const custom_actions::step_t& step, std::string& value ) {
			auto& client = *static_cast< Client* >( context );
			return custom_actions::read_step( client.m_config, client.m_game_options.model( ), step, value );
		};
		targets.m_write = []( void* context, const custom_actions::step_t& step, const char* value ) {
			auto& client = *static_cast< Client* >( context );
			return custom_actions::write_step( client.m_config, client.m_settings.model( ), client.m_game_options.model( ), step, value );
		};
		targets.m_store = []( void* context, const custom_actions::step_t& step, const char* value ) {
			Config&    config = static_cast< Client* >( context )->m_config;
			const bool stored = sar_import::store_row( config, step, value );
			if( stored )
				config.save( );
			return stored;
		};
		targets.m_condition = []( void* context, const char* setting ) {
			const auto& client = *static_cast< Client* >( context );
			return client.m_feature_settings.condition( client.m_config.find( setting ) );
		};
		targets.m_set_condition = []( void* context, const char* setting, settings::condition_t condition ) {
			auto& client = *static_cast< Client* >( context );
			client.m_feature_settings.set_condition( client.m_config.find( setting ), condition );
		};
		targets.m_actions   = &m_custom_actions;
		targets.m_user_data = m_user_data;
		return targets;
	}

	bool Client::undo_import( ) {
		std::string error;
		if( !sar_import::undo_import( import_targets( ), error ) ) {
			m_ui.toast( error.c_str( ), toast_t::warning );
			return false;
		}

		m_ui.toast( "The SAR setup import is undone: your binds, settings, custom actions and trigger sets are back.", toast_t::success );
		return true;
	}

	void Client::install_sar_import( ) {
		// the row: on while an import can be undone. Off undoes it; on opens the review.
		const setting_id_t row = m_config.find( imported_setting ) != invalid_setting
		                             ? m_config.find( imported_setting )
		                             : m_config.add( { imported_setting, "client", import_section, "Imported SAR setup",
		                                               "On after you import your SAR setup. Switch it off to put your binds, settings, custom actions and trigger sets back as they were.",
		                                               setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } );
		if( row == invalid_setting ) {
			m_errors.emplace_back( "the SAR setup import's row couldn't be added" );
			return;
		}

		std::error_code error;
		if( m_render.installed( ) && std::filesystem::is_regular_file( std::filesystem::u8path( m_ui_folder ) / sar_import::SarImportScreen::document, error ) ) {
			sar_import::import_sources_t sources;
			sources.m_ui      = &m_ui;
			sources.m_events  = &m_events;
			sources.m_context = this;
			sources.m_find    = []( void* ) {
                const std::string folder = cfg_folder( );
                return folder.empty( ) ? std::vector< sar_import::cfg_file_t >{ } : sar_import::find_cfg_files( folder );
			};
			sources.m_plan = []( void* context, const std::vector< sar_import::cfg_file_t >& files ) {
				return static_cast< Client* >( context )->import_plan( cfg_folder( ), files );
			};
			sources.m_apply = []( void* context, const sar_import::plan_t& plan, sar_import::applied_t& result, std::string& why ) {
				return sar_import::apply_plan( plan, static_cast< Client* >( context )->import_targets( ), result, why );
			};
			if( m_sar_import.install( sources ) )
				m_settings.set_heading_button( import_section, "Import SAR setup", []( void* context ) { return static_cast< Client* >( context )->m_sar_import.open( ); }, this );
			else
				m_errors.emplace_back( "the SAR setup import's screen couldn't start: the UI refused its document or data" );
		}

		settings::row_tool_t tool{ imported_setting };
		tool.m_context = this;
		tool.m_state   = []( void* context ) {
            return sar_import::can_undo( static_cast< const Client* >( context )->m_user_data );
		};
		tool.m_act = []( void* context, std::int32_t ) {
			auto& client = *static_cast< Client* >( context );
			if( sar_import::can_undo( client.m_user_data ) )
				client.undo_import( );
			else
				client.m_sar_import.open( );
		};
		m_settings.set_row_tool( tool );
	}

	// p2sr_import_sar [plan|apply|undo] [folder]: the import from the
	// console, for development and the game test (tests/game/sar_import.ps1);
	// players use Settings > General > Import. A folder other than the
	// game's cfg folder reads a test fixture.
	void Client::import_command( const char* action, const char* folder_argument ) {
		const std::string verb   = action && action[ 0 ] ? action : "plan";
		const std::string folder = folder_argument && folder_argument[ 0 ] ? std::string{ folder_argument } : cfg_folder( );
		if( verb == "undo" ) {
			console_print( undo_import( ) ? "[p2sr] sar import: undone\n" : "[p2sr] sar import: nothing to undo\n" );
			return;
		}

		const std::vector< sar_import::cfg_file_t > files = sar_import::find_cfg_files( folder );
		const sar_import::plan_t                    plan  = import_plan( folder, files );
		for( const sar_import::cfg_file_t& file : files )
			console_print( "[p2sr] sar import: file %s\n", file.m_name.c_str( ) );
		for( const sar_import::bind_change_t& change : plan.m_binds ) {
			const char* key = settings::engine_key_name( change.m_code );
			console_print( "[p2sr] sar import: bind %s: %s -> %s\n", key ? key : "?", change.m_before.c_str( ), change.m_what.c_str( ) );
		}
		for( const sar_import::setting_change_t& change : plan.m_settings )
			console_print( "[p2sr] sar import: setting %s: %s -> %s\n", change.m_step.m_row.c_str( ), change.m_before.c_str( ), change.m_step.m_value.c_str( ) );
		for( const sar_import::action_plan_t& action_plan : plan.m_actions )
			console_print( "[p2sr] sar import: action %s: %s\n", action_plan.m_action.m_name.c_str( ), action_plan.m_summary.c_str( ) );
		for( const sar_import::skip_t& skip : plan.m_skipped )
			console_print( "[p2sr] sar import: skipped %s: %s\n", skip.m_what.c_str( ), skip.m_reason.c_str( ) );
		if( verb != "apply" )
			return;

		sar_import::applied_t result;
		std::string           error;
		if( !sar_import::apply_plan( plan, import_targets( ), result, error ) ) {
			console_print( "[p2sr] sar import: %s\n", error.c_str( ) );
			return;
		}
		console_print( "[p2sr] sar import: applied %zu binds, %zu settings, %zu actions, %zu trigger files\n", result.m_binds, result.m_settings, result.m_actions, result.m_triggers );
		for( const std::string& failed : result.m_failed )
			console_print( "[p2sr] sar import: refused %s\n", failed.c_str( ) );
	}
}
