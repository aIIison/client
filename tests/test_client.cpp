// the client as a whole: its start and end, its rows, settings and a challenge mode run.

#include "boards/boards.h"
#include "bundled_dxvk.h"
#include "client.h"
#include "client/coop_part.h"
#include "client/menus_part.h"
#include "client/run_part.h"
#include "clock.h"
#include "cm_maps.h"
#include "config_file.h"
#include "console.h"
#include "events.h"
#include "feature_table.h"
#include "game_maps.h"
#include "game_options/remembered_cvar.h"
#include "menus/menu_screen.h"
#include "practice/practice_screen.h"
#include "run_mode_test_support.h"
#include "screen_input.h"
#include "settings/settings_model.h"
#include "store_schema.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ui_backend.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <vector>

namespace p2sr::tests {
	namespace {
		void collect_line( void* context, const char* line ) {
			auto* text = static_cast< std::string* >( context );
			*text += line;
			*text += '\n';
		}

		void count_mode_change( void* context, const mode_changed_event_t& event ) {
			auto* counter = static_cast< counter_t* >( context );
			++counter->m_calls;
			counter->m_last_tick = static_cast< std::int32_t >( event.m_mode );
		}

		// a client started here must not go online: a check of the base
		// trigger sets recorded just now makes the next one due tomorrow.
		void skip_trigger_update( const std::string& user_data ) {
			std::error_code error;
			std::filesystem::create_directories( std::filesystem::u8path( user_data ) / "triggers", error );
			write_file( user_data + "/triggers/update.json",
			            "{ \"checked_at\": " + std::to_string( unix_time( ) ) + " }\n" );
		}

		// whether a client started without install problems. Newer DXVK is on
		// by default, and next to the tests there is no bundled DXVK:
		// that one problem is expected.
		bool clean_start( const std::vector< std::string >& errors ) {
			return std::all_of( errors.begin( ), errors.end( ), []( const std::string& error ) {
				return error.rfind( "newer_dxvk: ", 0 ) == 0 &&
				       error.find( boot::bundled_dxvk_file ) != std::string::npos;
			} );
		}

		// the toasts that wait for the UI, which a test never draws.
		std::ptrdiff_t waiting_toasts( ) {
			const auto commands = UiBackend::instance( ).queued_commands( );

			return std::count_if( commands.begin( ), commands.end( ), []( const auto& command ) {
				return command.first == ui_command_t::kind_t::toast;
			} );
		}

		// a client on a new folder creates it and starts a store session.
		bool fresh_client_starts( const std::filesystem::path& root ) {
			namespace fs = std::filesystem;

			// on the heap: two clients don't fit the test's stack together.
			const auto        fresh  = std::make_unique< Client >( );
			const std::string folder = ( root / "data" ).u8string( );
			skip_trigger_update( folder );
			const std::ptrdiff_t toasts = waiting_toasts( );
			const bool           passed = fresh->startup( { folder.c_str( ), false, false } ) && clean_start( fresh->errors( ) ) &&
			                    fs::is_directory( root / "data" ) && waiting_toasts( ) == toasts;

			// a started client has a store session.
			session_stats_t session{ };
			flush( fresh->store( ) );
			const bool in_session = fresh->store( ).session( session ) && session.m_started_at > 0 &&
			                        session.m_attempts == 0;
			fresh->shutdown( );

			return in_session && passed;
		}

		// a client whose log can be written, but no new file beside it, says that nothing is kept.
		bool unwritable_folder_is_told( const std::filesystem::path& root ) {
			const std::string folder = ( root / "unwritable" ).u8string( );
			skip_trigger_update( folder );

			// a folder stands where the client tries to write a file.
			std::error_code error;
			std::filesystem::create_directories( root / "unwritable" / "write_test.txt" / "taken", error );

			const auto           client = std::make_unique< Client >( );
			const std::ptrdiff_t toasts = waiting_toasts( );
			const bool           told   = client->startup( { folder.c_str( ), false, false } ) && waiting_toasts( ) == toasts + 1;
			client->shutdown( );

			// under the startup film every toast waits, also the ones from before it was known.
			UiBackend::instance( ).hold_toasts( true );
			const bool held = waiting_toasts( ) == 0;
			UiBackend::instance( ).hold_toasts( false );

			return told && held && waiting_toasts( ) == toasts + 1;
		}

		// a client starts only with a user data folder, creates it, lists
		// failed installs in p2sr_status, refuses to enable what didn't
		// install, and fires mode_changed.
		bool test_client_lifecycle( ) {
			namespace fs = std::filesystem;
			std::error_code error;

			// a folder to hold the user data.
			const TempFolder temp{ "client" };
			const fs::path   root = fs::u8path( temp.file( "client" ) );

			if( !fresh_client_starts( root ) || !unwritable_folder_is_told( root ) )
				return false;

			// a user data path that is a file can't hold anything, so the
			// failure must be listed.
			fs::create_directories( root, error );
			const fs::path blocker = root / "not_a_folder";
			write_file( blocker.u8string( ), std::string( 1, '\0' ) );
			const std::string blocked = blocker.u8string( );

			// no folder at all fails; a blocked one starts and lists errors.
			Client client;

			if( client.startup( { nullptr, false, false } ) || client.started( ) )
				return false;

			const std::ptrdiff_t toasts = waiting_toasts( );
			if( !client.startup( { blocked.c_str( ), false, false } ) || !client.started( ) )
				return false;

			// a toast says that nothing is kept.
			if( client.errors( ).empty( ) || waiting_toasts( ) != toasts + 1 )
				return false;

			// the status names them.
			std::string status;
			client.print_status( &collect_line, &status );

			if( status.find( "active features: allowed" ) == std::string::npos ||
			    status.find( "the user data folder can't be written" ) == std::string::npos ||
			    status.find( "run history unavailable" ) == std::string::npos ||
			    status.find( "frame_limiter" ) == std::string::npos )
				return false;

			// a row that didn't install takes 0 only; a value out of range is refused.
			if( client.set_feature( feature_t::frame_limiter, 1 ) ||
			    !client.set_feature( feature_t::frame_limiter, 0 ) ||
			    client.set_feature( feature_t::partner_view_fps, 1001 ) )
				return false;

			// the boards install without asking, allowed in run mode. modpacks, on by default, await approval but count
			// only while one is mounted: none is, so the run status stays allowed.
			if( !client.feature_active( feature_t::modpacks ) || !client.feature_active( feature_t::leaderboards ) ||
			    client.run_status( ) != run_status_t::allowed )
				return false;

			// a change of mode fires once.
			counter_t modes;
			client.events( ).add_listener< mode_changed_event_t >( &count_mode_change, &modes );
			client.set_mode( run_mode_t::practice );
			client.set_mode( run_mode_t::practice );

			if( modes.m_calls != 1 || modes.m_last_tick != static_cast< std::int32_t >( run_mode_t::practice ) )
				return false;

			// shutting down twice is harmless.
			client.shutdown( );
			client.shutdown( );

			return !client.started( );
		}

		// p2sr_feature lists, describes and sets rows from the client, with
		// or without the performance fixes.
		bool test_client_feature_command( ) {
			// a started client.
			const TempFolder  temp{ "client_feature" };
			const std::string folder = temp.file( "data" );
			Client            client;

			if( !client.startup( { folder.c_str( ), false, false } ) ||
			    !client.feature_available( feature_t::cm_timer ) )
				return false;

			// no name lists the rows.
			std::string list;
			client.feature_command( 1, "", "", &collect_line, &list );

			if( list.find( "cm_timer" ) == std::string::npos || list.find( "frame_queue_depth" ) == std::string::npos ||
			    list.find( "says what one does" ) == std::string::npos )
				return false;

			// a name describes that row.
			std::string one;
			client.feature_command( 2, "cm_timer", "", &collect_line, &one );

			if( one.find( feature_table[ static_cast< std::size_t >( feature_t::cm_timer ) ].m_help ) ==
			    std::string::npos )
				return false;

			// a value sets it.
			std::string set;
			client.feature_command( 3, "auto_restart", "1", &collect_line, &set );

			if( client.feature( feature_t::auto_restart ) != 1 || set.find( "auto_restart" ) == std::string::npos )
				return false;

			// the two timers never go off.
			std::string kept;
			client.feature_command( 3, "cm_timer", "0", &collect_line, &kept );
			client.feature_command( 3, "autosplitter", "0", &collect_line, &kept );

			if( client.set_feature( feature_t::cm_timer, 0 ) || !client.feature_active( feature_t::cm_timer ) ||
			    !client.feature_active( feature_t::autosplitter ) ||
			    kept.find( "autosplitter is always on" ) == std::string::npos )
				return false;

			// out of range, not a number, an unknown row, too many words, and
			// a row whose fix didn't install: nothing changes.
			std::string refused;
			client.feature_command( 3, "auto_restart", "2", &collect_line, &refused );
			client.feature_command( 3, "auto_restart", "-1", &collect_line, &refused );
			client.feature_command( 2, "no_such_feature", "", &collect_line, &refused );
			client.feature_command( 4, "auto_restart", "0", &collect_line, &refused );
			client.feature_command( 3, "frame_limiter", "1", &collect_line, &refused );
			client.feature_command( 3, "auto_restart", "0", nullptr, nullptr );

			return client.feature( feature_t::auto_restart ) == 1 &&
			       refused.find( "usage: p2sr_feature auto_restart <0..1>" ) != std::string::npos &&
			       refused.find( "frame_limiter is unavailable" ) != std::string::npos;
		}

		// newer_dxvk: next to the tests there is no bundled DXVK, so the row stays off and switchable, p2sr_status says
		// why, and the badge stays legal. switching it later only changes the next start.
		bool test_client_newer_dxvk( ) {
			// a saved config with the row on.
			const TempFolder temp{ "client_dxvk" };
			write_file( temp.file( config_file_name ), "version = 2\nfeature_newer_dxvk = 1\n" );

			// loading the bundled DXVK fails and says which file.
			std::string problem;

			if( boot::load_bundled_dxvk( temp.path( ), problem ) ||
			    problem.find( boot::bundled_dxvk_file ) == std::string::npos )
				return false;

			// the Client's end finishes the file write.
			{
				Client client;

				if( !client.startup( { temp.path( ), false, false } ) ||
				    !settings::FeatureSettings::listed( feature_t::newer_dxvk ) )
					return false;

				// modpacks count only while one is mounted: only newer_dxvk counts here.
				if( client.feature( feature_t::newer_dxvk ) != 0 ||
				    !client.feature_available( feature_t::newer_dxvk ) ||
				    client.run_status( ) != run_status_t::allowed )
					return false;

				std::string status;
				client.print_status( &collect_line, &status );

				if( status.find( std::string{ "newer_dxvk: " } + boot::bundled_dxvk_file +
				                 " is missing from the client folder" ) == std::string::npos ||
				    status.find( "the game's own DXVK runs" ) == std::string::npos )
					return false;

				// the setting follows, the row doesn't.
				const setting_id_t setting = client.config( ).find( "feature_newer_dxvk" );
				if( !client.set_feature( feature_t::newer_dxvk, 0 ) || client.config( ).toggle( setting ) ||
				    client.feature( feature_t::newer_dxvk ) != 0 )
					return false;

				if( !client.config( ).set_toggle( setting, true ) || client.feature( feature_t::newer_dxvk ) != 0 ||
				    client.run_status( ) != run_status_t::allowed || !client.config( ).save( ) )
					return false;

				client.shutdown( );
			}

			// on is the default, so the saved file leaves it out.
			const std::string text = read_text( temp.file( settings_file_name ) );
			return text.find( "version = 3\n" ) != std::string::npos &&
			       text.find( "feature_newer_dxvk" ) == std::string::npos;
		}

		// the client's chat has no row; a saved file that still has the old switch off loads, and the chat is the
		// client's all the same.
		bool test_client_chat_always( ) {
			const TempFolder temp{ "client_chat_always" };
			skip_trigger_update( temp.path( ) );
			write_file( temp.file( config_file_name ), "version = 2\nfeature_chat_takeover = 0\n" );

			// the client starts.
			Client client;

			if( !client.startup( { temp.path( ), false, false } ) )
				return false;

			// no row and no setting, and the chat is on.
			const bool passed = !settings::FeatureSettings::listed( feature_t::chat_takeover ) &&
			                    client.config( ).find( "feature_chat_takeover" ) == invalid_setting &&
			                    client.feature( feature_t::chat_takeover ) == 1 &&
			                    client.feature_active( feature_t::chat_takeover );
			client.shutdown( );

			return passed;
		}

		// a tool that does nothing until the player uses it has no on/off row: an old saved switch leaves it at its
		// default, Run mode keeps the practice ones off, and p2sr_status lists every one.
		bool test_client_invoked_tools_no_row( ) {
			const TempFolder temp{ "client_invoked_tools" };
			skip_trigger_update( temp.path( ) );
			write_file( temp.file( config_file_name ), "version = 2\nfeature_noclip = 0\nfeature_trigger_editor = "
			                                           "0\nfeature_savestates = 0\nfeature_recorded_partner = 0\n" );

			Client client;

			if( !client.startup( { temp.path( ), false, false } ) )
				return false;

			// the client starts in Run mode.
			std::string status;
			client.print_status( &collect_line, &status );
			bool passed = client.mode( ) == run_mode_t::run;

			for( const feature_t which : { feature_t::savestates, feature_t::teleports, feature_t::noclip,
			                               feature_t::timescale, feature_t::custom_ehm, feature_t::trigger_editor,
			                               feature_t::recorded_partner, feature_t::takeover } ) {
				char name[ 48 ];
				std::snprintf( name, sizeof( name ), "feature_%s", feature_info( which ).m_name );
				if( !( !settings::FeatureSettings::listed( which ) &&
				       client.config( ).find( name ) == invalid_setting &&
				       client.feature( which ) == feature_info( which ).m_default && !client.feature_active( which ) &&
				       status.find( std::string( "   " ) + feature_info( which ).m_name + " " ) != std::string::npos ) )
					return false;
			}

			// the switches that change something on their own stay.
			if( !( settings::FeatureSettings::listed( feature_t::trigger_view ) &&
			       settings::FeatureSettings::listed( feature_t::route_line ) &&
			       settings::FeatureSettings::listed( feature_t::funnel_into_portals ) &&
			       settings::FeatureSettings::listed( feature_t::prevent_ehm ) &&
			       settings::FeatureSettings::listed( feature_t::pb_ghost ) ) )
				return false;

			client.shutdown( );

			return passed;
		}

		// Settings lists player choices only: what the client keeps for itself and the boards' address are off the list
		// under their new names, and Newer DXVK is on by default.
		bool test_client_settings_rows( ) {
			const TempFolder temp{ "client_settings_rows" };
			skip_trigger_update( temp.path( ) );

			// a removed row's saved value loads without a problem and
			// is kept in the file, unread.
			write_file( temp.file( config_file_name ), "version = 2\nfeature_load_progress_fps = 4\n" );

			// on the heap, so the end of the Client lands its last write.
			auto    client_owner = std::make_unique< Client >( );
			Client& client       = *client_owner;
			if( !client.startup( { temp.path( ), false, false } ) )
				return false;

			const Config& config = client.config( );
			bool          rows   = true;

			for( const char* removed : { "menu_last_chamber", "practice_last_map", "leaderboard_steam_id",
			                             "leaderboard_base_url", "feature_load_progress_fps" } )
				rows = rows && config.find( removed ) == invalid_setting;

			std::string status;
			client.print_status( &collect_line, &status );
			rows = rows && status.find( "load_progress_fps" ) == std::string::npos;

			for( const char* hidden :
			     { menu::MenuScreen::last_chamber_setting, practice::PracticeScreen::last_map_setting,
			       practice::PracticeScreen::challenge_setting, boards::Boards::steam_id_setting,
			       "leaderboards.base_url", game_options::remembered_fps_max.m_setting } ) {
				const setting_info_t* info = config.info( config.find( hidden ) );
				if( !info || settings::SettingsModel::listed( *info ) ) {
					std::printf( "  %s: %s\n", hidden, info ? "still listed" : "missing" );
					rows = false;
				}
			}

			const setting_id_t    dxvk_id = config.find( "feature_newer_dxvk" );
			const setting_info_t* dxvk    = config.info( dxvk_id );

			const bool on = default_features( )[ static_cast< std::size_t >( feature_t::newer_dxvk ) ] == 1 && dxvk &&
			                dxvk->m_default == 1.0 && config.toggle( dxvk_id );
			client.shutdown( );
			client_owner.reset( );
			const bool kept = read_text( temp.file( settings_file_name ) ).find( "feature_load_progress_fps = 4" ) !=
			                  std::string::npos;

			return rows && on && kept;
		}

		// the Client saves the settings: a change is written at the
		// next once-a-second housekeeping tick, with no save of its own, never
		// on a single frame, and what is still unsaved at shutdown lands.
		bool test_client_saves_settings( ) {
			const TempFolder temp{ "client_saves_settings" };
			skip_trigger_update( temp.path( ) );
			bool passed{ };
			{
				// a started client, and a way to give it frames.
				Client client;

				if( !client.startup( { temp.path( ), false, false } ) )
					return false;

				Config&            config  = client.config( );
				const setting_id_t setting = config.find( "console_details" );
				config.save( );
				const auto frame = [ &client ]( float seconds ) {
					client.events( ).dispatch( frame_event_t{ 1, seconds, &client.game_state( ) } );
				};

				// one frame: nothing written yet; the change is still to save.
				passed = config.set_toggle( setting, true );
				frame( 0.016f );
				if( !( config.save( ) ) )
					return false;

				// a second of frames: the tick saved it, nothing is left.
				if( !( config.set_toggle( setting, false ) && config.set_toggle( setting, true ) ) )
					return false;

				frame( 0.5f );
				frame( 0.6f );
				if( !( !config.save( ) ) )
					return false;

				// a change the tick hasn't reached goes with the shutdown.
				if( !( config.set_integer( config.find( "console_height" ), 60 ) ) )
					return false;

				client.shutdown( );
			}

			// the file has both changes.
			const std::string text = read_text( temp.file( settings_file_name ) );
			return passed && text.find( "console_details = on" ) != std::string::npos &&
			       text.find( "console_height = 60" ) != std::string::npos;
		}

		// a line settings.ini can't read is skipped, the others load, and the
		// log and p2sr_status name it, with the copy of the file kept.
		bool test_client_skipped_setting_line( ) {
			// a settings file with one bad line.
			const TempFolder temp{ "client_skipped_line" };
			skip_trigger_update( temp.path( ) );
			write_file( temp.file( settings_file_name ), "version = 3\nnot a line\nconsole_details = on\n" );
			Client client;

			if( !client.startup( { temp.path( ), false, false } ) )
				return false;

			// the good line loaded and the bad one is reported.
			std::string status;
			client.print_status( &collect_line, &status );
			const bool passed = client.config( ).toggle( client.config( ).find( "console_details" ) ) &&
			                    status.find( "settings: skipped settings.ini line 2: no '='" ) != std::string::npos &&
			                    status.find( "kept as settings.ini.bad-" ) != std::string::npos;
			client.shutdown( );

			return passed;
		}

		// Console > Client details: a Console row, off in a fresh
		// config, and the console's detail gate follows it both ways.
		bool test_client_console_details( ) {
			const TempFolder temp{ "client_console_details" };
			skip_trigger_update( temp.path( ) );
			Client client;

			if( !client.startup( { temp.path( ), false, false } ) )
				return false;

			// the row and its setting.
			Config&               config  = client.config( );
			const setting_id_t    setting = config.find( "console_details" );
			const setting_info_t* info    = config.info( setting );
			const bool            row     = info && info->m_type == setting_type_t::toggle &&
			                 std::strcmp( info->m_section, "Console" ) == 0 && settings::SettingsModel::listed( *info );

			// the gate follows it off, on and off again.
			const bool off  = !config.toggle( setting ) && !console_details( );
			const bool on   = config.set_toggle( setting, true ) && console_details( );
			const bool back = config.set_toggle( setting, false ) && !console_details( );
			client.shutdown( );

			return row && off && on && back;
		}

		// the trigger view's switch with this config file: 1 or 0, and -1 when it can't be told.
		int trigger_view_default( const char* file ) {
			const TempFolder temp{ "client_trigger_view" };
			skip_trigger_update( temp.path( ) );

			if( file )
				write_file( temp.file( config_file_name ), file );

			Client client;

			if( !client.startup( { temp.path( ), false, false } ) )
				return -1;

			const Config&         config = client.config( );
			const setting_id_t    id     = config.find( "feature_trigger_view" );
			const setting_info_t* info   = config.info( id );
			const bool            off    = info && info->m_default == 0.0;
			const int             on     = off ? static_cast< int >( config.toggle( id ) ) : -1;
			client.shutdown( );

			return on;
		}

		// the practice trigger view is off in a fresh config, and a
		// config that has it on starts it off again: it is a session row.
		bool test_client_trigger_view_default( ) {
			const bool fresh = default_features( )[ static_cast< std::size_t >( feature_t::trigger_view ) ] == 0 &&
			                   trigger_view_default( nullptr ) == 0;
			const bool kept = trigger_view_default( "version = 2\nfeature_trigger_view = 1\n" ) == 0;

			return fresh && kept;
		}

		// the client wires the challenge mode run: the timer follows cm_timer events, the map's trigger set loads and
		// splits it, a broken set is reported, and HUD, menu and settings rows come up with their documents.
		bool test_client_challenge_run( ) {
			// a user trigger set for one map and a broken one for another.
			const TempFolder temp{ "client_run" };
			std::error_code  error;
			std::filesystem::create_directories( std::filesystem::u8path( temp.file( "triggers/user" ) ), error );
			write_file(
			    temp.file( "triggers/user/sp_a1_intro3.triggers.json" ),
			    R"({ "version": 1, "name": "Test", "maps": [ "sp_a1_intro3" ], "conditions": { "categories": [ "cm" ] }, "rules": [)"
			    R"({ "name": "Start", "kind": "load", "action": "force_start" }, { "name": "Door", "kind": "entity", "target_name": "door_0", "input": "Open" } ] })" );
			write_file( temp.file( "triggers/user/sp_a1_intro4.triggers.json" ), "{ not json" );
			skip_trigger_update( temp.path( ) );

			// the client starts with the run features active.
			Client client;

			if( !client.startup( { temp.path( ), false, false } ) || !clean_start( client.errors( ) ) )
				return false;

			for( const feature_t which : { feature_t::cm_timer, feature_t::triggers, feature_t::hud,
			                               feature_t::main_menu, feature_t::settings_screen } ) {
				if( !client.feature_active( which ) )
					return false;
			}

			// a challenge run on the good map: start, one split, stop.
			Events&      events = client.events( );
			game_state_t state{ };
			state.m_interval_per_tick = default_interval_per_tick;
			copy_text( state.m_map, "sp_a1_intro3" );
			events.dispatch( map_loaded_event_t{ "sp_a1_intro3" } );
			events.dispatch( level_start_event_t{ "sp_a1_intro3", 100 } );
			events.dispatch( cm_timer_start_event_t{ 100 } );
			state.m_tick = 160;
			events.dispatch( frame_event_t{ 1, 1.0f / 60.0f, &state } );
			events.dispatch( entity_input_event_t{ "door_0", "prop_testchamber_door", "Open", "", 160 } );

			std::string running;
			client.print_status( &collect_line, &running );
			events.dispatch( cm_timer_stop_event_t{ 220, 120, true } );
			std::string finished;
			client.print_status( &collect_line, &finished );

			// then the map with the broken set.
			events.dispatch( map_loaded_event_t{ "sp_a1_intro4" } );
			std::string broken;
			client.print_status( &collect_line, &broken );

			client.shutdown( );
			return running.find( "timer: running on sp_a1_intro3, 1.00, 1 splits" ) != std::string::npos &&
			       running.find( "triggers: Test for sp_a1_intro3, 2 rules" ) != std::string::npos &&
			       finished.find( "timer: finished on sp_a1_intro3, 2.00, 1 splits" ) != std::string::npos &&
			       broken.find( "sp_a1_intro4.triggers.json: " ) != std::string::npos;
		}

		// how long the client takes over a map's load.
		std::chrono::steady_clock::duration time_map_load( Client& client, const char* map ) {
			const auto start = std::chrono::steady_clock::now( );
			client.events( ).dispatch( map_loaded_event_t{ map } );

			return std::chrono::steady_clock::now( ) - start;
		}

		// one frame with the player in this coop role.
		void coop_frame( Client& client, game_state_t& state, coop_role_t role ) {
			state.m_coop_role = role;
			client.events( ).dispatch( frame_event_t{ 1, 1.0f / 60.0f, &state } );
		}

		// the load delay waits only in coop and lasts one coop session:
		// a single player load doesn't wait; a coop load waits, a level change
		// or restart keeps it, and the session's end sets it back to 0.
		bool test_client_load_delay_session( ) {
			const TempFolder temp{ "client_load_delay" };
			skip_trigger_update( temp.path( ) );

			// a started client.
			Client client;

			if( !client.startup( { temp.path( ), false, false } ) ||
			    !client.feature_available( feature_t::load_delay ) )
				return false;

			game_state_t state{ };

			constexpr std::chrono::milliseconds wait{ 400 };

			// the bridge hears map loads: the first frame keeps the feature.
			client.events( ).set_available( event_t::map_loaded, true );

			bool passed = client.set_feature( feature_t::load_delay, 400 ) &&
			              time_map_load( client, "sp_a1_intro3" ) < wait;

			// a coop session starts: the value from before it is gone.
			coop_frame( client, state, coop_role_t::host );
			if( !( client.feature( feature_t::load_delay ) == 0 && client.set_feature( feature_t::load_delay, 400 ) &&
			       time_map_load( client, "mp_coop_doors" ) >= wait ) )
				return false;

			// split screen stays connected through a restart, even during a frame without a role.
			state.m_splitscreen = true;
			state.m_loading     = true;
			coop_frame( client, state, coop_role_t::none );
			coop_frame( client, state, coop_role_t::host );
			state.m_loading = false;
			if( !( time_map_load( client, "mp_coop_doors" ) >= wait &&
			       client.feature( feature_t::load_delay ) == 400 ) )
				return false;

			// the client leaves the session (disconnect, Exit to menu, the partner's return to the lobby).
			state.m_splitscreen = false;
			coop_frame( client, state, coop_role_t::none );
			if( !( client.feature( feature_t::load_delay ) == 0 && time_map_load( client, "mp_coop_doors" ) < wait ) )
				return false;

			client.shutdown( );

			return passed;
		}

		// the pause menu's Swap host of a client that can't swap: there is no entry in single player, and in online coop a
		// greyed one that says what it needs.
		bool swap_entry_needs_lobby( Client& client ) {
			const coop::HostSwap& swap = client.coop( ).m_host_swap;
			game_state_t          state{ };

			coop::swap_view_t alone{ };
			coop_frame( client, state, coop_role_t::none );
			swap.view( alone );

			coop::swap_view_t online{ };
			coop_frame( client, state, coop_role_t::guest );
			swap.view( online );

			// back in single player.
			coop::swap_view_t back{ };
			coop_frame( client, state, coop_role_t::none );
			swap.view( back );

			const bool greyed = online.m_shown && !online.m_can_act && std::strstr( online.m_note, "coop lobby" );

			if( alone.m_shown || !greyed || back.m_shown )
				std::printf( "  alone=%d online=%d can_act=%d note=%s back=%d\n", alone.m_shown, online.m_shown,
				             online.m_can_act, online.m_note, back.m_shown );

			return !alone.m_shown && greyed && !back.m_shown;
		}

		bool test_client_swap_host_entry( ) {
			const TempFolder temp{ "client_swap_host" };
			const TempFolder temp_without{ "client_swap_host_without" };
			skip_trigger_update( temp.path( ) );
			skip_trigger_update( temp_without.path( ) );

			// the lobby switched off.
			Client client;

			if( !client.startup( { temp.path( ), false, false } ) || !client.set_feature( feature_t::coop_lobby, 0 ) )
				return false;

			const bool switched_off = swap_entry_needs_lobby( client );

			// a lobby that couldn't start: the first client draws, so this one can't.
			Client without;

			if( !without.startup( { temp_without.path( ), false, false } ) ||
			    without.feature_available( feature_t::coop_lobby ) )
				return false;

			const bool not_started = swap_entry_needs_lobby( without );
			without.shutdown( );
			client.shutdown( );

			if( !( switched_off && not_started ) )
				std::printf( "  switched_off=%d not_started=%d\n", switched_off, not_started );

			return switched_off && not_started;
		}

		// one frame at this tick.
		void frame_at( Events& events, game_state_t& state, std::uint64_t& frame, std::int32_t tick ) {
			state.m_tick = tick;
			events.dispatch( frame_event_t{ ++frame, 1.0f / 60.0f, &state } );
		}

		// the map loads and its level starts at this tick.
		void load_map( Events& events, game_state_t& state, std::uint64_t& frame, const char* map, std::int32_t tick ) {
			copy_text( state.m_map, map );
			events.dispatch( map_loaded_event_t{ map } );
			events.dispatch( level_start_event_t{ map, tick } );
			frame_at( events, state, frame, tick );
		}

		// the level ends at this tick and the map is gone.
		void end_level( Events& events, game_state_t& state, std::uint64_t& frame, std::int32_t tick ) {
			frame_at( events, state, frame, tick );
			events.dispatch( level_end_event_t{ state.m_map, tick } );
			state.m_map[ 0 ] = '\0';
		}

		// whether p2sr_status shows a full game attempt running.
		bool attempt_running( const Client& client ) {
			std::string status;
			client.print_status( &collect_line, &status );

			return status.find( "fullgame: " ) != std::string::npos &&
			       status.find( ", running, " ) != std::string::npos;
		}

		// a Run mode attempt keeps the Crosshair section across its maps: per place values don't come in and the rows
		// stay locked between maps; the attempt's end at the menu frees them.
		bool test_client_crosshair_attempt( ) {
			const TempFolder temp{ "client_crosshair_attempt" };
			skip_trigger_update( temp.path( ) );
			write_file( temp.file( settings_file_name ),
			            "version = 3\nfeature_crosshair_pixels = 32\nfeature_crosshair_pixels @ sp_a1_wakeup = 48\n" );

			// a size of 32, and 48 on Wakeup.
			Client client;

			if( !client.startup( { temp.path( ), false, false } ) )
				return false;

			Config&            config = client.config( );
			const setting_id_t scale  = config.find( "feature_crosshair_pixels" );
			bool               passed = config.integer( scale ) == 32 && config.variant_count( scale ) == 1 &&
			              client.feature( feature_t::crosshair_pixels ) == 32;

			Events&      events = client.events( );
			game_state_t state{ };
			state.m_interval_per_tick = default_interval_per_tick;
			std::uint64_t frame{ };

			// the attempt starts on its first map and changes to Wakeup.
			load_map( events, state, frame, "sp_a1_intro1", 100 );
			events.dispatch( entity_input_event_t{ "camera_intro", "logic_relay", "TeleportToView", "", 200 } );
			frame_at( events, state, frame, 260 );
			if( !( attempt_running( client ) && client.feature( feature_t::crosshair_pixels ) == 32 ) )
				return false;

			end_level( events, state, frame, 300 );
			if( !( !client.set_feature( feature_t::crosshair_pixels, 0 ) ) )
				return false;

			load_map( events, state, frame, "sp_a1_wakeup", 400 );
			if( !( attempt_running( client ) && client.feature( feature_t::crosshair_pixels ) == 32 &&
			       !client.set_feature( feature_t::crosshair_pixels, 0 ) ) )
				return false;

			// left to the menu, still in the attempt; coming back to its first
			// map ends it as a reset, and the rows are free after that map.
			end_level( events, state, frame, 500 );
			if( !( attempt_running( client ) && client.feature( feature_t::crosshair_pixels ) == 32 &&
			       !client.set_feature( feature_t::crosshair_pixels, 0 ) ) )
				return false;

			load_map( events, state, frame, "sp_a1_intro1", 600 );
			if( attempt_running( client ) )
				return false;

			end_level( events, state, frame, 700 );
			if( !( client.set_feature( feature_t::crosshair_pixels, 0 ) && config.set_integer( scale, 32 ) ) )
				return false;

			// outside an attempt Wakeup's value comes in.
			load_map( events, state, frame, "sp_a1_wakeup", 800 );
			if( !( client.feature( feature_t::crosshair_pixels ) == 48 ) )
				return false;

			end_level( events, state, frame, 900 );
			if( !( client.feature( feature_t::crosshair_pixels ) == 32 ) )
				return false;

			client.shutdown( );

			return passed;
		}

		// plays single player runs in a started client, with the game's settings a run is judged by in hand.
		struct marked_runs_t {
			using mark_fn_t = void ( marked_runs_t::* )( );

			Client        m_client;
			game_state_t  m_state{ };
			std::uint64_t m_frame{ };
			sdk::ConVar   m_cheats{ variable( "sv_cheats", "0", 0.0f ) };
			sdk::ConVar   m_timescale{ variable( "host_timescale", "1", 1.0f ) };
			sdk::ConVar   m_fps_max{ variable( "fps_max", "300", 300.0f ) };

			// the notice is a console detail too, where it can be read.
			bool start( const char* folder ) {
				if( !m_client.startup( { folder, false, false } ) )
					return false;

				m_state.m_interval_per_tick = default_interval_per_tick;

				Config&                                                config = m_client.config( );
				run_mode::RunMode&                                     badge  = m_client.run( ).m_run_mode;
				std::array< const sdk::ConVar*, run_mode::rule_count > rules{ &m_fps_max };
				badge.watch( &m_cheats, &m_timescale );
				badge.watch_rules( rules.data( ) );

				return config.set_toggle( config.find( "console_details" ), true );
			}

			// the details are off again for the tests after this one.
			void stop( ) {
				Config& config = m_client.config( );
				config.set_toggle( config.find( "console_details" ), false );
				m_client.shutdown( );
			}

			void frame( ) {
				frame_at( m_client.events( ), m_state, m_frame, m_state.m_tick );
			}

			// each mark: on for a frame, then back.
			void visit_practice( ) {
				m_client.set_mode( run_mode_t::practice );
				frame( );
				m_client.set_mode( run_mode_t::run );
				frame( );
			}

			void blink_cheats( ) {
				m_cheats.m_nValue = 1;
				frame( );
				m_cheats.m_nValue = 0;
				frame( );
			}

			void blink_timescale( ) {
				m_timescale.m_fValue = 2.0f;
				frame( );
				m_timescale.m_fValue = 1.0f;
				frame( );
			}

			void blink_fps_max( ) {
				m_fps_max.m_fValue = 1000.0f;
				m_client.run( ).m_run_mode.variable_changed( &m_fps_max );
				frame( );
				m_fps_max.m_fValue = 300.0f;
				m_client.run( ).m_run_mode.variable_changed( &m_fps_max );
				frame( );
			}

			// a run starts and plays its first map for 100 ticks.
			void begin( mark_fn_t on_map ) {
				load_map( m_client.events( ), m_state, m_frame, "sp_a1_intro1", 100 );
				m_client.events( ).dispatch(
				    entity_input_event_t{ "camera_intro", "logic_relay", "TeleportToView", "", 100 } );
				frame( );

				if( on_map )
					( this->*on_map )( );

				frame_at( m_client.events( ), m_state, m_frame, 200 );
			}

			// it goes on over the main menu to its last map, and finishes after this many ticks there.
			void finish( mark_fn_t at_menu, std::int32_t ticks ) {
				end_level( m_client.events( ), m_state, m_frame, 200 );

				if( at_menu )
					( this->*at_menu )( );

				// through every map, as a run that leaves one out doesn't count either.
				for( std::size_t place = 1; std::strcmp( game_maps( )[ place ].m_file, "sp_a4_finale4" ) != 0; ++place )
					load_map( m_client.events( ), m_state, m_frame, game_maps( )[ place ].m_file, 0 );

				load_map( m_client.events( ), m_state, m_frame, "sp_a4_finale4", 0 );
				frame_at( m_client.events( ), m_state, m_frame, ticks );
				m_client.events( ).dispatch(
				    entity_input_event_t{ "@glados", "logic_relay", "RunScriptCode", "BBPortalPlaced()", ticks } );
			}
		};

		// what a run goes through, and what its end and the badge say then.
		struct marked_run_t {
			const char*              m_name;
			marked_runs_t::mark_fn_t m_on_map;
			marked_runs_t::mark_fn_t m_at_menu;
			const char*              m_why;       // why it doesn't count; null: it does
			bool                     m_practice;  // the badge says that Practice was on in it
		};

		constexpr marked_run_t marked_runs[]{
		    { "nothing", nullptr, nullptr, nullptr, false },
		    { "Practice on a map", &marked_runs_t::visit_practice, nullptr, "practice mode was on", true },
		    { "Practice at the main menu", nullptr, &marked_runs_t::visit_practice, "practice mode was on", true },
		    { "sv_cheats", &marked_runs_t::blink_cheats, nullptr, "cheats were on", false },
		    { "host_timescale", &marked_runs_t::blink_timescale, nullptr, "the timescale was changed", false },
		    { "fps_max", &marked_runs_t::blink_fps_max, nullptr, "a setting was outside the rules", false },
		};

		// the run ends with its notice, or with none when it counts, and the badge says whether Practice was on in it.
		// the run that counts is the slowest.
		bool ends_with_notice( marked_runs_t& runs, const marked_run_t& run ) {
			runs.begin( run.m_on_map );
			g_console.clear( );
			runs.finish( run.m_at_menu, run.m_why ? 50 : 90 );

			// other parts of the client may have printed before it.
			const std::string notice{ "[p2sr] This run doesn't count: " };
			const std::string expected = run.m_why ? notice + run.m_why + "\n" : "";
			const std::size_t at       = g_console.find( notice );
			const std::string printed  = at == std::string::npos ? "" : g_console.substr( at );

			const RunPart& part     = runs.m_client.run( );
			const bool     finished = part.m_fullgame.state( ) == timer::timer_state_t::finished;
			const bool     practice = part.m_run_mode.badge( ).has( run_mode::reason_t::practice_earlier );
			const bool     right    = finished && printed == expected && practice == run.m_practice;

			if( !right )
				std::printf( "  %s: finished=%d practice=%d console=%s\n", run.m_name, finished, practice,
				             g_console.c_str( ) );

			return right;
		}

		// a full game run that doesn't count says so at its end and why, and the badge that Practice was on. one that
		// counts and a reset say nothing. what is stored: the run that counts, and as a practice run the one that had
		// Practice on only between its maps.
		bool test_client_marked_runs( ) {
			const TempFolder temp{ "client_marked_runs" };
			skip_trigger_update( temp.path( ) );
			marked_runs_t runs;

			if( !runs.start( temp.path( ) ) )
				return false;

			console_connect( &keep_console );
			bool notices = true;

			for( const marked_run_t& run : marked_runs )
				notices = ends_with_notice( runs, run ) && notices;

			// a reset, of a run that wouldn't count.
			g_console.clear( );
			runs.begin( &marked_runs_t::visit_practice );
			const bool reset = runs.m_client.run( ).m_fullgame.reset_run( ) &&
			                   g_console.find( "doesn't count" ) == std::string::npos;

			console_connect( nullptr );
			runs.stop( );

			const std::string path   = temp.file( store_file_name );
			const bool        stored = query_number( path, "select count( * ) from attempts" ) == 2 &&
			                    query_number( path, "select ticks from attempts where practice = 0" ) == 190 &&
			                    query_number( path, "select ticks from attempts where practice = 1" ) == 150 &&
			                    query_number( path, "select ticks from pbs" ) == 190;

			if( !( notices && reset && stored ) )
				std::printf( "  notices=%d reset=%d stored=%d\n", notices, reset, stored );

			return notices && reset && stored;
		}

		// Chapter 3's first map is played until its run ends. true when the player was to get the chapter's setups, which
		// the client says can't be given here, without a game.
		bool gives_setups( Client& client, bool in_challenge ) {
			auto& state            = const_cast< game_state_t& >( client.game_state( ) );
			state.m_challenge_mode = in_challenge;
			copy_text( state.m_map, "sp_a2_sphere_peek" );
			g_console.clear( );

			Events& events = client.events( );
			events.dispatch( map_loaded_event_t{ state.m_map } );
			events.dispatch( level_start_event_t{ state.m_map, 1 } );
			events.dispatch( player_spawn_event_t{ 0, 2 } );
			events.dispatch( level_end_event_t{ state.m_map, 3 } );
			client.run( ).m_fullgame.reset_run( );

			return g_console.find( "setups couldn't be given" ) != std::string::npos;
		}

		// with a chapter picked, a challenge mode attempt at its first chamber gets none of its setups. its runs do.
		bool test_client_chapter_setups( ) {
			const TempFolder temp{ "client_chapter_setups" };
			skip_trigger_update( temp.path( ) );
			Client client;

			if( !client.startup( { temp.path( ), false, false } ) )
				return false;

			Config&    config = client.config( );
			const bool chosen = config.set_text( config.find( fullgame::category_setting ), "sp_ch3" );

			console_connect( &keep_console );
			const bool attempt = gives_setups( client, true );
			const bool run     = gives_setups( client, false );
			console_connect( nullptr );
			client.shutdown( );

			if( !chosen || attempt || !run )
				std::printf( "  chosen=%d attempt=%d run=%d\n", chosen, attempt, run );

			return chosen && !attempt && run;
		}

		// is there nothing on the badge but the development build the tests are?
		bool unmarked( const badge_t& badge ) {
			const auto build = run_mode::reason_bit( run_mode::reason_t::development_build );
			return ( badge.m_reasons & ~build ) == 0;
		}

		// a chamber played while a run is open: the badge is about the attempt there, which counts, and at the main menu
		// it says again what the run had.
		bool keeps_marks_over_chamber( marked_runs_t& runs, const marked_run_t& run ) {
			Events&        events = runs.m_client.events( );
			const RunPart& part   = runs.m_client.run( );
			const badge_t& badge  = part.m_run_mode.badge( );

			// the run, left at the main menu.
			runs.begin( run.m_on_map );
			end_level( events, runs.m_state, runs.m_frame, 200 );

			if( run.m_at_menu )
				( runs.*run.m_at_menu )( );

			const badge_t before = badge;

			// the attempt. it starts before the first frame that shows challenge mode.
			runs.m_state.m_challenge_mode = true;
			copy_text( runs.m_state.m_map, "sp_a1_intro3" );
			events.dispatch( map_loaded_event_t{ "sp_a1_intro3" } );
			events.dispatch( level_start_event_t{ "sp_a1_intro3", 0 } );
			events.dispatch( cm_timer_start_event_t{ 10 } );
			frame_at( events, runs.m_state, runs.m_frame, 60 );
			const bool legal = unmarked( badge );
			events.dispatch( cm_timer_stop_event_t{ 110, 100, true } );
			const bool counts = part.m_timer.counts( ) && part.m_timer.saved( );

			// back at the main menu.
			end_level( events, runs.m_state, runs.m_frame, 120 );
			runs.m_state.m_challenge_mode = false;
			runs.frame( );
			const bool back = part.m_fullgame.state( ) == timer::timer_state_t::running &&
			                  run_mode::same_badge( badge, before ) &&
			                  unmarked( before ) == ( run.m_why == nullptr );

			if( !( legal && counts && back ) )
				std::printf( "  %s: legal=%d counts=%d back=%d reasons=%x, %x\n", run.m_name, legal, counts, back,
				             before.m_reasons, badge.m_reasons );

			return legal && counts && back;
		}

		bool test_client_run_and_chamber( ) {
			const TempFolder temp{ "client_run_and_chamber" };
			skip_trigger_update( temp.path( ) );
			marked_runs_t runs;

			if( !runs.start( temp.path( ) ) )
				return false;

			// each run's first map ends the one before.
			bool every = true;

			for( const marked_run_t& run : marked_runs )
				every = keeps_marks_over_chamber( runs, run ) && every;

			runs.stop( );

			return every;
		}

		// what Play on the Full game screen starts.
		struct play_t {
			bool ( MenusPart::*m_start )( const char* target, bool practice );
			const char* m_target;
		};

		constexpr play_t plays[]{
		    { &MenusPart::play_fullgame, "sp_a1_intro1" },
		    { &MenusPart::play_run_save, "p2sr_vault" },
		    { &MenusPart::play_solo_coop, "mp_coop_doors" },
		};

		// the run of the test below, as it was left at the main menu.
		bool run_waits( const fullgame::Timer& timer ) {
			return timer.state( ) == timer::timer_state_t::running && timer.ticks( ) == 150 &&
			       timer.split_count( ) == 1;
		}

		// Play, then Cancel in the pre-run check.
		bool cancel_keeps_run( MenusPart& menus, const fullgame::Timer& timer ) {
			bool every = true;

			for( const play_t& play : plays ) {
				const bool held = ( menus.*play.m_start )( play.m_target, false ) && menus.m_preflight.holding( );
				menus.m_preflight.close( );
				every = every && held && run_waits( timer );
			}

			return every;
		}

		// Play, then Play anyway: no start works here, without the game.
		bool failed_start_keeps_run( MenusPart& menus, const fullgame::Timer& timer ) {
			bool every = true;

			for( const play_t& play : plays ) {
				// the check holds the first one only: the others have the problems the player accepted then.
				const bool held   = ( menus.*play.m_start )( play.m_target, false );
				const bool failed = !held || !menus.m_preflight.play( );
				every             = every && failed && run_waits( timer );
			}

			return every;
		}

		// a run that waits at the main menu goes on after Cancel in the pre-run check, and after a start that didn't
		// work. one that worked ends it, whatever map it is on.
		bool test_client_play_over_run( ) {
			const TempFolder temp{ "client_play_over_run" };
			skip_trigger_update( temp.path( ) );
			marked_runs_t runs;

			if( !runs.start( temp.path( ) ) )
				return false;

			// the check, which only comes by itself where something draws.
			Client&                               client = runs.m_client;
			MenusPart&                            menus  = client.menus( );
			preflight::PreflightScreen::sources_t sources{ };
			sources.m_ui         = &client.ui( );
			sources.m_events     = &client.events( );
			sources.m_state      = &client.game_state( );
			sources.m_actions    = menus.preflight_actions( );
			const bool installed = menus.m_preflight.install( sources );

			// a run on its second map, then the main menu, where sv_cheats is on: something for the check to hold.
			runs.begin( nullptr );
			end_level( client.events( ), runs.m_state, runs.m_frame, 200 );
			load_map( client.events( ), runs.m_state, runs.m_frame, "sp_a1_intro2", 0 );
			end_level( client.events( ), runs.m_state, runs.m_frame, 50 );
			runs.m_cheats.m_nValue = 1;
			runs.frame( );

			const fullgame::Timer& timer     = client.run( ).m_fullgame;
			const bool             waits     = run_waits( timer );
			const bool             cancelled = cancel_keeps_run( menus, timer );
			const bool             failed    = failed_start_keeps_run( menus, timer );
			const bool             ended     = menus.end_run_after( true ) &&
			                   timer.state( ) == timer::timer_state_t::idle && timer.ticks( ) == 0;
			const bool right = installed && waits && cancelled && failed && ended;

			if( !right )
				std::printf( "  installed=%d waits=%d cancelled=%d failed=%d ended=%d\n", installed, waits, cancelled,
				             failed, ended );

			runs.stop( );

			return right;
		}

		// a workshop map in the whole client: its end is judged as a chamber's attempt, and opens the panel. here nothing
		// tells how the level began, so Practice is the first of two reasons not to keep it.
		bool workshop_end_opens_panel( marked_runs_t& runs ) {
			Events&       events = runs.m_client.events( );
			game_state_t& state  = runs.m_state;
			console_connect( &keep_console );
			g_console.clear( );

			state.m_player.m_known = true;
			load_map( events, state, runs.m_frame, "workshop/42/a_map", 70 );
			state.m_player.m_position = { 1000.0f, 0.0f, 0.0f };
			frame_at( events, state, runs.m_frame, 80 );
			runs.visit_practice( );
			events.dispatch( entity_input_event_t{ "@vote", "logic_script", "RunScriptCode", "callvote()", 170 } );
			console_connect( nullptr );

			const workshop::FinishScreen& panel = runs.m_client.menus( ).m_workshop_finish;
			const bool                    told  = g_console.find( "workshop map finished: workshop/42/a_map in 100 ticks, not saved" ) !=
			                  std::string::npos;

			return told && panel.showing( ) && std::strcmp( panel.view( ).m_name, "a_map" ) == 0 &&
			       std::strcmp( panel.view( ).m_time, "1.66" ) == 0 &&
			       std::strcmp( panel.view( ).m_status, "Not saved \xC2\xB7 practice mode was on" ) == 0;
		}

		bool pause_holds( void* ) {
			return true;
		}

		// the pause behind that panel stays its own, whatever closes over it: the pause menu, or the console.
		bool workshop_panel_keeps_pause( Client& client ) {
			MenusPart&                 menus = client.menus( );
			workshop::finish_actions_t actions{ };
			actions.m_pause = pause_holds;

			const bool installed = menus.m_workshop_finish.install( &client.ui( ), &client.events( ), actions );
			const bool before    = menus.panel_holds_pause( ) || menus.keep_pause_closed( );
			const bool opened    = menus.m_workshop_finish.open( { } );

			return installed && !before && opened && menus.panel_holds_pause( ) && menus.keep_pause_closed( );
		}

		bool test_client_workshop_map( ) {
			const TempFolder temp{ "client_workshop_map" };
			skip_trigger_update( temp.path( ) );
			marked_runs_t runs;

			if( !runs.start( temp.path( ) ) )
				return false;

			const bool opens = workshop_end_opens_panel( runs );
			const bool keeps = workshop_panel_keeps_pause( runs.m_client );

			// the client closes with the panel open.
			runs.stop( );
			const bool closed = !runs.m_client.menus( ).m_workshop_finish.showing( ) &&
			                    !runs.m_client.menus( ).panel_holds_pause( );

			if( !( opens && keeps && closed ) )
				std::printf( "  opens=%d keeps=%d closed=%d console=%s\n", opens, keeps, closed, g_console.c_str( ) );

			return opens && keeps && closed;
		}

		// the coop lobby's Start begins a new run on the category's first map only, and never from a challenge mode
		// session: on a later map a run goes on, as when its partner comes back.
		bool test_client_lobby_begins_run( ) {
			const TempFolder temp{ "client_lobby_begins_run" };
			skip_trigger_update( temp.path( ) );
			Client client;

			if( !client.startup( { temp.path( ), false, false } ) )
				return false;

			Config&       config = client.config( );
			const bool    chosen = config.set_text( config.find( fullgame::category_setting ), "coop_c1" );
			lobby_state_t session{ };
			copy_text( session.m_mode, "coop" );
			copy_text( session.m_map, "mp_coop_doors" );
			const bool first = client.coop( ).begins_run( session );

			// a later map, and the first one in challenge mode.
			copy_text( session.m_map, "mp_coop_race_2" );
			const bool later = client.coop( ).begins_run( session );
			copy_text( session.m_map, "mp_coop_doors" );
			copy_text( session.m_mode, "coop_challenge" );
			const bool challenge = client.coop( ).begins_run( session );
			client.shutdown( );

			return chosen && first && !later && !challenge;
		}

		// the Reload level key leaves a full game run going.
		bool test_client_reload_level( ) {
			const TempFolder temp{ "client_reload_level" };
			skip_trigger_update( temp.path( ) );
			marked_runs_t runs;

			if( !runs.start( temp.path( ) ) )
				return false;

			runs.begin( nullptr );

			RunPart&   run     = runs.m_client.run( );
			const bool refused = !run.request_restart( RunPart::restart_t::reload );
			const bool goes_on = run.m_fullgame.state( ) == timer::timer_state_t::running &&
			                     run.m_fullgame.ticks( ) == 100 && !runs.m_client.menus( ).m_preflight.showing( );
			runs.stop( );

			return refused && goes_on;
		}

		// Practice in the challenge mode browser on this chamber: the Practice screen opens at it in challenge mode,
		// and Escape shows the browser there again.
		bool practice_opens_over_browser( Client& client, const char* map ) {
			cm::CmScreen&             browser  = client.menus( ).m_cm;
			practice::PracticeScreen& practice = client.menus( ).m_practice;
			const run_mode_t          mode     = client.mode( );

			// the switch was left off.
			practice.set_challenge( false );
			browser.select_chapter( cm::chapter_of( map ) );
			browser.select_chamber( cm::map_index( map ) );
			browser.key( ui_key::p );

			const std::int32_t selected = practice.selected( );

			const bool at = practice.showing( ) && practice.chapter( ) == cm::chapter_of( map ) && selected >= 0 &&
			                std::strcmp( game_maps( )[ selected ].m_file, map ) == 0;
			const bool ready = practice.challenge( ) && client.mode( ) == mode;

			practice.key( ui_key::escape );
			const bool back = !practice.showing( ) && browser.showing( ) && browser.selected( ) == cm::map_index( map );

			if( !( at && ready && back ) )
				std::printf( "  %s: at=%d ready=%d back=%d\n", map, at, ready, back );

			return at && ready && back;
		}

		// for every chamber, single player and coop.
		bool test_client_practice_from_browser( ) {
			const TempFolder temp{ "client_practice_browser" };
			skip_trigger_update( temp.path( ) );
			Client client;

			if( !client.startup( { temp.path( ), false, false } ) || !client.menus( ).m_cm.open( ) )
				return false;

			bool every = true;

			for( const cm_map_t& map : cm_maps )
				every = practice_opens_over_browser( client, map.m_file ) && every;

			client.shutdown( );

			return every;
		}

		constexpr test_t tests[]{
		    { "client_lifecycle", test_client_lifecycle },
		    { "client_feature_command", test_client_feature_command },
		    { "client_newer_dxvk", test_client_newer_dxvk },
		    { "client_chat_always", test_client_chat_always },
		    { "client_invoked_tools_no_row", test_client_invoked_tools_no_row },
		    { "client_settings_rows", test_client_settings_rows },
		    { "client_console_details", test_client_console_details },
		    { "client_saves_settings", test_client_saves_settings },
		    { "client_skipped_setting_line", test_client_skipped_setting_line },
		    { "client_trigger_view_default", test_client_trigger_view_default },
		    { "client_challenge_run", test_client_challenge_run },
		    { "client_crosshair_attempt", test_client_crosshair_attempt },
		    { "client_marked_runs", test_client_marked_runs },
		    { "client_chapter_setups", test_client_chapter_setups },
		    { "client_run_and_chamber", test_client_run_and_chamber },
		    { "client_play_over_run", test_client_play_over_run },
		    { "client_workshop_map", test_client_workshop_map },
		    { "client_lobby_begins_run", test_client_lobby_begins_run },
		    { "client_reload_level", test_client_reload_level },
		    { "client_load_delay_session", test_client_load_delay_session },
		    { "client_swap_host_entry", test_client_swap_host_entry },
		    { "client_practice_from_browser", test_client_practice_from_browser },
		};
	}

	test_table_t client_tests( ) noexcept {
		return make_table( tests );
	}
}
