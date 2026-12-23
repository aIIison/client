#include "demos_part.h"

#include "boards/boards.h"
#include "config.h"
#include "coop/remote_view.h"
#include "feature_table.h"
#include "game_part.h"
#include "hud/crosshair.h"
#include "hud/hud.h"
#include "hud/hud_editor.h"
#include "import/livesplit_import.h"
#include "import/sar_import_screen.h"
#include "loading/loading_screen.h"
#include "match_lobby.h"
#include "menus/menu_screen.h"
#include "menus/pause_screen.h"
#include "mods_part.h"
#include "os.h"
#include "recorded_partner/test_drive.h"
#include "run_part.h"
#include "settings/settings_model.h"
#include "settings_part.h"
#include "text.h"
#include "triggers/trigger_tools.h"
#include "ui_backend.h"
#include "version.h"
#include "viewsnaps/viewsnaps_panel.h"
#include "vulkan_layer.h"

#include <cstddef>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace p2sr {

	namespace {
		// the mode, the badge and every row, as a demo records them.
		void stamp_state( void* context, demos::stamp_state_t& state ) {
			const auto& client = *static_cast< const Client* >( context );
			state.m_mode       = client.mode( );
			state.m_run_status = client.run_status( );
			state.m_badge      = client.run( ).m_run_mode.badge( );
			for( std::size_t index = 0; index < feature_count; ++index ) {
				const auto which          = static_cast< feature_t >( index );
				state.m_features[ index ] = { client.feature( which ), client.feature_available( which ),
				                              client.feature_active( which ) };
			}
			// the funnel row acts in a challenge mode run, as the rules allow.
			demos::stamp_feature_t& funnel =
			    state.m_features[ static_cast< std::size_t >( feature_t::funnel_into_portals ) ];
			funnel.m_run_allowed = client.mode( ) == run_mode_t::run &&
			                       game_options::funnel_run_allowed( client.game_state( ).m_challenge_mode );
			funnel.m_active = funnel.m_active || ( funnel.m_run_allowed && funnel.m_value != 0 );
		}

		// the loaded-plugin record lists every loaded native mod's library.
		void stamp_native_mods( void* context, std::vector< demos::stamp_mod_t >& loaded ) {
			for( const mods::native_mod_t& mod :
			     static_cast< const Client* >( context )->mods( ).m_mods.native_mods( ) )
				loaded.push_back( { mod.m_id, mod.m_library } );
		}

		// the fullgame save start chosen now.
		bool stamp_run_save( void* context, demos::stamp_run_save_t& save ) {
			const fullgame::Timer&          timer  = static_cast< const Client* >( context )->run( ).m_fullgame;
			const fullgame::start_choice_t& choice = timer.start_choice( );
			if( !timer.category( ).m_start_choice || !choice.m_save )
				return false;
			save.m_start = choice.m_id;
			save.m_ticks = fullgame::start_ticks( timer.category( ), choice );
			save.m_path  = Client::run_saves_folder( ) + "/" + choice.m_save + ".sav";
			return true;
		}

		// the modpacks mounted, each with its manifest's hash.
		void stamp_modpacks( void* context, std::vector< demos::stamp::modpack_t >& packs ) {
			static_cast< const Client* >( context )->mods( ).m_modpacks.visit_mounted(
			    []( void* out, const std::string& name, const std::string& manifest_hash ) {
				    demos::stamp::modpack_t pack{ name, {} };
				    parse_hex( manifest_hash.c_str( ), manifest_hash.size( ), pack.m_manifest.data( ),
				               pack.m_manifest.size( ) );
				    static_cast< std::vector< demos::stamp::modpack_t >* >( out )->push_back( std::move( pack ) );
			    },
			    &packs );
		}

		// the Settings rows' values by place holding now.
		void stamp_places( void* context, std::vector< demos::stamp::place_t >& places ) {
			auto& client = *static_cast< Client* >( context );
			for( setting_id_t setting = 0; setting < client.config( ).count( ); ++setting ) {
				if( const settings::exception_t* place = client.settings( ).m_feature_settings.holding_here( setting ) )
					places.push_back( Client::place_stamp( client.config( ), client.settings( ).m_feature_settings,
					                                       setting, place, { } ) );
			}
		}

		// the picture a style chooses (the styles name them).
		void setting_files( void* context, const char* setting, std::vector< demos::setting_file_t >& files ) {
			auto&             client = *static_cast< Client* >( context );
			const bool        single = std::strcmp( setting, crosshair::style_setting ) == 0;
			const std::string choice = single ? crosshair::chosen_picture( client.config( ) )
			                           : std::strcmp( setting, crosshair::quickhud_style_setting ) == 0
			                               ? crosshair::chosen_set( client.config( ) )
			                               : "";
			if( choice.empty( ) )
				return;
			const std::filesystem::path folder = std::filesystem::u8path( client.user_data( ) ) /
			                                     crosshair::pictures_folder;
			if( !single ) {
				// a picture set: a folder of one picture per side and state.
				for( const auto& side : crosshair::set_files ) {
					for( const char* file : side )
						files.push_back( { choice + "/" + file,
						                   ( folder / std::filesystem::u8path( choice ) / file ).u8string( ) } );
				}
				return;
			}
			// a picture: "<choice>.png", the extension in any case.
			std::error_code error;
			for( std::filesystem::directory_iterator entry{ folder, error }, end; !error && entry != end;
			     entry.increment( error ) ) {
				const std::string name = entry->path( ).filename( ).u8string( );
				if( name.size( ) == choice.size( ) + 4 && name.compare( 0, choice.size( ), choice ) == 0 &&
				    equal_without_case( name.c_str( ) + choice.size( ), ".png" ) ) {
					files.push_back( { name, entry->path( ).u8string( ) } );
					return;
				}
			}
			files.push_back( { choice + ".png", ( folder / std::filesystem::u8path( choice + ".png" ) ).u8string( ) } );
		}
	}

	void DemosPart::install_stamps( ) {
		// automatic demos record through the bridge; the files stay in the
		// user data folder.
		m_demo_folder = ( std::filesystem::u8path( m_client->user_data( ) ) / "demos" ).u8string( );
		m_demo_recorder.connect( &m_client->game( ).m_engine, m_demo_folder + "/recording" );

		// the stamps install before the demos, so their listeners run first:
		// a run's end goes into the demo before the demos feature stops it.
		demos::stamps_sources_t stamp_sources{ };
		stamp_sources.m_events  = &m_client->events( );
		stamp_sources.m_sink    = &m_demo_recorder;
		stamp_sources.m_version = version( );
		stamp_sources.m_client_library =
		    os::module_path( os::module_containing( reinterpret_cast< const void* >( &version ) ) );
		stamp_sources.m_binaries = { stamp_sources.m_client_library, os::executable_path( ) };

		// a recording's signature goes on the worker Demos moves files on,
		// ahead of the move.
		stamp_sources.m_files         = &m_demos.files( );
		stamp_sources.m_server_plugin = &EngineBridge::server_plugin;
		stamp_sources.m_game_root     = &Client::game_root;
		stamp_sources.m_context       = m_client;
		stamp_sources.m_state         = &stamp_state;

		stamp_sources.m_native_mods = &stamp_native_mods;

		// whether this session is a game test run.
		stamp_sources.m_test_mode = []( void* context ) {
			return static_cast< const Client* >( context )->run( ).m_run_mode.test_mode( );
		};

		// the timer's paused ticks on Wakeup, for each pause's record.
		stamp_sources.m_timed_pause_ticks = []( void* context ) {
			return static_cast< const Client* >( context )->run( ).m_fullgame.wakeup_paused_ticks( );
		};

		stamp_sources.m_run_save = &stamp_run_save;
		stamp_sources.m_modpacks = &stamp_modpacks;

		stamp_sources.m_places = &stamp_places;

		// the crosshair's and the portal indicator's options, kept outside
		// the console, and the pictures they draw.
		stamp_sources.m_settings.m_config = &m_client->config( );
		stamp_sources.m_settings.m_names  = {
            crosshair::style_setting,     crosshair::size_setting,    crosshair::gap_setting,
            crosshair::thickness_setting, crosshair::outline_setting, crosshair::resolution_setting,
            crosshair::scaling_setting,   crosshair::colour_setting,  crosshair::quickhud_style_setting,
            crosshair::blue_setting,      crosshair::orange_setting };
		stamp_sources.m_settings.m_context = m_client;

		stamp_sources.m_settings.m_files = &setting_files;

		m_client->require( m_demo_stamps.install( stamp_sources ),
		                   "demo stamps unavailable: no room for their event listeners" );
	}
}
