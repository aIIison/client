#include "import_part.h"

#include "console.h"
#include "game_part.h"
#include "settings/settings_keys.h"

#include <string>
#include <vector>

namespace p2sr {

	namespace {
		// every change the plan holds, a line each.
		void print_plan( const std::vector< sar_import::cfg_file_t >& files, const sar_import::plan_t& plan ) {
			for( const sar_import::cfg_file_t& file : files )
				console_print( "[p2sr] sar import: file %s\n", file.m_name.c_str( ) );

			for( const sar_import::bind_change_t& change : plan.m_binds ) {
				const char* key = settings::engine_key_name( change.m_code );

				console_print( "[p2sr] sar import: bind %s: %s -> %s\n", key ? key : "?", change.m_before.c_str( ),
				               change.m_what.c_str( ) );
			}

			for( const sar_import::setting_change_t& change : plan.m_settings )
				console_print( "[p2sr] sar import: setting %s: %s -> %s\n", change.m_step.m_row.c_str( ),
				               change.m_before.c_str( ), change.m_step.m_value.c_str( ) );

			for( const sar_import::action_plan_t& action_plan : plan.m_actions )
				console_print( "[p2sr] sar import: action %s: %s\n", action_plan.m_action.m_name.c_str( ),
				               action_plan.m_summary.c_str( ) );

			// what the player should know, and what stays behind.
			for( const std::string& note : plan.m_notes )
				console_print( "[p2sr] sar import: note %s\n", note.c_str( ) );

			for( const sar_import::skip_t& skip : plan.m_skipped )
				console_print( "[p2sr] sar import: skipped %s: %s\n", skip.m_what.c_str( ), skip.m_reason.c_str( ) );
		}

		void apply_and_print( const sar_import::plan_t& plan ) {
			sar_import::applied_t result;
			std::string           error;

			// make the changes.
			if( !g_client.imports( ).apply_import( plan, result, error ) ) {
				console_print( "[p2sr] sar import: %s\n", error.c_str( ) );
				return;
			}

			// how many were made, and which were refused.
			console_print( "[p2sr] sar import: applied %zu binds, %zu settings, %zu actions, %zu trigger files, %zu "
			               "values by place\n",
			               result.m_binds, result.m_settings, result.m_actions, result.m_triggers, result.m_places );

			for( const std::string& failed : result.m_failed )
				console_print( "[p2sr] sar import: refused %s\n", failed.c_str( ) );
		}

		// p2sr_import_sar [plan|apply|undo|keep] [folder]: the import without its screen
		// (tests/game/sar_import.ps1). a folder other than the game's cfg folder reads a test fixture.
		void import_sar_command( const sdk::CCommand& command ) {
			ImportPart&       imports = g_client.imports( );
			const std::string action  = command.Arg( 1 );

			if( action == "keep" ) {
				imports.keep_imported_binds( );
				return;
			}

			if( action == "undo" ) {
				const bool undone = imports.undo_import( );

				console_print( undone ? "[p2sr] sar import: undone\n" : "[p2sr] sar import: nothing to undo\n" );
				return;
			}

			// plan the import from the folder.
			std::string folder = command.Arg( 2 );

			if( folder.empty( ) )
				folder = ImportPart::cfg_folder( );

			const std::vector< sar_import::cfg_file_t > files = sar_import::find_cfg_files( folder );
			const sar_import::plan_t                    plan  = imports.import_plan( folder, files );

			print_plan( files, plan );

			if( action == "apply" )
				apply_and_print( plan );
		}
	}

	void ImportPart::add_commands( ) {
		m_client->game( ).m_engine.add_command(
		    "p2sr_import_sar",
		    "Import the SAR setup from the cfg folder or another: p2sr_import_sar [plan|apply|undo] [folder].",
		    &import_sar_command );
	}

}
