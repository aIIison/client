#include "../sdk/p2sr_mod.h"
#include "client_ids.h"
#include "config.h"
#include "events.h"
#include "feature_table.h"
#include "game_state.h"
#include "demos/plugin_data_host.h"
#include "mod_loader.h"
#include "mod_manifest.h"
#include "mods_screen.h"
#include "screen_input.h"
#include "settings/settings_model.h"
#include "settings/settings_screen.h"
#include "sha256.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "ui.h"
#include "ui_backend.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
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
		static_assert( std::is_standard_layout_v< p2sr_game_state_t > &&
		               std::is_trivially_copyable_v< p2sr_game_state_t > );
		static_assert( std::is_standard_layout_v< p2sr_frame_event_t > );

		// the C mirrors use the client's numbering, so the loader converts by casting; a change to either
		// side breaks the build here. client_shutdown, coop level timing and crouch_fly aren't mirrored.
		static_assert( P2SR_EVENT_COUNT == static_cast< int >( event_t::client_shutdown ) &&
		               event_count == P2SR_EVENT_COUNT + 4 );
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
		static_assert( P2SR_EVENT_TIMER_START == static_cast< int >( event_t::timer_start ) );
		static_assert( P2SR_EVENT_TIMER_SPLIT == static_cast< int >( event_t::timer_split ) );
		static_assert( P2SR_EVENT_TIMER_RESET == static_cast< int >( event_t::timer_reset ) );
		static_assert( P2SR_EVENT_TIMER_FINISH == static_cast< int >( event_t::timer_finish ) );
		static_assert( P2SR_TIMER_CHALLENGE_MODE == static_cast< int >( timer_kind_t::challenge_mode ) );
		static_assert( P2SR_TIMER_FULLGAME == static_cast< int >( timer_kind_t::fullgame ) );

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
		static_assert( P2SR_BUTTON_ATTACK == button_attack && P2SR_BUTTON_JUMP == button_jump &&
		               P2SR_BUTTON_DUCK == button_duck );
		static_assert( P2SR_BUTTON_FORWARD == button_forward && P2SR_BUTTON_BACK == button_back &&
		               P2SR_BUTTON_USE == button_use );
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

		// 1.1's timer events; the double sits at 16 on every compiler.
		static_assert( sizeof( p2sr_timer_start_event_t ) == 20 );
		static_assert( sizeof( p2sr_timer_split_event_t ) == 28 );
		static_assert( sizeof( p2sr_timer_reset_event_t ) == 12 );
		static_assert( offsetof( p2sr_timer_finish_event_t, m_seconds ) == 16 );
		static_assert( sizeof( p2sr_timer_finish_event_t ) == 24 );

		// v1.0's table: three header fields, then 40 functions, ending at
		// store_get; 1.1 appends two and 1.2 four. new functions only ever go
		// at the end.
		static_assert( offsetof( p2sr_api_t, log ) == 12 );
		static_assert( offsetof( p2sr_api_t, store_get ) == 12 + 39 * sizeof( void* ) );
		static_assert( offsetof( p2sr_api_t, timer_ticks ) == 12 + 40 * sizeof( void* ) );
		static_assert( offsetof( p2sr_api_t, register_demo_data ) == 12 + 42 * sizeof( void* ) );
		static_assert( sizeof( p2sr_api_t ) == 12 + 46 * sizeof( void* ) );

		// the version packs major and minor and unpacks them again.
		static_assert( P2SR_API_MAJOR( P2SR_API_VERSION ) == P2SR_API_VERSION_MAJOR );
		static_assert( P2SR_API_MINOR( P2SR_API_VERSION ) == P2SR_API_VERSION_MINOR );
		static_assert( P2SR_API_VERSION == 0x00010002u );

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
			if( !compatible( version_of( 1, 5 ), version_of( 1, 2 ) ) ||
			    !compatible( version_of( 1, 2 ), version_of( 1, 2 ) ) )
				return false;

			if( compatible( version_of( 1, 0 ), version_of( 1, 2 ) ) ||
			    compatible( version_of( 2, 0 ), version_of( 1, 2 ) ) )
				return false;

			return !compatible( version_of( 1, 2 ), version_of( 2, 0 ) ) &&
			       compatible( P2SR_API_VERSION, P2SR_API_VERSION );
		}

		// a struct filled by an older side reports only the fields it knew.
		bool test_has_field( ) {
			// a whole struct has every field; a smaller size hides the later ones.
			p2sr_api_t api{ };
			api.m_size = sizeof( api );

			if( !P2SR_HAS_FIELD( p2sr_api_t, &api, store_get ) || !P2SR_HAS_FIELD( p2sr_api_t, &api, log ) )
				return false;

			api.m_size = static_cast< std::uint32_t >( offsetof( p2sr_api_t, store_get ) );

			if( P2SR_HAS_FIELD( p2sr_api_t, &api, store_get ) || !P2SR_HAS_FIELD( p2sr_api_t, &api, store_set ) )
				return false;

			p2sr_mod_t mod{ };
			mod.m_size = static_cast< std::uint32_t >( offsetof( p2sr_mod_t, m_api_version ) );

			return !P2SR_HAS_FIELD( p2sr_mod_t, &mod, m_api_version ) &&
			       P2SR_HAS_FIELD( p2sr_mod_t, &mod, m_data_folder );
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

			return std::strcmp( mirror.m_map, "sp_a2_bts1" ) == 0 && ( mirror.m_player.m_buttons & P2SR_BUTTON_JUMP ) &&
			       ( mirror.m_player.m_buttons & P2SR_BUTTON_DUCK );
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

		// the demo stamps as the mod API's demo data reaches them (1.2): one
		// name per library, the first claim only.
		class FakeDemoData final : public demos::PluginDataHost {
		public:
			bool register_name( const char* library, const char* name, std::uint8_t ) override {
				if( m_names > 0 )
					return false;

				++m_names;
				m_library = library;
				m_name    = name;

				return true;
			}

			bool write( const char*, const void*, std::size_t ) override {
				return false;
			}

			bool recording( ) const override {
				return false;
			}

			void set_start_listener( start_fn_t listener, void* ) override {
				m_start = listener != nullptr;
			}

			void libraries_changed( ) override {
				++m_changes;
			}

			std::string m_library;
			std::string m_name;
			int         m_names{ };
			int         m_changes{ };
			bool        m_start{ };
		};

		// a user data folder in the temp directory with test_mod (the real
		// built library) and mods that must not load.
		struct mod_folder_t {
			TempFolder m_folder{ "mods" };
			fs::path   m_root = fs::u8path( m_folder.path( ) );

			mod_folder_t( ) {
				std::error_code error;
				fs::create_directories( m_root / "mods", error );
			}

			void write( const char* mod, const char* file, const std::string& text ) const {
				const fs::path  path = m_root / "mods" / mod / fs::u8path( file );
				std::error_code error;
				fs::create_directories( path.parent_path( ), error );
				write_file( path.u8string( ), text );
			}

			bool install_test_mod( ) const {
				std::error_code error;
				const fs::path  target = m_root / "mods" / "test_mod";
				fs::create_directories( target, error );

				for( const char* file : { "mod.json", "panel.rml", "counter.rml" } )
					fs::copy_file( fs::u8path( P2SR_TEST_MOD_FOLDER ) / file, target / file,
					               fs::copy_options::overwrite_existing, error );

				const fs::path library = fs::u8path( P2SR_TEST_MOD_LIBRARY );
				fs::copy_file( library, target / library.filename( ), fs::copy_options::overwrite_existing, error );

				return !error;
			}

			// a folder the SDK's helper laid out, as it would be installed.
			bool install( const char* laid_out ) const {
				std::error_code error;
				const fs::path  source = fs::u8path( laid_out );
				fs::copy( source, m_root / "mods" / source.filename( ),
				          fs::copy_options::recursive | fs::copy_options::overwrite_existing, error );

				return !error;
			}

			std::string path( ) const {
				return m_root.u8string( );
			}
		};

		// the test mod's library as install_test_mod put it in a folder.
		std::string test_mod_library( const mod_folder_t& folder ) {
			return folder.path( ) + "/mods/test_mod/" + fs::u8path( P2SR_TEST_MOD_LIBRARY ).filename( ).u8string( );
		}

		std::string manifest( const char* id, const char* extra ) {
			return std::string( R"({ "id": ")" ) + id +
			       R"(", "name": "x", "version": "1.0.0", "author": "a", "api_version": "1.0", "platforms": ["windows", "linux"], "run_status": "allowed")" +
			       extra + " }";
		}

		bool refused_for( const std::string& text, const char* expected ) {
			std::string          error;
			mods::mod_manifest_t read;

			return !mods::parse_manifest( text.data( ), text.size( ), read, error ) &&
			       error.find( expected ) != std::string::npos;
		}

		bool test_manifest( ) {
			// a manifest with every part reads back.
			std::string          error;
			mods::mod_manifest_t read;
			const std::string    good = manifest(
                "jump_counter",
                R"(, "native": { "windows": "bin/a.dll", "linux": "bin/a.so" }, "hud_elements": [ { "id": "count", "document": "count.rml", "label": "Count", "x": 0.5 } ], "stylesheets": ["theme.rcss"])" );
			const bool ok = mods::parse_manifest( good.data( ), good.size( ), read, error ) &&
			                read.m_id == "jump_counter" && read.m_api_major == 1 && read.m_windows && read.m_linux &&
			                read.native( ) && read.m_hud_elements.size( ) == 1 &&
			                read.m_hud_elements[ 0 ].m_x == 0.5f && read.m_stylesheets.size( ) == 1;

			// each broken one is refused, and says why.
			return ok && refused_for( manifest( "X", "" ), "\"id\"" ) &&
			       refused_for( manifest( "ok_id", R"(, "native": { "windows": "a.dll" })" ), "every OS" ) &&
			       refused_for( manifest( "ok_id", R"(, "native": { "windows": "../a.dll", "linux": "a.so" })" ),
			                    "inside the mod folder" ) &&
			       refused_for( manifest( "ok_id", R"(, "extra": 1)" ), "unknown key" ) && refused_for( "{", "JSON" ) &&
			       refused_for( R"({ "id": "ok_id" })", "missing" ) &&
			       refused_for(
			           manifest( "ok_id", R"(, "screens": [ { "id": "s", "document": "s.html", "title": "S" } ])" ),
			           ".rml" );
		}

		std::string stored( Store& store, const char* key ) {
			std::string value;
			return store.mod_get( "test_mod", key, value ) ? value : std::string( "(none)" );
		}

		// a log or status callback: adds the line to the string.
		void append_line( void* context, const char* line ) {
			*static_cast< std::string* >( context ) += std::string( line ) + "\n";
		}

		// what p2sr_status prints about the mods.
		std::string printed_status( mods::ModLoader& loader ) {
			std::string printed;
			loader.print_status( &append_line, &printed );

			return printed;
		}

		const mods::mod_status_t* find_mod( const std::vector< mods::mod_status_t >& status, const char* id ) {
			for( const mods::mod_status_t& entry : status ) {
				if( entry.m_id == id )
					return &entry;
			}

			return nullptr;
		}

		// the client's side of the loader tests: the folder with the mods and the services they get.
		struct loader_bench_t {
			mod_folder_t    m_folder;
			Events          m_events;
			Config          m_config;
			Store           m_store;
			Ui              m_ui;
			FakeConsole     m_console;
			std::string     m_log;
			FakeDemoData    m_demo_data;
			std::string     m_user = m_folder.path( );
			mods::ModLoader m_loader;

			// the services as the loader gets them, in Run mode.
			mods::mod_services_t services( ) {
				mods::mod_services_t services{ };
				services.m_events      = &m_events;
				services.m_config      = &m_config;
				services.m_store       = &m_store;
				services.m_ui          = &m_ui;
				services.m_console     = &m_console;
				services.m_demo_data   = &m_demo_data;
				services.m_user_data   = m_user.c_str( );
				services.m_mode        = run_mode_t::run;
				services.m_log_context = &m_log;
				services.m_log         = &append_line;

				return services;
			}
		};

		// folders that each fail for one reason, and a theme that loads.
		void write_loader_mods( const mod_folder_t& folder ) {
			folder.write( "broken", "mod.json", "{ not json" );
			folder.write(
			    "future", "mod.json",
			    manifest( "future", "" ).replace( manifest( "future", "" ).find( "\"1.0\"" ), 5, "\"2.0\"" ) );
			folder.write( "no_library", "mod.json",
			              manifest( "no_library", R"(, "native": { "windows": "gone.dll", "linux": "gone.so" })" ) );
			folder.write( "wrong_name", "mod.json", manifest( "other_name", "" ) );
			folder.write( "hud", "mod.json", manifest( "hud", "" ) );
			folder.write( "settings", "mod.json", manifest( "settings", "" ) );
			folder.write(
			    "theme", "mod.json",
			    manifest(
			        "theme",
			        R"(, "screens": [ { "id": "about", "document": "about.rml", "title": "About" } ], "stylesheets": ["accent.rcss"], "fonts": ["fonts/face.ttf"])" ) );
			folder.write( "theme", "accent.rcss", ".button.primary { background-color: #FF9A4D; }" );
			folder.write( "theme", "fonts/face.ttf", "not a real font: the UI isn't drawing in tests" );
			folder.write( "no_style", "mod.json", manifest( "no_style", R"(, "stylesheets": ["gone.rcss"])" ) );
		}

		bool loader_reports_every_folder( loader_bench_t& bench ) {
			mods::ModLoader& loader = bench.m_loader;

			// the folders, sorted, each with its outcome.
			const std::vector< mods::mod_status_t > status = loader.status( );

			const bool statuses = status.size( ) == 9 && find_mod( status, "test_mod" ) &&
			                      find_mod( status, "test_mod" )->m_loaded &&
			                      find_mod( status, "test_mod" )->m_native &&
			                      !find_mod( status, "test_mod" )->m_active &&
			                      !find_mod( status, "broken" )->m_loaded &&
			                      find_mod( status, "broken" )->m_error.find( "JSON" ) != std::string::npos &&
			                      find_mod( status, "future" )->m_error.find( "2.0" ) != std::string::npos &&
			                      find_mod( status, "no_library" )->m_error.find( "missing" ) != std::string::npos &&
			                      find_mod( status, "wrong_name" )->m_error.find( "folder" ) != std::string::npos &&
			                      find_mod( status, "hud" )->m_error.find( "reserved" ) != std::string::npos &&
			                      find_mod( status, "settings" )->m_error.find( "reserved" ) != std::string::npos &&
			                      find_mod( status, "theme" )->m_loaded && !find_mod( status, "theme" )->m_native &&
			                      find_mod( status, "no_style" )->m_error == "the file gone.rcss is missing" &&
			                      loader.unverified_loaded( );

			if( !statuses ) {
				for( const mods::mod_status_t& entry : status )
					std::printf( "  %s loaded=%d %s\n", entry.m_id.c_str( ), entry.m_loaded, entry.m_error.c_str( ) );

				return false;
			}

			return true;
		}

		// every API call during init answered as the header says, and registrations carry the mod id.
		bool init_calls_answered( loader_bench_t& bench ) {
			Config&       config    = bench.m_config;
			Store&        store     = bench.m_store;
			Ui&           ui        = bench.m_ui;
			FakeConsole&  console   = bench.m_console;
			std::string&  log       = bench.m_log;
			FakeDemoData& demo_data = bench.m_demo_data;

			// jumps sets m_per_profile, which is ignored: it registers as one value like any setting.
			const setting_id_t jumps = config.find( "test_mod_jumps" );

			const bool init =
			    stored( store, "init_failures" ) == "0" && console.m_commands.count( "test_mod_count" ) == 1 &&
			    console.m_cvars[ "test_mod_speed" ] == "7" && jumps != invalid_setting &&
			    config.integer( jumps ) == 5 && std::strcmp( config.info( jumps )->m_owner, "test_mod" ) == 0 &&
			    stored( store, "hello" ) == "world" && stored( store, "removed" ) == "(none)" &&
			    stored( store, "run_mode" ) == "0" && ui.showing( "test_mod_about" ) == false &&
			    log.find( "[p2sr:test_mod] init" ) != std::string::npos &&
			    log.find( "every call answered as expected" ) != std::string::npos &&
			    stored( store, "demo_data_name" ) == "1" && demo_data.m_names == 1 && demo_data.m_name == "TestMod" &&
			    demo_data.m_library.find( "test_mod" ) != std::string::npos && demo_data.m_start &&
			    demo_data.m_changes >= 1;

			if( !init ) {
				std::printf( "  init_failures=%s\n%s", stored( store, "init_failures" ).c_str( ), log.c_str( ) );
				return false;
			}

			return true;
		}

		// practice only: in Run mode no events reach it and its command refuses.
		bool mod_is_off_in_run_mode( loader_bench_t& bench ) {
			Events&      events  = bench.m_events;
			Store&       store   = bench.m_store;
			FakeConsole& console = bench.m_console;
			std::string& log     = bench.m_log;

			game_state_t state{ };
			state.m_tick = 77;

			// a level, a frame and its command.
			events.dispatch( level_start_event_t{ "sp_a1_intro1", 10 } );
			events.dispatch( frame_event_t{ 1, 0.016f, &state } );
			console.run( "test_mod_count", "a" );

			const bool off = stored( store, "last_map" ) == "(none)" && stored( store, "frames" ) == "(none)" &&
			                 stored( store, "commands" ) == "(none)" &&
			                 log.find( "off in Run mode" ) != std::string::npos &&
			                 events.listener_count( event_t::frame ) == 1 &&
			                 events.listener_count( event_t::entity_input ) == 1;

			return off;
		}

		// in practice mode it gets everything.
		bool mod_gets_everything_in_practice( loader_bench_t& bench ) {
			Events&          events  = bench.m_events;
			Config&          config  = bench.m_config;
			Store&           store   = bench.m_store;
			FakeConsole&     console = bench.m_console;
			mods::ModLoader& loader  = bench.m_loader;

			const setting_id_t jumps = config.find( "test_mod_jumps" );
			game_state_t       state{ };
			state.m_tick = 77;

			// the mode changes, then every event goes by.
			events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			events.dispatch( level_start_event_t{ "sp_a1_intro1", 10 } );
			events.dispatch( frame_event_t{ 2, 0.016f, &state } );
			events.dispatch( cm_timer_stop_event_t{ 90, 80, true } );
			events.dispatch( timer_start_event_t{ timer_kind_t::fullgame, "sp_a1_intro1", "fullgame:sp", 12 } );
			events.dispatch( timer_split_event_t{ timer_kind_t::challenge_mode, "Door", 1, 300, 120, true } );
			events.dispatch( timer_reset_event_t{ timer_kind_t::fullgame, 45 } );
			events.dispatch( timer_finish_event_t{ timer_kind_t::challenge_mode, 600, 1.0f / 60.0f, 10.0 } );
			events.dispatch( entity_input_event_t{ "door", "prop_door", "Open", "", 33 } );
			console.run( "test_mod_count", "hello" );
			config.set_integer( jumps, 7 );

			// the commands, settings and events reached it.
			bool on = stored( store, "mode" ) == "1" && stored( store, "last_map" ) == "sp_a1_intro1" &&
			          stored( store, "frames" ) == "1" && stored( store, "frame_tick" ) == "77" &&
			          stored( store, "stop_ticks" ) == "80" && stored( store, "stop_finished" ) == "1" &&
			          stored( store, "commands" ) == "1" && stored( store, "command_argument" ) == "hello" &&
			          stored( store, "setting_changes" ) != "(none)";

			// the timer events arrive converted (1.1), and set_status shows on the mod's line.
			on = on && stored( store, "timer_start" ) == "1 sp_a1_intro1 fullgame:sp 12" &&
			     stored( store, "timer_split" ) == "0 Door 1 300 120 1" && stored( store, "timer_reset" ) == "1 45" &&
			     stored( store, "timer_finish" ) == "0 600 10.000 0" && stored( store, "last_input" ) == "door Open 33";

			for( const mods::mod_status_t& entry : loader.status( ) )
				on = on && ( entry.m_id != "test_mod" || ( entry.m_active && entry.m_status_text == "ready" ) );

			// status says it is loaded, unverified.
			on = on && printed_status( loader ).find( "loaded (unverified): ready" ) != std::string::npos;

			return on;
		}

		// stopping calls shutdown and takes back what it registered, its screen too: removed, not only closed.
		bool stop_takes_everything_back( loader_bench_t& bench, bool& opened ) {
			Events&          events  = bench.m_events;
			Store&           store   = bench.m_store;
			Ui&              ui      = bench.m_ui;
			FakeConsole&     console = bench.m_console;
			mods::ModLoader& loader  = bench.m_loader;

			opened = ui.open( "test_mod_panel" ) && ui.showing( "test_mod_panel" );
			loader.stop( );
			const bool stopped = stored( store, "shutdown" ) == "1" && console.m_commands.empty( ) &&
			                     console.m_cvars.empty( ) && events.listener_count( event_t::frame ) == 0 &&
			                     events.listener_count( event_t::level_start ) == 0 &&
			                     events.listener_count( event_t::entity_input ) == 0 && !loader.unverified_loaded( ) &&
			                     !ui.showing( "test_mod_panel" );

			return stopped;
		}

		const char* screen_step( ui_command_t::kind_t kind ) {
			switch( kind ) {
				case ui_command_t::kind_t::remove_screen:
					return "remove ";
				case ui_command_t::kind_t::add_screen:
					return "add ";
				case ui_command_t::kind_t::open:
					return "open ";
				case ui_command_t::kind_t::close:
					return "close ";
				default:
					return "other ";
			}
		}

		// what was queued for one screen, in order.
		std::string queued_screen_steps( const char* screen ) {
			std::string screen_steps;

			for( const auto& queued : UiBackend::instance( ).queued_commands( ) ) {
				if( queued.second != screen )
					continue;

				screen_steps += screen_step( queued.first );
			}

			return screen_steps;
		}

		// loaded again, the mod adds its screen again (see "ui screen entries") and stopping removes it. the
		// shared UI queue is never drained in tests, so it still holds the screen's commands to read.
		bool screen_comes_and_goes_again( loader_bench_t& bench, bool opened ) {
			mods::ModLoader& loader = bench.m_loader;

			const mods::mod_services_t services = bench.services( );

			// start and stop a second time.
			bool restarted = loader.start( services );

			for( const mods::mod_status_t& entry : loader.status( ) )
				restarted = restarted && ( entry.m_id != "test_mod" || entry.m_loaded );

			loader.stop( );
			const std::string screen_steps = queued_screen_steps( "test_mod_panel" );

			const std::string expected = "open remove add open close remove ";

			// open and remove from before, then add, open, close and remove from this start.
			const bool screens = opened && restarted && screen_steps.size( ) >= expected.size( ) &&
			                     screen_steps.compare( screen_steps.size( ) - expected.size( ), expected.size( ),
			                                           expected ) == 0;
			if( !screens )
				std::printf( "  opened=%d restarted=%d screen steps: %s\n", opened, restarted, screen_steps.c_str( ) );

			return screens;
		}

		// test_mod (the real library), a theme and the mods that must not load.
		bool test_loader( ) {
			loader_bench_t bench;

			if( !bench.m_folder.install_test_mod( ) )
				return false;

			write_loader_mods( bench.m_folder );

			// load them all.
			if( !bench.m_store.open( bench.m_folder.path( ).c_str( ) ) )
				return false;

			if( !bench.m_loader.start( bench.services( ) ) )
				return false;

			if( !loader_reports_every_folder( bench ) || !init_calls_answered( bench ) )
				return false;

			// off in Run mode, on in practice, then taken down and up again.
			const bool off     = mod_is_off_in_run_mode( bench );
			const bool on      = mod_gets_everything_in_practice( bench );
			bool       opened  = false;
			const bool stopped = stop_takes_everything_back( bench, opened );
			const bool screens = screen_comes_and_goes_again( bench, opened );

			bench.m_store.close( );

			return off && on && stopped && screens;
		}

		// -p2sr_safe loads nothing, and no mod means no frame listener at all.
		bool test_safe_mode( ) {
			// in safe mode the test mod is listed and not loaded.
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
			const bool      safe = loader.start( services ) && loader.status( ).size( ) == 1 &&
			                  !loader.status( )[ 0 ].m_loaded &&
			                  loader.status( )[ 0 ].m_off.find( "safe mode" ) != std::string::npos &&
			                  console.m_commands.empty( ) && events.listener_count( event_t::frame ) == 0;
			loader.stop( );

			// with no user data there is nothing to load or listen to.
			mods::ModLoader none;
			services.m_safe_mode = false;
			services.m_user_data = nullptr;

			// no mod listens to entity inputs, so the loader doesn't either.
			const bool empty = none.start( services ) && none.status( ).empty( ) &&
			                   events.listener_count( event_t::frame ) == 0 &&
			                   events.listener_count( event_t::entity_input ) == 0;

			return safe && empty && none.api( ).m_version == P2SR_API_VERSION &&
			       none.api( ).m_size == sizeof( p2sr_api_t ) && none.api( ).store_get != nullptr;
		}

		// both loaded: the theme as content, the value mod's library with its settings and HUD element.
		bool examples_are_registered( mods::ModLoader& loader, const hud::HudRegistry& registry,
		                              const Config& config ) {
			const std::vector< mods::mod_status_t > status = loader.status( );

			return !status[ 0 ].m_native && status[ 1 ].m_native && loader.unverified_loaded( ) &&
			       registry.count( ) == 2 && config.find( "hud_hud_value_top_speed_visible" ) != invalid_setting &&
			       config.find( "hud_hud_theme_big_timer_x" ) != invalid_setting &&
			       config.find( "mods.hud_value" ) != invalid_setting;
		}

		// the HUD document loads when it is added, so the data model it binds must be queued before it,
		// and every name it shows must be a value the mod publishes.
		struct binding_t {
			std::size_t m_model_at{ };
			std::size_t m_element_at{ };
			std::size_t m_bindings{ };
			bool        m_bound{ };
		};

		binding_t hud_value_binding( mods::ModLoader& loader, std::size_t first_queued ) {
			const auto  queued   = UiBackend::instance( ).queued_commands( );
			std::size_t model_at = queued.size( ), element_at = queued.size( );

			// where the value's model and the element's add were queued.
			for( std::size_t index = first_queued; index < queued.size( ); ++index ) {
				if( queued[ index ].first == ui_command_t::kind_t::create_model &&
				    queued[ index ].second == "hud_value" && model_at == queued.size( ) )
					model_at = index;

				if( queued[ index ].first == ui_command_t::kind_t::add_hud &&
				    queued[ index ].second == "hud_value_top_speed" && element_at == queued.size( ) )
					element_at = index;
			}

			// every {{ name }} in the document is a value the mod has.
			const std::string rml = read_text( std::string( P2SR_HUD_VALUE_FOLDER ) + "/top_speed.rml" );
			std::size_t       bindings{ };
			bool              resolved = !rml.empty( );

			for( std::size_t open = rml.find( "{{" ); open != std::string::npos; open = rml.find( "{{", open + 2 ) ) {
				const std::size_t close = rml.find( "}}", open );
				if( close == std::string::npos ) {
					resolved = false;
					break;
				}

				std::string name = rml.substr( open + 2, close - open - 2 ), shown;
				name.erase( 0, name.find_first_not_of( " 	" ) );
				name.erase( name.find_last_not_of( " 	" ) + 1 );
				resolved = resolved && loader.value_text( "hud_value", name.c_str( ), shown );
				++bindings;
			}

			const bool bound = model_at < element_at && element_at < queued.size( ) && resolved && bindings == 1;

			return { model_at, element_at, bindings, bound };
		}

		// the top speed the mod shows after a frame at this velocity.
		std::string top_speed_after( mods::ModLoader& loader, Events& events, float x, float y ) {
			game_state_t state{ };
			state.m_player.m_known    = true;
			state.m_player.m_velocity = { x, y, 0.0f };
			events.dispatch( frame_event_t{ 1, 0.016f, &state } );
			std::string text;

			return loader.value_text( "hud_value", "top_speed", text ) ? text : std::string( "(none)" );
		}

		bool both_examples_loaded( mods::ModLoader& loader ) {
			// both are listed and loaded.
			const std::vector< mods::mod_status_t > status = loader.status( );
			if( status.size( ) != 2 || status[ 0 ].m_id != "hud_theme" || status[ 1 ].m_id != "hud_value" ) {
				std::printf( "  %u mods\n", static_cast< unsigned >( status.size( ) ) );
				return false;
			}

			for( const mods::mod_status_t& entry : status ) {
				if( mods::mod_state( entry ) != mods::mod_state_t::loaded ) {
					std::printf( "  %s: %s\n", entry.m_id.c_str( ), entry.m_error.c_str( ) );
					return false;
				}
			}

			return true;
		}

		// the examples as the SDK's helper laid them out: the content mod and the native one load, the
		// native one's value follows the frames, and both HUD elements join the HUD with their settings.
		bool test_examples( ) {
			// both examples installed as laid out.
			mod_folder_t folder;

			if( !folder.install( P2SR_HUD_THEME_FOLDER ) || !folder.install( P2SR_HUD_VALUE_FOLDER ) )
				return false;

			Events            events;
			Config            config;
			Ui                ui;
			hud::HudRegistry  registry;
			const std::string user = folder.path( );
			registry.install( ui, &config );

			mods::mod_services_t services{ };
			services.m_events    = &events;
			services.m_config    = &config;
			services.m_ui        = &ui;
			services.m_hud       = &registry;
			services.m_user_data = user.c_str( );
			services.m_mode      = run_mode_t::run;

			// the UI queue is shared by every test and never drained, so only what this start queues counts:
			// an earlier test's client may load a leftover copy of the example from its own mods folder.
			const std::size_t first_queued = UiBackend::instance( ).queued_commands( ).size( );

			mods::ModLoader loader;

			if( !loader.start( services ) )
				return false;

			if( !both_examples_loaded( loader ) )
				return false;

			const bool      kinds   = examples_are_registered( loader, registry, config );
			const binding_t binding = hud_value_binding( loader, first_queued );

			// the top speed of the attempt: it only grows, and a new attempt starts over.
			events.dispatch( level_start_event_t{ "sp_a2_bts1", 1 } );
			const bool speed = top_speed_after( loader, events, 3.0f, 4.0f ) == "5" &&
			                   top_speed_after( loader, events, 0.0f, 0.0f ) == "5" &&
			                   top_speed_after( loader, events, 300.0f, 400.0f ) == "500";
			events.dispatch( restart_event_t{ "sp_a2_bts1", 2 } );
			const bool restarted = top_speed_after( loader, events, 0.0f, 1.0f ) == "1";

			// p2sr_status names both.
			const std::string lines = printed_status( loader );
			const bool printed      = lines.find( "2 found, 2 loaded, unverified mods loaded" ) != std::string::npos &&
			                     lines.find( "hud_theme" ) != std::string::npos &&
			                     lines.find( "native   loaded (unverified)" ) != std::string::npos;

			// unloading takes the elements back out of the registry.
			loader.stop( );

			if( !kinds || !binding.m_bound || !speed || !restarted || !printed )
				std::printf(
				    "  kinds=%d bound=%d (model %zu, element %zu, bindings %zu) speed=%d restarted=%d printed=%d\n%s",
				    kinds, binding.m_bound, binding.m_model_at, binding.m_element_at, binding.m_bindings, speed,
				    restarted, printed, lines.c_str( ) );

			return kinds && binding.m_bound && speed && restarted && printed && registry.count( ) == 0;
		}

		// a mod's switch: off keeps it from loading at the next start, the
		// settings list leaves it to the Mods page, and a change since the
		// start shows as pending.
		bool test_switch( ) {
			mod_folder_t folder;
			folder.write( "theme", "mod.json", manifest( "theme", "" ) );

			Events            events;
			Config            config;
			const std::string user = folder.path( );

			mods::mod_services_t services{ };
			services.m_events    = &events;
			services.m_config    = &config;
			services.m_user_data = user.c_str( );

			mods::ModLoader loader;

			// it starts on; switching it off waits for the next start.
			loader.start( services );
			const setting_id_t on     = config.find( "mods.theme" );
			const bool         loaded = on != invalid_setting && config.toggle( on ) && loader.status( )[ 0 ].m_loaded;
			const bool switched = config.set_toggle( on, false ) && mods::switch_pending( loader.status( )[ 0 ] ) &&
			                      !loader.status( )[ 0 ].m_enabled;

			// the next start reads it.
			loader.start( services );
			const mods::mod_status_t off  = loader.status( )[ 0 ];
			const bool               kept = mods::mod_state( off ) == mods::mod_state_t::off &&
			                  off.m_off.find( "switched off" ) != std::string::npos && !mods::switch_pending( off ) &&
			                  config.find( "mods.theme" ) == on;
			config.set_toggle( on, true );
			const bool back = mods::switch_pending( loader.status( )[ 0 ] ) && loader.status( )[ 0 ].m_enabled;
			loader.stop( );

			// the settings list leaves out the mod switches: one section, one setting.
			config.add( { "timer_visible", "client", "Timer", "Show the timer", "Shows the timer.",
			              setting_type_t::toggle, 1.0, 0.0, 0.0, nullptr } );
			settings::SettingsModel list( config );
			list.rebuild( );
			bool hidden = *list.section_count( ) == 1 && *list.row_count( ) == 2;

			for( std::size_t index = 0; index < *list.row_count( ); ++index )
				hidden = hidden && std::strcmp( list.rows( )[ index ].m_label, "x" ) != 0;

			return loaded && switched && kept && back && hidden;
		}

		const mods::mod_status_t* find_party( const std::vector< mods::mod_status_t >& all, const char* id,
		                                      bool first_party ) {
			for( const mods::mod_status_t& mod : all ) {
				if( mod.m_id == id && mod.m_first_party == first_party )
					return &mod;
			}

			return nullptr;
		}

		// whether the Mods page's row for this mod says built in; false with no mod.
		bool row_says_built_in( const mods::mod_status_t* mod ) {
			mods::mod_row_t row{ };

			if( mod )
				mods::mod_row( *mod, row );

			return row.m_first_party;
		}

		// without a client folder only the user's mods load.
		bool only_user_mods_load( mods::ModLoader& loader, mods::mod_services_t services ) {
			services.m_client_folder = nullptr;
			loader.start( services );
			bool only_user = loader.status( ).size( ) == 2;

			for( const mods::mod_status_t& mod : loader.status( ) )
				only_user = only_user && !mod.m_first_party && mod.m_loaded;

			loader.stop( );

			return only_user;
		}

		// a native first-party mod ships with the client: it doesn't turn the run badge to "unverified
		// mods"; the same mod as a user's does once it is off the list (test_first_party_hash).
		bool shipped_native_mod_is_verified( mods::ModLoader& loader, Events& events ) {
			mod_folder_t native;

			if( !native.install_test_mod( ) )
				return false;

			const std::string native_path = native.path( );
			std::string       hash;

			if( !file_sha256( test_mod_library( native ), hash ) )
				return false;

			// a list that names its hash, and one that names nothing.
			const mods::first_party_mod_t list[]{ { "test_mod", hash.c_str( ) }, { nullptr, nullptr } };
			const mods::first_party_mod_t none[]{ { nullptr, nullptr } };
			FakeConsole                   console;
			mods::mod_services_t          bare{ };
			bare.m_events           = &events;
			bare.m_console          = &console;
			bare.m_client_folder    = native_path.c_str( );
			bare.m_first_party_mods = list;

			// without user data it can't load.
			loader.start( bare );
			const bool no_data = loader.status( ).size( ) == 1 && !loader.status( )[ 0 ].m_loaded &&
			                     loader.status( )[ 0 ].m_error.find( "user data" ) != std::string::npos;

			// with it, it is first-party and verified.
			const mod_folder_t empty_user;
			const std::string  empty_path = empty_user.path( );
			bare.m_user_data              = empty_path.c_str( );
			loader.start( bare );
			const bool verified = loader.status( ).size( ) == 1 && loader.status( )[ 0 ].m_loaded &&
			                      loader.status( )[ 0 ].m_first_party && !loader.unverified_loaded( );
			loader.stop( );

			// as a user's mod off the list it is unverified.
			bare.m_client_folder    = nullptr;
			bare.m_user_data        = native_path.c_str( );
			bare.m_first_party_mods = none;
			loader.start( bare );
			const bool unverified = loader.status( ).size( ) == 1 && loader.status( )[ 0 ].m_loaded &&
			                        loader.unverified_loaded( );
			loader.stop( );

			return no_data && verified && unverified;
		}

		// the client folder's mods load like the user's and are marked first-party; a user mod with the
		// same id is refused with a reason instead of loading twice.
		bool test_first_party( ) {
			// a client folder and a user folder sharing one id.
			mod_folder_t client;
			client.write( "builtin", "mod.json", manifest( "builtin", "" ) );
			client.write( "shared", "mod.json", manifest( "shared", "" ) );
			mod_folder_t user;
			user.write( "shared", "mod.json", manifest( "shared", "" ) );
			user.write( "own", "mod.json", manifest( "own", "" ) );

			Events            events;
			Config            config;
			const std::string client_path = client.path( ), user_path = user.path( );

			mods::mod_services_t services{ };
			services.m_events        = &events;
			services.m_config        = &config;
			services.m_user_data     = user_path.c_str( );
			services.m_client_folder = client_path.c_str( );

			mods::ModLoader loader;

			if( !loader.start( services ) )
				return false;
			const std::vector< mods::mod_status_t > all     = loader.status( );
			const mods::mod_status_t*               builtin = find_party( all, "builtin", true );
			const mods::mod_status_t*               shared  = find_party( all, "shared", true );
			const mods::mod_status_t*               clash   = find_party( all, "shared", false );
			const mods::mod_status_t*               own     = find_party( all, "own", false );
			const bool loaded = all.size( ) == 4 && builtin && builtin->m_loaded && shared && shared->m_loaded && own &&
			                    own->m_loaded;
			const bool refused = clash && !clash->m_loaded && mods::mod_state( *clash ) == mods::mod_state_t::failed &&
			                     clash->m_error.find( "ships with the client" ) != std::string::npos &&
			                     clash->m_switch == invalid_setting;
			const bool switchable = builtin && builtin->m_switch != invalid_setting &&
			                        config.find( "mods.builtin" ) == builtin->m_switch;

			// the Mods page shows it as built in.
			const bool shown = row_says_built_in( builtin ) && !row_says_built_in( own );
			loader.stop( );

			const bool only_user = only_user_mods_load( loader, services );
			const bool badge     = shipped_native_mod_is_verified( loader, events );

			return loaded && refused && switchable && shown && only_user && badge;
		}

		// the one loaded mod is test_mod, first-party or not, and everything that reports it agrees.
		bool only_test_mod( mods::ModLoader& loader, bool first_party ) {
			const std::vector< mods::mod_status_t > all    = loader.status( );
			const std::vector< mods::native_mod_t > native = loader.native_mods( );
			mods::mod_row_t                         row{ };

			if( all.size( ) == 1 )
				mods::mod_row( all[ 0 ], row );

			return all.size( ) == 1 && all[ 0 ].m_loaded && all[ 0 ].m_first_party == first_party &&
			       loader.unverified_loaded( ) != first_party && row.m_unverified != first_party &&
			       row.m_first_party == first_party && native.size( ) == 1 && native[ 0 ].m_id == "test_mod" &&
			       native[ 0 ].m_sha256 == all[ 0 ].m_sha256 && native[ 0 ].m_first_party == first_party;
		}

		// flips one bit of the file's last byte (padding, so a library still loads).
		bool flip_last_byte( const std::string& path ) {
			std::string bytes;

			if( !read_file( path, bytes ) || bytes.empty( ) )
				return false;

			bytes.back( ) = static_cast< char >( bytes.back( ) ^ 1 );

			return write_file( path, bytes );
		}

		// a content mod has no library: no hash, never unverified.
		bool content_mod_is_never_unverified( mods::ModLoader& loader, mods::mod_services_t services ) {
			mod_folder_t content;
			content.write( "theme", "mod.json", manifest( "theme", "" ) );
			const std::string content_path = content.path( );
			services.m_client_folder       = content_path.c_str( );
			loader.start( services );
			const std::vector< mods::mod_status_t > themes = loader.status( );
			const bool plain = themes.size( ) == 1 && themes[ 0 ].m_loaded && themes[ 0 ].m_sha256.empty( ) &&
			                   loader.native_mods( ).empty( ) && !loader.unverified_loaded( );
			loader.stop( );

			return plain;
		}

		// a native mod is first-party only when its library hashes to the list's entry for its id,
		// wherever it sits; else the run has "unverified mods". each is listed with its hash for demos.
		bool test_first_party_hash( ) {
			mod_folder_t       client;
			const mod_folder_t user;

			if( !client.install_test_mod( ) )
				return false;

			const std::string library = test_mod_library( client );
			std::string       hash;

			if( !file_sha256( library, hash ) || hash.size( ) != 64 )
				return false;

			// a list naming this library's hash, and one naming another mod.
			const mods::first_party_mod_t list[]{
			    { "livesplit", "00" }, { "test_mod", hash.c_str( ) }, { nullptr, nullptr } };
			const mods::first_party_mod_t others[]{ { "livesplit", hash.c_str( ) }, { nullptr, nullptr } };

			Events               events;
			FakeConsole          console;
			const std::string    client_path = client.path( ), user_path = user.path( );
			mods::mod_services_t services{ };
			services.m_events           = &events;
			services.m_console          = &console;
			services.m_user_data        = user_path.c_str( );
			services.m_client_folder    = client_path.c_str( );
			services.m_first_party_mods = list;

			mods::ModLoader loader;

			// the matching hash: first-party, and listed with it.
			loader.start( services );
			const bool matched = only_test_mod( loader, true ) && loader.native_mods( )[ 0 ].m_sha256 == hash;
			loader.stop( );

			// the same file with its last byte changed.
			if( !flip_last_byte( library ) )
				return false;

			loader.start( services );
			const bool changed = only_test_mod( loader, false ) && loader.native_mods( )[ 0 ].m_sha256 != hash;
			loader.stop( );

			// put the byte back.
			if( !flip_last_byte( library ) )
				return false;

			// in the client's folder, the hash right, but the list doesn't name it.
			services.m_first_party_mods = others;
			loader.start( services );
			const bool unlisted = only_test_mod( loader, false );
			loader.stop( );

			const bool plain = content_mod_is_never_unverified( loader, services );

			return matched && changed && unlisted && plain;
		}

		// the build's own list (cmake/first_party_mods.cmake) names the
		// LiveSplit bridge with the hash of the library this build made.
		bool test_build_first_party_list( ) {
			// the bridge's manifest and its library's hash.
			const fs::path       folder = fs::u8path( P2SR_LIVESPLIT_FOLDER );
			std::string          text;
			mods::mod_manifest_t manifest;
			std::string          error;

			if( !read_file( ( folder / "mod.json" ).u8string( ), text ) ||
			    !mods::parse_manifest( text.data( ), text.size( ), manifest, error ) )
				return false;

			std::string hash;

			if( !file_sha256( ( folder / fs::u8path( mods::native_library( manifest ) ) ).u8string( ), hash ) )
				return false;

			const mods::first_party_mod_t* list = mods::build_first_party_mods( );
			std::size_t                    count{ };

			for( const mods::first_party_mod_t* entry = list; entry->m_id; ++entry )
				++count;

			return count >= 1 && mods::first_party( list, "livesplit", hash ) &&
			       !mods::first_party( list, "livesplit", std::string( 64, '0' ) ) &&
			       !mods::first_party( list, "test_mod", hash ) && !mods::first_party( nullptr, "livesplit", hash );
		}

		// three mods as the loader would report them: loaded, practice only and broken.
		std::vector< mods::mod_status_t > sample_status( Config& config ) {
			std::vector< mods::mod_status_t > mods( 3 );
			mods[ 0 ].m_id = mods[ 0 ].m_name = "jumps";
			mods[ 0 ].m_version               = "1.2.0";
			mods[ 0 ].m_loaded = mods[ 0 ].m_active = mods[ 0 ].m_native = true;
			mods[ 1 ].m_id = mods[ 1 ].m_name = "noclip_helper";
			mods[ 1 ].m_loaded = mods[ 1 ].m_practice_only = true;
			mods[ 2 ].m_id                                 = "broken";
			mods[ 2 ].m_error                              = "mod.json isn't valid JSON";

			for( std::size_t index = 0; index < 2; ++index ) {
				mods[ index ].m_switch           = mods::add_switch( config, mods[ index ].m_id, mods[ index ].m_name );
				mods[ index ].m_enabled_at_start = true;
				mods[ index ].m_enabled          = config.toggle( mods[ index ].m_switch );
			}

			return mods;
		}

		std::vector< mods::mod_status_t > sample_page_status( void* context ) {
			return sample_status( *static_cast< Config* >( context ) );
		}

		// the Mods page's sources over the sample mods.
		mods::mods_sources_t page_sources( Ui& ui, Config& config, settings::SettingsScreen& settings ) {
			mods::mods_sources_t sources{ };
			sources.m_ui       = &ui;
			sources.m_config   = &config;
			sources.m_settings = &settings;
			sources.m_folder   = "C:/user data/mods";
			sources.m_context  = &config;
			sources.m_status   = &sample_page_status;

			return sources;
		}

		// the Mods page: a row per mod with its state, a switch that saves and
		// says it waits for the next start, and its place in Settings.
		bool test_mods_screen( ) {
			// a Mods page over three mods: loaded, practice only and broken.
			Ui                       ui;
			Config                   config;
			Events                   events;
			settings::SettingsScreen settings( config, ui );
			mods::ModsScreen         screen;

			if( !settings.install( ) )
				return false;

			// its sources, with the sample mods as the loader's status.
			mods::mods_sources_t sources = page_sources( ui, config, settings );
			sources.m_events             = &events;

			if( !screen.install( sources ) )
				return false;

			// a row per mod with its state, and the page in Settings.
			const mods::mod_row_t* rows  = screen.rows( );
			const bool             shown = screen.row_count( ) == 3 &&
			                   rows[ 0 ].m_state == static_cast< std::int32_t >( mods::mod_state_t::loaded ) &&
			                   rows[ 0 ].m_native &&
			                   rows[ 1 ].m_state == static_cast< std::int32_t >( mods::mod_state_t::off_in_run ) &&
			                   std::strstr( rows[ 1 ].m_detail, "Practice" ) &&
			                   rows[ 2 ].m_state == static_cast< std::int32_t >( mods::mod_state_t::failed ) &&
			                   std::strcmp( rows[ 2 ].m_detail, "mod.json isn't valid JSON" ) == 0 &&
			                   !rows[ 2 ].m_switchable &&
			                   std::strcmp( screen.status_text( ), "2 loaded, 1 failed" ) == 0;
			const bool page = settings.page_count( ) == 1 && std::strcmp( settings.pages( )[ 0 ].m_id, "mods" ) == 0;

			// switching the loaded mod off waits for the next start; the broken one has no switch.
			const bool toggled = screen.toggle( 0 ) && !config.toggle( config.find( "mods.jumps" ) ) &&
			                     screen.rows( )[ 0 ].m_pending &&
			                     std::strstr( screen.rows( )[ 0 ].m_note, "next start" ) && !screen.toggle( 2 ) &&
			                     !screen.toggle( 9 );

			// installing again (a client restart) keeps one page.
			screen.remove( );
			const bool again = screen.install( sources ) && settings.page_count( ) == 1;
			screen.remove( );

			return shown && page && toggled && again;
		}

		// a Settings screen with the Mods page in it.
		struct mods_page_t {
			Ui                       m_ui;
			Config                   m_config;
			settings::SettingsScreen m_settings{ m_config, m_ui };
			mods::ModsScreen         m_screen;
		};

		bool count_quit( void* context ) {
			++*static_cast< std::size_t* >( context );
			return true;
		}

		bool keys_move_the_focus( mods_page_t& page ) {
			mods::ModsScreen& screen = page.m_screen;

			// every state is in words.
			const mods::mod_row_t* rows  = screen.rows( );
			const bool             words = std::strcmp( rows[ 0 ].m_state_name, "Loaded" ) == 0 &&
			                   std::strcmp( rows[ 1 ].m_state_name, "Off in Run mode" ) == 0 &&
			                   std::strcmp( rows[ 2 ].m_state_name, "Error" ) == 0;

			// the first press shows the focus, the next ones move it; End and Home go to the ends.
			screen.key( ui_key::down );
			const bool shown = screen.focused( ) == 0 && rows[ 0 ].m_focused;
			screen.key( ui_key::down );
			const bool moved = screen.focused( ) == 1 && rows[ 1 ].m_focused && !rows[ 0 ].m_focused;
			screen.key( ui_key::end );
			const bool end = screen.focused( ) == 2;
			screen.key( ui_key::down );
			const bool stays = screen.focused( ) == 2;
			screen.key( ui_key::home );
			const bool home = screen.focused( ) == 0;

			return words && shown && moved && end && stays && home;
		}

		bool keys_work_the_switch( mods_page_t& page ) {
			Config&           config = page.m_config;
			mods::ModsScreen& screen = page.m_screen;

			// Right on a mod that is on changes nothing; Left switches it off, Enter back on.
			const setting_id_t jumps = config.find( "mods.jumps" );
			screen.key( ui_key::right );
			const bool kept = config.toggle( jumps ) && !screen.rows( )[ 0 ].m_pending;
			screen.key( ui_key::left );
			const bool off = !config.toggle( jumps ) && screen.rows( )[ 0 ].m_pending;

			return kept && off;
		}

		bool quit_asks_first( mods_page_t& page, const std::size_t& quits ) {
			const setting_id_t     jumps  = page.m_config.find( "mods.jumps" );
			Ui&                    ui     = page.m_ui;
			Config&                config = page.m_config;
			mods::ModsScreen&      screen = page.m_screen;
			const mods::mod_row_t* rows   = screen.rows( );

			// a changed switch offers to quit: the first press asks, Escape takes it back, Enter quits.
			const bool asked = !screen.quit( ) && screen.confirming( ) && quits == 0;
			screen.key( ui_key::escape );
			const bool backed = !screen.confirming( ) && ui.showing( mods::ModsScreen::screen_id ) && quits == 0;
			screen.quit( );
			screen.key( ui_key::enter );
			const bool quit = quits == 1 && !screen.confirming( ) && !rows[ 0 ].m_enabled;
			screen.key( ui_key::enter );
			const bool on = config.toggle( jumps ) && !screen.rows( )[ 0 ].m_pending && !screen.quit( ) &&
			                !screen.confirming( );

			return asked && backed && quit && on;
		}

		bool search_opens_the_mod( mods_page_t& page ) {
			Ui&                       ui       = page.m_ui;
			settings::SettingsScreen& settings = page.m_settings;
			mods::ModsScreen&         screen   = page.m_screen;

			// the search lists a mod under the page; opening it focuses that mod.
			settings.set_query( "noclip" );
			const settings::search_result_t* match = settings.search( ).first_match( );
			const bool                       found = match && std::strcmp( match->m_label, "noclip_helper" ) == 0 &&
			                   settings.open_result( static_cast< std::size_t >( match->m_index ) ) &&
			                   screen.focused( ) == 1 && ui.showing( mods::ModsScreen::screen_id );

			return found;
		}

		bool page_keys_turn_pages( mods_page_t& page ) {
			Ui&               ui     = page.m_ui;
			mods::ModsScreen& screen = page.m_screen;

			// Page Up finds no page before Mods; Page Down turns to General.
			screen.key( ui_key::page_up );
			const bool first = ui.showing( mods::ModsScreen::screen_id ) &&
			                   !ui.showing( settings::SettingsScreen::screen_id );
			screen.key( ui_key::page_down );
			const bool turned = first && !ui.showing( mods::ModsScreen::screen_id ) &&
			                    ui.showing( settings::SettingsScreen::screen_id );

			return turned;
		}

		// every mod in one list, its state in words; the keyboard works it as Settings' list does,
		// the search finds a mod by its name, and "Quit to apply" asks before it quits.
		bool test_mods_page_keys( ) {
			// the same page with a quit callback that counts.
			mods_page_t page;
			std::size_t quits{ };

			if( !page.m_settings.install( ) )
				return false;

			mods::mods_sources_t sources = page_sources( page.m_ui, page.m_config, page.m_settings );
			sources.m_quit               = &count_quit;
			sources.m_quit_context       = &quits;

			if( !page.m_screen.install( sources ) || !page.m_screen.open( ) )
				return false;

			// each part goes on from where the one before left the page.
			const bool focus    = keys_move_the_focus( page );
			const bool switched = keys_work_the_switch( page );
			const bool quit     = quit_asks_first( page, quits );
			const bool found    = search_opens_the_mod( page );
			const bool turned   = page_keys_turn_pages( page );
			page.m_screen.remove( );

			return focus && switched && quit && found && turned;
		}

		// a page row of the shown mod's settings, by its label; null for none.
		const settings::row_t* mod_settings_row( const settings::SettingsScreen& settings, const char* label ) {
			const settings::SettingsModel& rows = settings.page_model( );
			for( std::size_t index = 0; index < *rows.row_count( ); ++index ) {
				if( std::strcmp( rows.rows( )[ index ].m_label, label ) == 0 )
					return &rows.rows( )[ index ];
			}

			return nullptr;
		}

		// the two settings the keys change.
		struct jumps_settings_t {
			setting_id_t m_shown{ };
			setting_id_t m_size{ };
		};

		jumps_settings_t add_jumps_settings( Config& config ) {
			jumps_settings_t ids;

			// what the loader adds for a mod's own settings: "jumps" has two, the others none.
			ids.m_shown = config.add( { "jumps_shown", "jumps", "Display", "Show the jumps", "Counts the jumps.",
			                            setting_type_t::toggle, 1.0, 0.0, 0.0, nullptr } );
			ids.m_size  = config.add( { "jumps_size", "jumps", "Display", "Counter size", "How big the count is.",
			                            setting_type_t::decimal, 1.0, 0.5, 2.0, nullptr } );
			config.add( { "jumps_reset", "jumps", "Binds", "Reset the count", "Starts at zero.", setting_type_t::key,
			              0.0, 0.0, 0.0, nullptr } );

			return ids;
		}

		bool mod_settings_page_is_gone( mods_page_t& page ) {
			settings::SettingsScreen& settings = page.m_settings;

			// no Mod settings page anywhere in Settings: the list has none, the navigation lists Mods.
			bool listed = false;

			for( std::size_t index = 0; index < settings.model( ).page_count( ); ++index )
				listed = listed || std::strcmp( settings.model( ).pages( )[ index ].m_id, "mod_settings" ) == 0 ||
				         std::strcmp( settings.model( ).pages( )[ index ].m_id, "mods" ) == 0;

			return !listed && settings.page_count( ) == 1 && std::strcmp( settings.pages( )[ 0 ].m_id, "mods" ) == 0;
		}

		bool navigation_opens_mod_settings( mods_page_t& page ) {
			Ui&                       ui       = page.m_ui;
			settings::SettingsScreen& settings = page.m_settings;
			mods::ModsScreen&         screen   = page.m_screen;

			// only the mod with settings offers them.
			const mods::mod_row_t* rows    = screen.rows( );
			const bool             buttons = rows[ 0 ].m_settings && !rows[ 1 ].m_settings && !rows[ 2 ].m_settings &&
			                     !screen.open_settings( 1 ) && !screen.open_settings( 2 ) &&
			                     !screen.open_settings( 9 ) && screen.viewing( ) == -1;

			// the navigation opens them: that mod's rows only, under its sections.
			screen.pick( 0 );
			const bool picked = screen.viewing( ) == 0 && mod_settings_row( settings, "Show the jumps" ) &&
			                    mod_settings_row( settings, "Reset the count" ) &&
			                    mod_settings_row( settings, "Display" ) &&
			                    !mod_settings_row( settings, "Show the timer" ) && settings.highlight( ) == -1;

			// Back returns to the list at that mod.
			screen.back( );
			const bool back = screen.viewing( ) == -1 && screen.focused( ) == 0 &&
			                  ui.showing( mods::ModsScreen::screen_id );

			// the settings button does the same; Esc goes back, the ring on the mod.
			const bool button = screen.open_settings( 0 ) && screen.viewing( ) == 0;
			screen.key( ui_key::escape );
			const bool escaped = screen.viewing( ) == -1 && screen.focused( ) == 0 && rows[ 0 ].m_focused &&
			                     ui.showing( mods::ModsScreen::screen_id );

			// a mod without settings in the navigation: its row, in the list.
			screen.open_settings( 0 );
			screen.pick( 1 );
			const bool row = screen.viewing( ) == -1 && screen.focused( ) == 1 && rows[ 1 ].m_focused;

			return buttons && picked && back && button && escaped && row;
		}

		bool keys_work_mod_settings( mods_page_t& page, const jumps_settings_t& ids ) {
			Ui&                       ui       = page.m_ui;
			Config&                   config   = page.m_config;
			settings::SettingsScreen& settings = page.m_settings;
			mods::ModsScreen&         screen   = page.m_screen;
			const setting_id_t        shown    = ids.m_shown;
			const setting_id_t        size     = ids.m_size;

			// Shift+Enter on the focused mod opens its settings with the keys on
			// the first row; Left switches it off, Down moves on, Right steps.
			screen.key( ui_key::up );
			screen.key( ui_key::enter, true );
			const bool keyed = screen.viewing( ) == 0 && settings.page_model( ).focused( ) == shown;
			screen.key( ui_key::left );
			screen.key( ui_key::down );
			screen.key( ui_key::right );
			const bool worked = !config.toggle( shown ) && settings.page_model( ).focused( ) == size &&
			                    config.decimal( size ) > 1.0f && ui.showing( mods::ModsScreen::screen_id );
			screen.key( ui_key::escape );
			const bool left = screen.viewing( ) == -1 && ui.showing( mods::ModsScreen::screen_id );

			return keyed && worked && left;
		}

		bool search_opens_mod_settings( mods_page_t& page, const jumps_settings_t& ids ) {
			Ui&                       ui       = page.m_ui;
			settings::SettingsScreen& settings = page.m_settings;
			mods::ModsScreen&         screen   = page.m_screen;
			const setting_id_t        shown    = ids.m_shown;
			const setting_id_t        size     = ids.m_size;

			// the search finds a mod's setting under its name and opens its
			// settings there, the row highlighted; from the list's page too.
			settings.set_query( "counter size" );
			const settings::search_result_t* match = settings.search( ).first_match( );
			const bool                       found = match && std::strcmp( match->m_label, "Counter size" ) == 0 &&
			                   settings.open_result( static_cast< std::size_t >( match->m_index ) ) &&
			                   screen.viewing( ) == 0 && settings.highlight( ) == static_cast< std::int32_t >( size ) &&
			                   ui.showing( mods::ModsScreen::screen_id );
			screen.back( );
			const bool cleared = settings.highlight( ) == -1;
			settings.show( -1 );
			settings.set_query( "show the jumps" );
			match                = settings.search( ).first_match( );
			const bool from_list = match && settings.open_result( static_cast< std::size_t >( match->m_index ) ) &&
			                       screen.viewing( ) == 0 &&
			                       settings.highlight( ) == static_cast< std::int32_t >( shown ) &&
			                       ui.showing( mods::ModsScreen::screen_id ) &&
			                       !ui.showing( settings::SettingsScreen::screen_id );

			return found && cleared && from_list;
		}

		// a mod's settings show on the Mods page: the navigation and the settings button open them, Back
		// and Esc return to the list, the keys work the rows, and the search opens them at the row.
		bool test_mods_page_settings( ) {
			mods_page_t page;

			if( !page.m_settings.install( ) )
				return false;

			const jumps_settings_t ids = add_jumps_settings( page.m_config );

			if( !page.m_screen.install( page_sources( page.m_ui, page.m_config, page.m_settings ) ) ||
			    !page.m_screen.open( ) )
				return false;

			// each part goes on from where the one before left the page.
			const bool gone      = mod_settings_page_is_gone( page );
			const bool navigated = navigation_opens_mod_settings( page );
			const bool keyed     = keys_work_mod_settings( page, ids );
			const bool searched  = search_opens_mod_settings( page, ids );

			// closing the page leaves a mod's settings.
			page.m_screen.close( );
			const bool closed = page.m_screen.viewing( ) == -1 && !page.m_ui.showing( mods::ModsScreen::screen_id );
			page.m_screen.remove( );

			return gone && navigated && keyed && searched && closed;
		}

		// every name the client binds is reserved, whole ids and a mod's "<id>_<name>" screens alike.
		bool test_client_ids( ) {
			// every listed id is reserved.
			const std::vector< std::string >& ids = mods::client_ids( );
			bool                              ok  = ids.size( ) >= 30;

			for( const std::string& id : ids )
				ok = ok && mods::client_id( id );

			// a mod "main" with a screen "menu" would shadow the main menu, and a mod
			// "game_options" with "video" the first game options page.
			ok = ok && mods::client_id( "main_menu" ) && mods::client_id( "game_options_video" ) &&
			     mods::client_id( "cm" ) && mods::client_id( "fullgame_menu" ) && mods::client_id( "trigger_editor" ) &&
			     mods::client_id( "hud" ) && mods::client_id( "settings" );

			return ok && !mods::client_id( "theme" ) && !mods::client_id( "theme_about" );
		}

		constexpr test_t tests[]{
		    { "mod api compatibility", test_compatibility },
		    { "mod api has field", test_has_field },
		    { "mod api game state mirror", test_game_state_mirror },
		    { "mod api entry point", test_entry_point },
		    { "mod manifest", test_manifest },
		    { "mod loader", test_loader },
		    { "mod client ids", test_client_ids },
		    { "mod safe mode", test_safe_mode },
		    { "mod examples", test_examples },
		    { "mod switch", test_switch },
		    { "mod first party", test_first_party },
		    { "mod first party by hash", test_first_party_hash },
		    { "mod build first party list", test_build_first_party_list },
		    { "mods screen", test_mods_screen },
		    { "mods page keys, search and quit", test_mods_page_keys },
		    { "mods page settings", test_mods_page_settings },
		};
	}

	// mods tests go here, in this file only.
	test_table_t mods_tests( ) noexcept {
		return make_table( tests );
	}
}
