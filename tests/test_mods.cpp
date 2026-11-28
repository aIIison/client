#include "../sdk/p2sr_mod.h"
#include "config.h"
#include "events.h"
#include "feature_table.h"
#include "game_state.h"
#include "mod_loader.h"
#include "mod_manifest.h"
#include "store.h"
#include "tests.h"
#include "ui.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <system_error>
#include <vector>
#include <type_traits>

namespace p2sr::tests {
	namespace {
		// the header compiles as C++17 and its structs are plain C data.
		static_assert( std::is_standard_layout_v< p2sr_api_t > && std::is_trivially_copyable_v< p2sr_api_t > );
		static_assert( std::is_standard_layout_v< p2sr_mod_t > && std::is_trivially_copyable_v< p2sr_mod_t > );
		static_assert( std::is_standard_layout_v< p2sr_game_state_t > && std::is_trivially_copyable_v< p2sr_game_state_t > );
		static_assert( std::is_standard_layout_v< p2sr_frame_event_t > );

		// the C mirrors use the client's own numbering, so the loader (#23)
		// converts by casting. a change to either side breaks the build here.
		static_assert( P2SR_EVENT_COUNT == event_count );
		static_assert( P2SR_EVENT_MAP_LOADED == static_cast< int >( event_t::map_loaded ) );
		static_assert( P2SR_EVENT_LEVEL_START == static_cast< int >( event_t::level_start ) );
		static_assert( P2SR_EVENT_LEVEL_END == static_cast< int >( event_t::level_end ) );
		static_assert( P2SR_EVENT_CM_TIMER_START == static_cast< int >( event_t::cm_timer_start ) );
		static_assert( P2SR_EVENT_CM_TIMER_STOP == static_cast< int >( event_t::cm_timer_stop ) );
		static_assert( P2SR_EVENT_PLAYER_SPAWN == static_cast< int >( event_t::player_spawn ) );
		static_assert( P2SR_EVENT_RESTART == static_cast< int >( event_t::restart ) );
		static_assert( P2SR_EVENT_DEMO_START == static_cast< int >( event_t::demo_start ) );
		static_assert( P2SR_EVENT_DEMO_STOP == static_cast< int >( event_t::demo_stop ) );
		static_assert( P2SR_EVENT_MODE_CHANGED == static_cast< int >( event_t::mode_changed ) );
		static_assert( P2SR_EVENT_FRAME == static_cast< int >( event_t::frame ) );
		static_assert( P2SR_EVENT_ENTITY_INPUT == static_cast< int >( event_t::entity_input ) );
		static_assert( P2SR_EVENT_PORTAL_PLACED == static_cast< int >( event_t::portal_placed ) );
		static_assert( P2SR_EVENT_CM_FLAGS == static_cast< int >( event_t::cm_flags ) );

		static_assert( P2SR_RUN_MODE_RUN == static_cast< int >( run_mode_t::run ) );
		static_assert( P2SR_RUN_MODE_PRACTICE == static_cast< int >( run_mode_t::practice ) );
		static_assert( P2SR_COOP_NONE == static_cast< int >( coop_role_t::none ) );
		static_assert( P2SR_COOP_HOST == static_cast< int >( coop_role_t::host ) );
		static_assert( P2SR_COOP_GUEST == static_cast< int >( coop_role_t::guest ) );

		static_assert( P2SR_SETTING_TOGGLE == static_cast< int >( setting_type_t::toggle ) );
		static_assert( P2SR_SETTING_INTEGER == static_cast< int >( setting_type_t::integer ) );
		static_assert( P2SR_SETTING_DECIMAL == static_cast< int >( setting_type_t::decimal ) );
		static_assert( P2SR_SETTING_TEXT == static_cast< int >( setting_type_t::text ) );
		static_assert( P2SR_SETTING_KEY == static_cast< int >( setting_type_t::key ) );
		static_assert( P2SR_INVALID_SETTING == invalid_setting );

		static_assert( P2SR_VALUE_TOGGLE == static_cast< int >( ui_value_t::toggle ) );
		static_assert( P2SR_VALUE_INTEGER == static_cast< int >( ui_value_t::integer ) );
		static_assert( P2SR_VALUE_DECIMAL == static_cast< int >( ui_value_t::decimal ) );
		static_assert( P2SR_VALUE_TEXT == static_cast< int >( ui_value_t::text ) );

		static_assert( P2SR_TOAST_INFO == static_cast< int >( toast_t::info ) );
		static_assert( P2SR_TOAST_SUCCESS == static_cast< int >( toast_t::success ) );
		static_assert( P2SR_TOAST_WARNING == static_cast< int >( toast_t::warning ) );
		static_assert( P2SR_TOAST_ERROR == static_cast< int >( toast_t::error ) );

		static_assert( P2SR_MAX_MAP_NAME == max_map_name );
		static_assert( P2SR_BUTTON_ATTACK == button_attack && P2SR_BUTTON_JUMP == button_jump && P2SR_BUTTON_DUCK == button_duck );
		static_assert( P2SR_BUTTON_FORWARD == button_forward && P2SR_BUTTON_BACK == button_back && P2SR_BUTTON_USE == button_use );
		static_assert( P2SR_BUTTON_MOVE_LEFT == button_move_left && P2SR_BUTTON_MOVE_RIGHT == button_move_right );
		static_assert( P2SR_BUTTON_ATTACK2 == button_attack2 );

		// the layout mods are compiled against. these sizes are the 32-bit ABI
		// every mod is built for; any change to them is a breaking change.
		static_assert( sizeof( void* ) == 4, "the mod ABI below is 32-bit x86" );
		static_assert( sizeof( p2sr_vector_t ) == 12 );
		static_assert( sizeof( p2sr_player_state_t ) == 52 );
		static_assert( offsetof( p2sr_game_state_t, m_map ) == 4 );
		static_assert( offsetof( p2sr_game_state_t, m_tick ) == 4 + P2SR_MAX_MAP_NAME );
		static_assert( offsetof( p2sr_game_state_t, m_player ) == 148 );
		static_assert( sizeof( p2sr_game_state_t ) == 148 + 2 * 52 );
		static_assert( offsetof( p2sr_frame_event_t, m_frame ) == 8 );
		static_assert( offsetof( p2sr_frame_event_t, m_state ) == 16 );
		static_assert( offsetof( p2sr_mod_t, m_api_version ) == 16 );
		static_assert( sizeof( p2sr_mod_t ) == 28 );

		// v1.0's table: three header fields, then 40 functions. new functions
		// only ever go after store_get.
		static_assert( offsetof( p2sr_api_t, log ) == 12 );
		static_assert( offsetof( p2sr_api_t, store_get ) == 12 + 39 * sizeof( void* ) );
		static_assert( sizeof( p2sr_api_t ) == 12 + 40 * sizeof( void* ) );

		// the version packs major and minor and unpacks them again.
		static_assert( P2SR_API_MAJOR( P2SR_API_VERSION ) == P2SR_API_VERSION_MAJOR );
		static_assert( P2SR_API_MINOR( P2SR_API_VERSION ) == P2SR_API_VERSION_MINOR );
		static_assert( P2SR_API_VERSION == 0x00010000u );

		// the loader's check, as a function of its two inputs.
		bool compatible( std::uint32_t client_version, std::uint32_t mod_version ) {
			return P2SR_API_COMPATIBLE( client_version, mod_version );
		}

		std::uint32_t version_of( std::uint32_t major, std::uint32_t minor ) {
			return ( major << 16 ) | minor;
		}

		// same major and a newer or equal client minor loads; anything else
		// is refused.
		bool test_compatibility( ) {
			if( !compatible( version_of( 1, 5 ), version_of( 1, 2 ) ) || !compatible( version_of( 1, 2 ), version_of( 1, 2 ) ) )
				return false;
			if( compatible( version_of( 1, 0 ), version_of( 1, 2 ) ) || compatible( version_of( 2, 0 ), version_of( 1, 2 ) ) )
				return false;

			return !compatible( version_of( 1, 2 ), version_of( 2, 0 ) ) && compatible( P2SR_API_VERSION, P2SR_API_VERSION );
		}

		// a struct filled by an older side reports only the fields it knew.
		bool test_has_field( ) {
			p2sr_api_t api{ };
			api.m_size = sizeof( api );
			if( !P2SR_HAS_FIELD( p2sr_api_t, &api, store_get ) || !P2SR_HAS_FIELD( p2sr_api_t, &api, log ) )
				return false;

			api.m_size = static_cast< std::uint32_t >( offsetof( p2sr_api_t, store_get ) );
			if( P2SR_HAS_FIELD( p2sr_api_t, &api, store_get ) || !P2SR_HAS_FIELD( p2sr_api_t, &api, store_set ) )
				return false;

			p2sr_mod_t mod{ };
			mod.m_size = static_cast< std::uint32_t >( offsetof( p2sr_mod_t, m_api_version ) );

			return !P2SR_HAS_FIELD( p2sr_mod_t, &mod, m_api_version ) && P2SR_HAS_FIELD( p2sr_mod_t, &mod, m_data_folder );
		}

		// the game state mirror carries the same data as the client's snapshot:
		// a field-by-field copy fits and the map name has the same limit.
		bool test_game_state_mirror( ) {
			constexpr char map[]{ "sp_a2_bts1" };
			game_state_t   state{ };
			std::memcpy( state.m_map, map, sizeof( map ) );
			state.m_player.m_buttons = button_jump | button_duck;

			p2sr_game_state_t mirror{ };
			mirror.m_size = sizeof( mirror );
			std::memcpy( mirror.m_map, state.m_map, sizeof( mirror.m_map ) );
			mirror.m_player.m_buttons = state.m_player.m_buttons;

			return std::strcmp( mirror.m_map, "sp_a2_bts1" ) == 0 && ( mirror.m_player.m_buttons & P2SR_BUTTON_JUMP ) && ( mirror.m_player.m_buttons & P2SR_BUTTON_DUCK );
		}

		// the entry point's name and type are what the loader looks up.
		bool test_entry_point( ) {
			p2sr_mod_init_fn_t init{ };

			return std::strcmp( P2SR_MOD_INIT_NAME, "p2sr_mod_init" ) == 0 && init == nullptr;
		}

		namespace fs = std::filesystem;

		// the engine's console as the loader sees it: commands and cvars by name.
		class FakeConsole final : public mods::ModConsole {
		public:
			struct command_t {
				command_fn_t m_callback;
				void*        m_context;
			};

			bool add_command( const char* name, const char*, command_fn_t callback, void* context ) override {
				return m_commands.emplace( name, command_t{ callback, context } ).second;
			}
			void remove_command( const char* name ) override {
				m_commands.erase( name );
			}
			bool add_cvar( const char* name, const char*, const char* value ) override {
				return m_cvars.emplace( name, value ).second;
			}
			void remove_cvar( const char* name ) override {
				m_cvars.erase( name );
			}
			const char* cvar_text( const char* name ) override {
				const auto found = m_cvars.find( name );
				return found == m_cvars.end( ) ? nullptr : found->second.c_str( );
			}
			bool set_cvar_text( const char* name, const char* value ) override {
				const auto found = m_cvars.find( name );
				if( found == m_cvars.end( ) )
					return false;
				found->second = value;
				return true;
			}

			// as the console would run it: arguments[ 0 ] is the command.
			bool run( const char* name, const char* argument ) {
				const auto found = m_commands.find( name );
				if( found == m_commands.end( ) )
					return false;
				const char* arguments[]{ name, argument };
				found->second.m_callback( found->second.m_context, 2, arguments );
				return true;
			}

			std::map< std::string, command_t >   m_commands;
			std::map< std::string, std::string > m_cvars;
		};

		// a user data folder in the temp directory with test_mod (the real
		// built library) and mods that must not load.
		struct mod_folder_t {
			fs::path m_root;

			mod_folder_t( ) {
				std::error_code error;
				m_root = fs::temp_directory_path( error ) / ( "p2sr_test_mods_" + std::to_string( std::chrono::steady_clock::now( ).time_since_epoch( ).count( ) ) );
				fs::create_directories( m_root / "mods", error );
			}

			~mod_folder_t( ) {
				std::error_code error;
				fs::remove_all( m_root, error );
			}

			void write( const char* mod, const char* file, const std::string& text ) const {
				std::error_code error;
				fs::create_directories( m_root / "mods" / mod, error );
				std::ofstream( m_root / "mods" / mod / file, std::ios::binary ) << text;
			}

			bool install_test_mod( ) const {
				std::error_code error;
				const fs::path  target = m_root / "mods" / "test_mod";
				fs::create_directories( target, error );
				for( const char* file : { "mod.json", "panel.rml", "counter.rml" } )
					fs::copy_file( fs::u8path( P2SR_TEST_MOD_FOLDER ) / file, target / file, fs::copy_options::overwrite_existing, error );
				const fs::path library = fs::u8path( P2SR_TEST_MOD_LIBRARY );
				fs::copy_file( library, target / library.filename( ), fs::copy_options::overwrite_existing, error );
				return !error;
			}

			std::string path( ) const {
				return m_root.u8string( );
			}
		};

		std::string manifest( const char* id, const char* extra ) {
			return std::string( R"({ "id": ")" ) + id + R"(", "name": "x", "version": "1.0.0", "author": "a", "api_version": "1.0", "platforms": ["windows", "linux"], "run_status": "allowed")" + extra + " }";
		}

		bool test_manifest( ) {
			std::string          error;
			mods::mod_manifest_t read;
			const std::string    good = manifest( "jump_counter", R"(, "native": { "windows": "bin/a.dll", "linux": "bin/a.so" }, "hud_elements": [ { "id": "count", "document": "count.rml", "label": "Count", "x": 0.5 } ], "stylesheets": ["theme.rcss"])" );
			const bool           ok   = mods::parse_manifest( good.data( ), good.size( ), read, error ) && read.m_id == "jump_counter" && read.m_api_major == 1 && read.m_windows && read.m_linux &&
			                read.native( ) && read.m_hud_elements.size( ) == 1 && read.m_hud_elements[ 0 ].m_x == 0.5f && read.m_stylesheets.size( ) == 1;

			const auto fails = [ & ]( const std::string& text, const char* expected ) {
				return !mods::parse_manifest( text.data( ), text.size( ), read, error ) && error.find( expected ) != std::string::npos;
			};
			return ok && fails( manifest( "X", "" ), "\"id\"" ) && fails( manifest( "ok_id", R"(, "native": { "windows": "a.dll" })" ), "every OS" ) &&
			       fails( manifest( "ok_id", R"(, "native": { "windows": "../a.dll", "linux": "a.so" })" ), "inside the mod folder" ) && fails( manifest( "ok_id", R"(, "extra": 1)" ), "unknown key" ) &&
			       fails( "{", "JSON" ) && fails( R"({ "id": "ok_id" })", "missing" ) &&
			       fails( manifest( "ok_id", R"(, "screens": [ { "id": "s", "document": "s.html", "title": "S" } ])" ), ".rml" );
		}

		std::string stored( Store& store, const char* key ) {
			std::string value;
			return store.mod_get( "test_mod", key, value ) ? value : std::string( "(none)" );
		}

		// test_mod (the real library) and four mods that must not load.
		bool test_loader( ) {
			mod_folder_t folder;
			if( !folder.install_test_mod( ) )
				return false;
			folder.write( "broken", "mod.json", "{ not json" );
			folder.write( "future", "mod.json", manifest( "future", "" ).replace( manifest( "future", "" ).find( "\"1.0\"" ), 5, "\"2.0\"" ) );
			folder.write( "no_library", "mod.json", manifest( "no_library", R"(, "native": { "windows": "gone.dll", "linux": "gone.so" })" ) );
			folder.write( "wrong_name", "mod.json", manifest( "other_name", "" ) );
			folder.write( "theme", "mod.json", manifest( "theme", R"(, "screens": [ { "id": "about", "document": "about.rml", "title": "About" } ])" ) );

			Events      events;
			Config      config;
			Store       store;
			Ui          ui;
			FakeConsole console;
			std::string log;
			if( !store.open( folder.path( ).c_str( ) ) )
				return false;

			mods::mod_services_t services{ };
			services.m_events      = &events;
			services.m_config      = &config;
			services.m_store       = &store;
			services.m_ui          = &ui;
			services.m_console     = &console;
			const std::string user = folder.path( );
			services.m_user_data   = user.c_str( );
			services.m_mode        = run_mode_t::run;
			services.m_log_context = &log;
			services.m_log         = []( void* context, const char* line ) {
                *static_cast< std::string* >( context ) += std::string( line ) + "\n";
			};

			mods::ModLoader loader;
			if( !loader.start( services ) )
				return false;

			// the five folders, sorted, each with its outcome.
			const std::vector< mods::mod_status_t > status = loader.status( );
			const auto                              find   = [ & ]( const char* id ) -> const mods::mod_status_t* {
                for( const mods::mod_status_t& entry : status )
                    if( entry.m_id == id )
                        return &entry;
                return nullptr;
			};
			const bool statuses = status.size( ) == 6 && find( "test_mod" ) && find( "test_mod" )->m_loaded && find( "test_mod" )->m_native && !find( "test_mod" )->m_active &&
			                      !find( "broken" )->m_loaded && find( "broken" )->m_error.find( "JSON" ) != std::string::npos && find( "future" )->m_error.find( "2.0" ) != std::string::npos &&
			                      find( "no_library" )->m_error.find( "missing" ) != std::string::npos && find( "wrong_name" )->m_error.find( "folder" ) != std::string::npos &&
			                      find( "theme" )->m_loaded && !find( "theme" )->m_native && loader.unverified_loaded( );
			if( !statuses ) {
				for( const mods::mod_status_t& entry : status )
					std::printf( "  %s loaded=%d %s\n", entry.m_id.c_str( ), entry.m_loaded, entry.m_error.c_str( ) );
				return false;
			}

			// every API call during init answered as the header says, and
			// registrations carry the mod id.
			const setting_id_t jumps = config.find( "test_mod_jumps" );
			const bool         init  = stored( store, "init_failures" ) == "0" && console.m_commands.count( "test_mod_count" ) == 1 && console.m_cvars[ "test_mod_speed" ] == "7" &&
			                  jumps != invalid_setting && config.integer( jumps ) == 5 && std::strcmp( config.info( jumps )->m_owner, "test_mod" ) == 0 && stored( store, "hello" ) == "world" &&
			                  stored( store, "removed" ) == "(none)" && stored( store, "run_mode" ) == "0" && ui.showing( "test_mod_about" ) == false &&
			                  log.find( "[p2sr:test_mod] init" ) != std::string::npos && log.find( "every call answered as expected" ) != std::string::npos;
			if( !init ) {
				std::printf( "  init_failures=%s\n%s", stored( store, "init_failures" ).c_str( ), log.c_str( ) );
				return false;
			}

			// practice only: in Run mode no events reach it and its command refuses.
			game_state_t state{ };
			state.m_tick = 77;
			events.dispatch( level_start_event_t{ "sp_a1_intro1", 10 } );
			events.dispatch( frame_event_t{ 1, 0.016f, &state } );
			console.run( "test_mod_count", "a" );
			const bool off = stored( store, "last_map" ) == "(none)" && stored( store, "frames" ) == "(none)" && stored( store, "commands" ) == "(none)" &&
			                 log.find( "off in Run mode" ) != std::string::npos && events.listener_count( event_t::frame ) == 1;

			// in practice mode it gets everything.
			events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			events.dispatch( level_start_event_t{ "sp_a1_intro1", 10 } );
			events.dispatch( frame_event_t{ 2, 0.016f, &state } );
			events.dispatch( cm_timer_stop_event_t{ 90, 80, true } );
			console.run( "test_mod_count", "hello" );
			config.set_integer( jumps, 7 );
			bool on = stored( store, "mode" ) == "1" && stored( store, "last_map" ) == "sp_a1_intro1" && stored( store, "frames" ) == "1" && stored( store, "frame_tick" ) == "77" &&
			          stored( store, "stop_ticks" ) == "80" && stored( store, "stop_finished" ) == "1" && stored( store, "commands" ) == "1" &&
			          stored( store, "command_argument" ) == "hello" && stored( store, "setting_changes" ) != "(none)";
			for( const mods::mod_status_t& entry : loader.status( ) )
				on = on && ( entry.m_id != "test_mod" || entry.m_active );

			// stopping calls shutdown and takes back what it registered.
			loader.stop( );
			const bool stopped = stored( store, "shutdown" ) == "1" && console.m_commands.empty( ) && console.m_cvars.empty( ) && events.listener_count( event_t::frame ) == 0 &&
			                     events.listener_count( event_t::level_start ) == 0 && !loader.unverified_loaded( );
			store.close( );

			return off && on && stopped;
		}

		// -p2sr_safe loads nothing, and no mod means no frame listener at all.
		bool test_safe_mode( ) {
			mod_folder_t folder;
			if( !folder.install_test_mod( ) )
				return false;

			Events               events;
			FakeConsole          console;
			mods::mod_services_t services{ };
			const std::string    user = folder.path( );
			services.m_events         = &events;
			services.m_console        = &console;
			services.m_user_data      = user.c_str( );
			services.m_safe_mode      = true;

			mods::ModLoader loader;
			const bool      safe = loader.start( services ) && loader.status( ).size( ) == 1 && !loader.status( )[ 0 ].m_loaded &&
			                  loader.status( )[ 0 ].m_error.find( "safe mode" ) != std::string::npos && console.m_commands.empty( ) && events.listener_count( event_t::frame ) == 0;
			loader.stop( );

			mods::ModLoader none;
			services.m_safe_mode = false;
			services.m_user_data = nullptr;
			const bool empty     = none.start( services ) && none.status( ).empty( ) && events.listener_count( event_t::frame ) == 0;

			return safe && empty && none.api( ).m_version == P2SR_API_VERSION && none.api( ).m_size == sizeof( p2sr_api_t ) && none.api( ).store_get != nullptr;
		}

		constexpr test_t tests[]{
		    { "mod api compatibility", test_compatibility },
		    { "mod api has field", test_has_field },
		    { "mod api game state mirror", test_game_state_mirror },
		    { "mod api entry point", test_entry_point },
		    { "mod manifest", test_manifest },
		    { "mod loader", test_loader },
		    { "mod safe mode", test_safe_mode },
		};
	}

	// mods tests go here, in this file only.
	test_table_t mods_tests( ) noexcept {
		return make_table( tests );
	}
}
