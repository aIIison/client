#include "import_part.h"

#include "boards/playback.h"
#include "config.h"
#include "console.h"
#include "coop/chat.h"
#include "coop/coop_link.h"
#include "coop/coop_lobby_screen.h"
#include "coop/remote_view.h"
#include "demos/demo_stamps.h"
#include "demos/demos.h"
#include "demos/demos_screen.h"
#include "display_format.h"
#include "events.h"
#include "feature_table.h"
#include "fullgame/fullgame.h"
#include "fullgame/fullgame_hud.h"
#include "game_part.h"
#include "hud/crosshair.h"
#include "hud/hud.h"
#include "hud/hud_editor.h"
#include "load_hooks.h"
#include "loading/boot_screen.h"
#include "loading/loading_screen.h"
#include "loading/resume.h"
#include "menus_part.h"
#include "mod_loader.h"
#include "modpacks/modpacks.h"
#include "modpacks/modpacks_page.h"
#include "mods_screen.h"
#include "practice/practice.h"
#include "recorded_partner/recorded_partner.h"
#include "run/restart.h"
#include "run/run_mode.h"
#include "settings/settings_keys.h"
#include "settings/settings_model.h"
#include "settings_part.h"
#include "triggers/trigger_tools.h"
#include "triggers/triggers_page.h"
#include "ui.h"
#include "ui_backend.h"
#include "viewsnaps/viewsnap_hud.h"
#include "viewsnaps/viewsnaps.h"
#include "viewsnaps/viewsnaps_page.h"
#include "viewsnaps/viewsnaps_panel.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace p2sr {

	namespace {
		constexpr const char* import_section{ "Import" };
		constexpr const char* import_setting{ "tool_sar_import" };

		// the first start's import offer: once the main menu shows, the
		// menu offers the SAR setup, when the import's own discovery finds one
		// in the cfg folder and it wasn't imported, and the LiveSplit splits.
		// Asked once per config; the listener goes as soon as it is answered
		// or was before. Set up here, after install_menus( ), since it asks
		// whether the main menu is available.
		void offer_import_frame( void* client, const frame_event_t& ) {
			auto& self = *static_cast< Client* >( client );
			if( self.menus( ).m_menu.import_offered( ) ) {
				self.events( ).remove_listener< frame_event_t >( &offer_import_frame, client );
				return;
			}
			// the boards' own first import can take minutes; the offer doesn't wait for it.
			if( !self.menus( ).m_menu.showing( ) )
				return;

			const std::string    folder = ImportPart::cfg_folder( );
			menu::import_offer_t offer;
			offer.m_context = client;
			// any SAR file found counts here, also the ones the import
			// screen starts unchosen.
			std::vector< sar_import::cfg_file_t > files = folder.empty( ) ? std::vector< sar_import::cfg_file_t >{ }
			                                                              : sar_import::find_cfg_files( folder );
			for( sar_import::cfg_file_t& file : files )
				file.m_chosen = true;
			offer.m_sar = !self.imports( ).m_import.m_undo && !folder.empty( ) &&
			              !self.imports( ).import_plan( folder, files ).empty( );
			offer.m_import_sar = []( void* context ) {
				auto& client = *static_cast< Client* >( context );
				if( !client.imports( ).m_sar_import.open( ) )
					client.ui( ).toast(
					    "The SAR setup import can't open right now. Settings > General > Import has it too.",
					    toast_t::warning );
			};
			if( self.imports( ).m_livesplit_import.installed( ) )
				offer.m_import_livesplit = []( void* context ) {
					static_cast< Client* >( context )->imports( ).m_livesplit_import.choose_file( );
				};
			self.menus( ).m_menu.offer_imports( offer );
			self.events( ).remove_listener< frame_event_t >( &offer_import_frame, client );
		}
	}

	void ImportPart::refresh_import( ) {
		m_import = sar_import::import_state( m_client->user_data( ) );
		m_import_note.clear( );
		if( m_import.m_undo && m_import.m_time > 0 ) {
			char date[ 32 ]{ };
			display::format_local_date( m_import.m_time, date, sizeof( date ) );
			m_import_note = std::string{ "Imported " } + date;
		}
	}

	void ImportPart::keep_imported_binds( ) {
		if( m_import.m_keep.empty( ) )
			return;

		const std::size_t bound = sar_import::keep_binds( m_import.m_keep, import_targets( ) );
		if( bound )
			console_print( "[p2sr] sar import: kept %zu imported binds over the cfg's\n", bound );
	}

	std::string ImportPart::cfg_folder( ) {
		const std::string root = Client::game_root( );
		return root.empty( ) ? std::string{ } : ( std::filesystem::u8path( root ) / "portal2" / "cfg" ).u8string( );
	}

	sar_import::plan_t ImportPart::import_plan( const std::string&                           folder,
	                                            const std::vector< sar_import::cfg_file_t >& files ) {
		const std::vector< custom_actions::step_row_t > rows =
		    custom_actions::step_rows( m_client->config( ), m_client->settings( ).m_game_options.model( ) );
		sar_import::plan_sources_t sources;
		sources.m_rows    = &rows;
		sources.m_context = m_client;
		sources.m_binding = []( void* context, std::int32_t code ) {
			return static_cast< Client* >( context )->game( ).m_engine.key_binding( code );
		};
		sources.m_placeable = []( void* context, const char* setting ) {
			auto& client = *static_cast< Client* >( context );
			return client.settings( ).m_feature_settings.placeable( client.config( ).find( setting ) );
		};
		return sar_import::plan_setup( folder, files, sources );
	}

	sar_import::apply_targets_t ImportPart::import_targets( ) {
		sar_import::apply_targets_t targets;
		targets.m_context = m_client;
		targets.m_binding = []( void* context, std::int32_t code ) {
			return static_cast< Client* >( context )->game( ).m_engine.key_binding( code );
		};
		targets.m_bind = []( void* context, std::int32_t code, const char* command ) {
			return static_cast< Client* >( context )->settings( ).m_game_options.model( ).bind( code, command );
		};
		targets.m_read = []( void* context, const custom_actions::step_t& step, std::string& value ) {
			auto& client = *static_cast< Client* >( context );
			return custom_actions::read_step( client.config( ), client.settings( ).m_game_options.model( ), step,
			                                  value );
		};
		targets.m_write = []( void* context, const custom_actions::step_t& step, const char* value ) {
			auto& client = *static_cast< Client* >( context );
			return custom_actions::write_step( client.config( ), client.settings( ).m_settings.model( ),
			                                   client.settings( ).m_game_options.model( ), step, value );
		};
		targets.m_store = []( void* context, const custom_actions::step_t& step, const char* value ) {
			return sar_import::store_row( static_cast< Client* >( context )->config( ), step, value );
		};
		targets.m_places = []( void* context, const char* setting ) {
			auto& client = *static_cast< Client* >( context );
			return client.settings( ).m_feature_settings.places( client.config( ).find( setting ) );
		};
		targets.m_set_places = []( void* context, const char* setting,
		                           const std::vector< settings::exception_t >& exceptions ) {
			auto& client = *static_cast< Client* >( context );
			return client.settings( ).m_feature_settings.set_places( client.config( ).find( setting ), exceptions );
		};
		targets.m_actions   = &m_client->settings( ).m_custom_actions;
		targets.m_user_data = m_client->user_data( );
		return targets;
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

	void ImportPart::install_imports( ) {
		refresh_import( );

		if( m_client->feature_available( feature_t::main_menu ) )
			m_client->require( m_client->events( ).add_listener< frame_event_t >( &offer_import_frame, m_client ),
			                   "the first start's import offer can't show: no room for its frame listener" );

		// the SAR setup's row: buttons only, so its setting is only its place.
		// added before the LiveSplit import's, so it is listed first.
		if( m_client->config( ).find( import_setting ) == invalid_setting &&
		    m_client->config( ).add(
		        { import_setting, "client", import_section, "Import SAR setup",
		          "Bring over your binds, settings, split triggers and per-map settings from SAR or srconfigs.",
		          setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } ) == invalid_setting ) {
			m_client->require( false, "the SAR setup import's row couldn't be added" );
			return;
		}

		std::error_code error;
		if( m_client->game( ).m_render.installed( ) &&
		    std::filesystem::is_regular_file(
		        std::filesystem::u8path( m_client->ui_folder( ) ) / sar_import::SarImportScreen::document, error ) ) {
			sar_import::import_sources_t sources;
			sources.m_ui      = &m_client->ui( );
			sources.m_events  = &m_client->events( );
			sources.m_context = m_client;
			sources.m_folder  = []( void* ) { return cfg_folder( ); };
			sources.m_find    = []( void* ) {
                const std::string folder = cfg_folder( );
                return folder.empty( ) ? std::vector< sar_import::cfg_file_t >{ }
				                          : sar_import::find_cfg_files( folder );
			};
			sources.m_plan = []( void* context, const std::vector< sar_import::cfg_file_t >& files ) {
				return static_cast< Client* >( context )->imports( ).import_plan( cfg_folder( ), files );
			};
			sources.m_apply = []( void* context, const sar_import::plan_t& plan, sar_import::applied_t& result,
			                      std::string& why ) {
				auto&      client  = *static_cast< Client* >( context );
				const bool applied = sar_import::apply_plan( plan, client.imports( ).import_targets( ), result, why );
				client.imports( ).refresh_import( );
				return applied;
			};
			if( !m_sar_import.install( sources ) )
				m_client->require(
				    false, "the SAR setup import's screen couldn't start: the UI refused its document or data" );
		}

		settings::row_tool_t import{ import_setting };
		import.m_context     = m_client;
		import.m_labels[ 0 ] = "Import…";
		import.m_labels[ 1 ] = "Undo";
		import.m_act         = []( void* context, std::int32_t action ) {
            auto& client = *static_cast< Client* >( context );
            if( action == 0 )
                client.imports( ).m_sar_import.open( );
            else
                client.imports( ).undo_import( );
		};
		import.m_second_shown = []( void* context ) {
			return static_cast< const Client* >( context )->imports( ).m_import.m_undo;
		};
		import.m_note = []( void* context ) {
			return static_cast< const Client* >( context )->imports( ).m_import_note.c_str( );
		};
		m_client->settings( ).m_settings.set_row_tool( import );

		// the LiveSplit import's row, the same: Import… and Undo.
		if( !m_client->feature_available( feature_t::autosplitter ) )
			return;
		m_client->require( m_livesplit_import.install( { &m_client->ui( ), &m_client->events( ), &m_client->store( ),
		                                                 &m_client->config( ), nullptr } ),
		                   "the LiveSplit import couldn't start: the UI refused its document or data" );
		if( !m_livesplit_import.installed( ) )
			return;
		settings::row_tool_t livesplit{ livesplit_import::row_setting };
		livesplit.m_context      = &m_livesplit_import;
		livesplit.m_act          = &livesplit_import::LivesplitImport::row_action;
		livesplit.m_labels[ 0 ]  = "Import…";
		livesplit.m_labels[ 1 ]  = "Undo";
		livesplit.m_second_shown = []( void* context ) {
			return static_cast< const livesplit_import::LivesplitImport* >( context )->imported( );
		};
		livesplit.m_note = []( void* context ) {
			return static_cast< const livesplit_import::LivesplitImport* >( context )->imported_note( );
		};
		m_client->settings( ).m_settings.set_row_tool( livesplit );
	}

	// p2sr_import_sar [plan|apply|undo|keep] [folder]: the import from the
	// console, for development and the game test (tests/game/sar_import.ps1);
	// players use Settings > General > Import. A folder other than the
	// game's cfg folder reads a test fixture.
	void ImportPart::import_command( const char* action, const char* folder_argument ) {
		const std::string verb   = action && action[ 0 ] ? action : "plan";
		const std::string folder = folder_argument && folder_argument[ 0 ] ? std::string{ folder_argument }
		                                                                   : cfg_folder( );
		if( verb == "keep" ) {
			keep_imported_binds( );
			return;
		}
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
			console_print( "[p2sr] sar import: bind %s: %s -> %s\n", key ? key : "?", change.m_before.c_str( ),
			               change.m_what.c_str( ) );
		}
		for( const sar_import::setting_change_t& change : plan.m_settings )
			console_print( "[p2sr] sar import: setting %s: %s -> %s\n", change.m_step.m_row.c_str( ),
			               change.m_before.c_str( ), change.m_step.m_value.c_str( ) );
		for( const sar_import::action_plan_t& action_plan : plan.m_actions )
			console_print( "[p2sr] sar import: action %s: %s\n", action_plan.m_action.m_name.c_str( ),
			               action_plan.m_summary.c_str( ) );
		for( const std::string& note : plan.m_notes )
			console_print( "[p2sr] sar import: note %s\n", note.c_str( ) );
		for( const sar_import::skip_t& skip : plan.m_skipped )
			console_print( "[p2sr] sar import: skipped %s: %s\n", skip.m_what.c_str( ), skip.m_reason.c_str( ) );
		if( verb != "apply" )
			return;

		sar_import::applied_t result;
		std::string           error;
		const bool            applied = sar_import::apply_plan( plan, import_targets( ), result, error );
		refresh_import( );
		if( !applied ) {
			console_print( "[p2sr] sar import: %s\n", error.c_str( ) );
			return;
		}
		console_print(
		    "[p2sr] sar import: applied %zu binds, %zu settings, %zu actions, %zu trigger files, %zu values by place\n",
		    result.m_binds, result.m_settings, result.m_actions, result.m_triggers, result.m_places );
		for( const std::string& failed : result.m_failed )
			console_print( "[p2sr] sar import: refused %s\n", failed.c_str( ) );
	}

	void ImportPart::add_commands( ) {
		EngineBridge& engine = m_client->game( ).m_engine;

		// the SAR setup import, for development and the game test.
		engine.add_command(
		    "p2sr_import_sar",
		    "Import the SAR setup from the cfg folder or another: p2sr_import_sar [plan|apply|undo] [folder].",
		    []( const sdk::CCommand& command ) {
			    g_client.imports( ).import_command( command.Arg( 1 ), command.Arg( 2 ) );
		    } );
	}
}
