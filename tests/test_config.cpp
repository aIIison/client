#include "config.h"
#include "config_file.h"
#include "find_or_add.h"
#include "settings/settings_layout.h"
#include "test_support.h"
#include "tests.h"

#include <chrono>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <thread>

namespace p2sr::tests {
	namespace {
		namespace fs = std::filesystem;

		setting_info_t toggle_setting( const char* name, bool fallback ) {
			return { name,
			         "client",
			         "HUD",
			         "Show timer",
			         "Shows the timer while a run is going.",
			         setting_type_t::toggle,
			         fallback ? 1.0 : 0.0,
			         0.0,
			         1.0,
			         nullptr };
		}

		// the settings test_config_files saves and reads back, one of every type.
		struct file_settings_t {
			setting_id_t m_timer;
			setting_id_t m_restart;
			setting_id_t m_limit;
			setting_id_t m_opacity;
			setting_id_t m_url;
			setting_id_t m_key;
		};

		file_settings_t add_file_settings( Config& config ) {
			file_settings_t settings{ };

			// one of each type.
			settings.m_timer   = config.add( toggle_setting( "hud_timer", true ) );
			settings.m_restart = config.add( toggle_setting( "auto_restart", false ) );
			settings.m_limit   = config.add( { "demo_limit", "client", "Demos", "Demos kept",
			                                   "How many non-PB demos to keep per chamber.", setting_type_t::integer,
			                                   50.0, 0.0, 1000.0, nullptr } );
			settings.m_opacity =
			    config.add( { "ghost.opacity", "client", "Ghost", "Opacity", "How solid the PB ghost looks.",
			                  setting_type_t::decimal, 0.5, 0.0, 1.0, nullptr } );
			settings.m_url =
			    config.add( { "board_url", "client", "Leaderboards", "Board address", "Where the boards are read from.",
			                  setting_type_t::text, 0.0, 0.0, 0.0, "https://example.invalid/api/v1" } );
			settings.m_key = config.add( { "restart_key", "client", "Binds", "Restart", "Restarts the chamber.",
			                               setting_type_t::key, 19.0, 0.0, 0.0, nullptr } );

			return settings;
		}

		// find_or_add adds a setting once: the second time it is found and
		// keeps its value.
		bool test_config_find_or_add( ) {
			Config config;

			// a new setting is added with its default, and changed.
			const setting_id_t added = find_or_add( config, toggle_setting( "hud_timer", true ) );
			if( added == invalid_setting || !config.toggle( added ) || !config.set_toggle( added, false ) )
				return false;

			// asked for again it keeps the change; one without a name is refused.
			return find_or_add( config, toggle_setting( "hud_timer", true ) ) == added && config.count( ) == 1 &&
			       !config.toggle( added ) && find_or_add( config, toggle_setting( "", true ) ) == invalid_setting;
		}

		// settings start at their defaults, are found by name, and reject
		// duplicates, incomplete descriptions, names the file can't hold and
		// out-of-range defaults.
		bool test_config_defaults( ) {
			Config config;

			// folders that can't be read.
			if( !config.load( "p2sr_test_data_missing_folder" ) || config.count( ) != 0 || config.load( nullptr ) ||
			    config.load( "" ) )
				return false;

			// three settings of different types.
			const setting_id_t timer = config.add( toggle_setting( "hud_timer", true ) );
			const setting_id_t limit = config.add( { "demo_limit", "client", "Demos", "Demos kept",
			                                         "How many non-PB demos to keep per chamber.",
			                                         setting_type_t::integer, 50.0, 0.0, 1000.0, nullptr } );
			const setting_id_t base =
			    config.add( { "board_url", "client", "Leaderboards", "Board address", "Where the boards are read from.",
			                  setting_type_t::text, 0.0, 0.0, 0.0, "https://example.invalid/api/v1" } );
			if( timer == invalid_setting || limit == invalid_setting || base == invalid_setting )
				return false;

			// descriptions that are refused.
			if( config.add( toggle_setting( "hud_timer", false ) ) != invalid_setting ||
			    config.add( { "bad_range", "client", "HUD", "Bad", "Default out of range.", setting_type_t::integer,
			                  5.0, 0.0, 1.0, nullptr } ) != invalid_setting ||
			    config.add( { "no_description", "client", "HUD", "Bad", nullptr, setting_type_t::toggle, 0.0, 0.0, 1.0,
			                  nullptr } ) != invalid_setting ||
			    config.add( toggle_setting( "has space", false ) ) != invalid_setting ||
			    config.add( toggle_setting( "a=b", false ) ) != invalid_setting ||
			    config.add( toggle_setting( nullptr, false ) ) != invalid_setting )
				return false;

			// each starts at its default.
			if( !config.toggle( timer ) || config.integer( limit ) != 50 ||
			    std::strcmp( config.text( base ), "https://example.invalid/api/v1" ) != 0 )
				return false;

			// a wrong type reads as zero and can't be written.
			if( config.integer( timer ) != 0 || config.set_integer( timer, 1 ) || config.set_integer( limit, 1001 ) )
				return false;

			// a write, and a reset.
			if( !config.set_integer( limit, 10 ) || config.integer( limit ) != 10 || !config.reset( limit ) ||
			    config.integer( limit ) != 50 )
				return false;

			// lookup by name and by id.
			const setting_info_t* info = config.info( timer );
			return config.find( "demo_limit" ) == limit && config.find( "missing" ) == invalid_setting && info &&
			       std::strcmp( info->m_description, "Shows the timer while a run is going." ) == 0 &&
			       !config.info( 99 );
		}

		struct changes_t {
			int          m_calls{ };
			setting_id_t m_last{ invalid_setting };
		};

		void count_change( void* context, setting_id_t setting ) {
			auto* changes = static_cast< changes_t* >( context );
			++changes->m_calls;
			changes->m_last = setting;
		}

		// listeners hear only real changes, once each, until removed.
		bool test_config_listeners( ) {
			// two settings and one listener, which can't be added twice.
			Config             config;
			const setting_id_t restart = config.add( toggle_setting( "auto_restart", false ) );
			const setting_id_t timer   = config.add( toggle_setting( "hud_timer", true ) );

			changes_t changes;

			if( !config.add_listener( &count_change, &changes ) || config.add_listener( &count_change, &changes ) )
				return false;

			// writing the same value again tells nobody.
			if( !config.set_toggle( restart, true ) || !config.set_toggle( restart, true ) || changes.m_calls != 1 ||
			    changes.m_last != restart )
				return false;

			if( !config.set_toggle( timer, false ) || changes.m_calls != 2 || changes.m_last != timer )
				return false;

			// once removed it hears nothing.
			config.remove_listener( &count_change, &changes );
			config.set_toggle( timer, true );

			return changes.m_calls == 2;
		}

		// every type survives a save and a load, and values in the file apply
		// to settings added after the load.
		bool test_config_files( ) {
			TempFolder        folder{ "config_files" };
			const std::string url = "https://boards.example.invalid/api/v1?q=\"a b\"\\\n\ttab";
			{
				Config config;

				// nothing changed: nothing is written.
				if( !config.load( folder.path( ) ) || config.save( ) )
					return false;

				// change every type and save.
				const file_settings_t settings = add_file_settings( config );
				if( !config.set_toggle( settings.m_timer, false ) || !config.set_toggle( settings.m_restart, true ) ||
				    !config.set_integer( settings.m_limit, -0 ) || !config.set_decimal( settings.m_opacity, 0.1f ) ||
				    !config.set_text( settings.m_url, url.c_str( ) ) || !config.set_key( settings.m_key, 42 ) ||
				    !config.save( ) )
					return false;
			}

			// the destructor finished the write.
			const std::string text = read_text( folder.file( settings_file_name ) );
			if( text.find( "version = 3\n" ) == std::string::npos ||
			    text.find( "\n[general]\n# --- HUD ---\n# Show timer. Shows the timer while a run is going. Default: "
			               "on.\nhud_timer = off\n" ) == std::string::npos ||
			    text.find( "Default: off.\nauto_restart = on\n" ) == std::string::npos ||
			    text.find( "Default: 0.5 (0 to 1).\nghost.opacity = 0.1\n" ) == std::string::npos ||
			    text.find( "restart_key = 42\n" ) == std::string::npos || folder.count( "settings.ini.tmp" ) != 0 ||
			    folder.count( config_file_name ) != 0 ||
			    read_text( folder.file( state_file_name ) ) !=
			        "# P2SR Client state: what the menus remember. Rewritten by the client.\nversion = 1\n" )
				return false;

			Config config;

			if( !config.load( folder.path( ) ) )
				return false;

			const file_settings_t settings = add_file_settings( config );
			if( config.toggle( settings.m_timer ) || !config.toggle( settings.m_restart ) ||
			    config.integer( settings.m_limit ) != 0 || config.decimal( settings.m_opacity ) != 0.1f ||
			    config.text( settings.m_url ) != url || config.key( settings.m_key ) != 42 || config.save( ) )
				return false;

			// a value back at its default leaves the file.
			if( !config.reset( settings.m_restart ) || !config.save( ) )
				return false;

			config.load( folder.path( ) );
			return read_text( folder.file( settings_file_name ) ).find( "auto_restart" ) == std::string::npos &&
			       !config.toggle( settings.m_timer );
		}

		// a file from before Settings was regrouped: the rows that
		// moved keep their names, so their saved values still load, and each
		// now shows where the layout puts it.
		bool test_config_before_regroup( ) {
			// a file with three saved rows.
			TempFolder folder{ "config_before_regroup" };
			write_file( folder.file( config_file_name ),
			            "version = 2\nfeature_prevent_ehm = 1\nfeature_no_weapon_sway = 1\nfeature_stock_cm_timer = 1\n" );
			Config config;

			if( !config.load( folder.path( ) ) )
				return false;

			// the rows as they are added now.
			const setting_id_t ehm   = config.add( { "feature_prevent_ehm", "client", "Fixes", "Prevent EHM", "",
			                                         setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } );
			const setting_id_t sway  = config.add( { "feature_no_weapon_sway", "client", "Portal gun", "No weapon sway",
			                                         "", setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } );
			const setting_id_t timer = config.add( { "feature_stock_cm_timer", "client", "Timer", "Game's own timer",
			                                         "", setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } );

			// the values load, under their new sections and pages.
			const bool kept  = config.toggle( ehm ) && config.toggle( sway ) && config.toggle( timer );
			const bool shown = std::strcmp( settings::shown_section( *config.info( ehm ) ), "EHM" ) == 0 &&
			                   std::strcmp( settings::shown_section( *config.info( sway ) ), "View" ) == 0 &&
			                   settings::shown_page( *config.info( ehm ) ) == settings::session_page &&
			                   settings::shown_page( *config.info( timer ) ) == settings::challenge_mode_page;

			return kept && shown;
		}

		// a version 1 file with profile sections loads the challenge mode
		// (first) profile's values, over [shared], and ignores the other
		// profiles and the profile line; the next save writes no sections.
		bool test_config_old_profiles( ) {
			TempFolder folder{ "config_old_profiles" };
			write_file( folder.file( config_file_name ),
			            "version = 1\nprofile = practice\n\n[shared]\nhud_timer = 0\ndemo_limit = 7\n\n"
			            "[challenge_mode]\nauto_restart = 1\nghost.opacity = 0.25\ndemo_limit = "
			            "9\nmod.speedometer.label = \"km/h\"\n\n"
			            "[fullgame]\nauto_restart = 0\nghost.opacity = 0.5\n\n[practice]\nauto_restart = "
			            "0\nghost.opacity = 0.75\nhud_timer = 1\n" );
			{
				Config config;

				if( !config.load( folder.path( ) ) )
					return false;

				// the first profile's values load, and are saved.
				const file_settings_t settings = add_file_settings( config );
				if( config.toggle( settings.m_timer ) || !config.toggle( settings.m_restart ) ||
				    config.decimal( settings.m_opacity ) != 0.25f || config.integer( settings.m_limit ) != 9 ||
				    !config.save( ) )
					return false;
			}

			// the new file has no profiles, and the old one is backed up.
			const std::string text = read_text( folder.file( settings_file_name ) );
			if( text.find( "version = 3\n" ) == std::string::npos || text.find( "profile" ) != std::string::npos ||
			    text.find( "[shared]" ) != std::string::npos ||
			    text.find( "auto_restart = on\n" ) == std::string::npos ||
			    text.find( "ghost.opacity = 0.25\n" ) == std::string::npos ||
			    text.find( "[other]\nmod.speedometer.label = \"km/h\"\n" ) == std::string::npos ||
			    !fs::exists( fs::u8path( folder.file( "backups/config-v1.ini" ) ) ) )
				return false;

			Config config;

			if( !config.load( folder.path( ) ) )
				return false;

			const file_settings_t settings = add_file_settings( config );
			return !config.toggle( settings.m_timer ) && config.toggle( settings.m_restart ) &&
			       config.decimal( settings.m_opacity ) == 0.25f && config.integer( settings.m_limit ) == 9;
		}

		// a value for a setting nobody added (a mod that isn't loaded) is kept
		// and written back, so it is there when the setting returns.
		bool test_config_unknown_kept( ) {
			TempFolder folder{ "config_unknown" };
			write_file( folder.file( config_file_name ),
			            "version = 2\nhud_timer = 0\nmod.speedometer.size = 3\nmod.speedometer.label = \"km/h\"\n" );
			{
				Config config;

				if( !config.load( folder.path( ) ) )
					return false;

				// only one of the three settings is added before the save.
				const setting_id_t timer = config.add( toggle_setting( "hud_timer", true ) );
				if( config.toggle( timer ) || !config.set_toggle( timer, true ) || !config.save( ) )
					return false;
			}

			// hud_timer is back at its default, so it isn't written.
			const std::string text = read_text( folder.file( settings_file_name ) );
			if( text.find( "hud_timer" ) != std::string::npos ||
			    text.find( "mod.speedometer.size = 3" ) == std::string::npos ||
			    text.find( "mod.speedometer.label = \"km/h\"" ) == std::string::npos )
				return false;

			Config config;

			if( !config.load( folder.path( ) ) )
				return false;

			// the others get their saved values when added later.
			const setting_id_t size =
			    config.add( { "mod.speedometer.size", "speedometer", "HUD", "Size", "How big the speedometer is.",
			                  setting_type_t::integer, 1.0, 1.0, 5.0, nullptr } );
			const setting_id_t label = config.add( { "mod.speedometer.label", "speedometer", "HUD", "Label",
			                                         "The unit shown.", setting_type_t::text, 0.0, 0.0, 0.0, "ups" } );

			return config.integer( size ) == 3 && std::strcmp( config.text( label ), "km/h" ) == 0;
		}

		// a corrupt file is moved aside (the user's edits aren't lost), the
		// defaults stay, and the next save writes a good file.
		bool test_config_corrupt( ) {
			TempFolder        folder{ "config_corrupt" };
			const std::string garbage = "\x01\x02 this is not a config file\nhud_timer 0\n";
			write_file( folder.file( config_file_name ), garbage );
			{
				// the file is moved aside, and a new one can be saved.
				Config             config;
				const setting_id_t timer = config.add( toggle_setting( "hud_timer", true ) );
				if( config.load( folder.path( ) ) || !config.toggle( timer ) ||
				    folder.count( "config.ini.corrupt-" ) != 1 ||
				    fs::exists( fs::u8path( folder.file( config_file_name ) ) ) )
					return false;

				if( !config.set_toggle( timer, false ) || !config.save( ) )
					return false;
			}

			Config             config;
			const setting_id_t timer = config.add( toggle_setting( "hud_timer", true ) );

			return config.load( folder.path( ) ) && !config.toggle( timer );
		}

		// a file from a newer client is never overwritten: the defaults are
		// used and save refuses.
		bool test_config_newer( ) {
			TempFolder        folder{ "config_newer" };
			const std::string future = "version = 99\n[future_section]\nwhatever = 1\n";
			write_file( folder.file( config_file_name ), future );

			// loading fails and nothing is written.
			Config             config;
			const setting_id_t timer = config.add( toggle_setting( "hud_timer", true ) );

			return !config.load( folder.path( ) ) && config.toggle( timer ) && !config.save( ) &&
			       read_text( folder.file( config_file_name ) ) == future && folder.count( "config.ini.corrupt-" ) == 0;
		}

		// in a well-formed file, a value of the wrong type or out of range is
		// dropped and that setting keeps its default; the rest load.
		bool test_config_invalid_values( ) {
			TempFolder folder{ "config_values" };
			write_file( folder.file( config_file_name ),
			            "version = 2\nhud_timer = maybe\ndemo_limit = 5000\nboard_url = 12\nrestart_key = 7.5\n"
			            "ghost.opacity = \"0.75\"\nauto_restart = true\n" );

			Config config;

			if( !config.load( folder.path( ) ) )
				return false;

			// bad values are left at the default.
			const file_settings_t settings = add_file_settings( config );
			return config.toggle( settings.m_timer ) && config.integer( settings.m_limit ) == 50 &&
			       std::strcmp( config.text( settings.m_url ), "12" ) == 0 && config.key( settings.m_key ) == 19 &&
			       config.decimal( settings.m_opacity ) == 0.5f && config.toggle( settings.m_restart );
		}

		// a value that doesn't fit its setting, as an older build may find it, is written back until the player
		// changes the setting.
		bool test_config_unfit_kept( ) {
			TempFolder folder{ "config_unfit" };
			write_file( folder.file( settings_file_name ),
			            "version = 3\n[general]\nhud_timer = off\ndemo_limit = 5000\n" );
			{
				Config                config;
				const file_settings_t settings = add_file_settings( config );

				if( !config.load( folder.path( ) ) || config.integer( settings.m_limit ) != 50 )
					return false;

				// something else is saved.
				if( !config.set_toggle( settings.m_timer, true ) || !config.save( ) )
					return false;
			}

			if( read_text( folder.file( settings_file_name ) ).find( "demo_limit = 5000\n" ) == std::string::npos )
				return false;

			// now the setting itself.
			{
				Config                config;
				const file_settings_t settings = add_file_settings( config );

				if( !config.load( folder.path( ) ) || !config.set_integer( settings.m_limit, 20 ) || !config.save( ) )
					return false;
			}

			const std::string text = read_text( folder.file( settings_file_name ) );
			return text.find( "demo_limit = 20\n" ) != std::string::npos && text.find( "5000" ) == std::string::npos;
		}

		// without a settings.ini, what state.ini remembers is still read.
		bool test_config_state_alone( ) {
			TempFolder folder{ "config_state_alone" };
			write_file( folder.file( state_file_name ), "version = 1\n[cm]\nboard_tab = 2\n" );

			Config         config;
			setting_info_t tab = toggle_setting( "cm.board_tab", false );
			tab.m_type         = setting_type_t::integer;
			tab.m_maximum      = 5.0;
			tab.m_store        = setting_store_t::state;

			const setting_id_t setting = config.add( tab );
			return config.load( folder.path( ) ) && config.integer( setting ) == 2;
		}

		// settings.ini is there but doesn't open (a folder of its name): nothing is written this session.
		bool test_config_locked( ) {
			TempFolder folder{ "config_locked" };
			fs::create_directories( fs::u8path( folder.file( settings_file_name ) ) );

			Config             config;
			const setting_id_t timer = config.add( toggle_setting( "hud_timer", true ) );

			return !config.load( folder.path( ) ) && config.set_toggle( timer, false ) && !config.save( ) &&
			       !fs::exists( fs::u8path( folder.file( state_file_name ) ) );
		}

		// saves again and again, for up to ten seconds, until there is something to write: a worker that was late has
		// found out by then that its last write failed.
		bool saves_again( Config& config ) {
			for( int wait = 0; wait < 1000; ++wait ) {
				if( config.save( ) )
					return true;

				std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
			}

			return false;
		}

		// the same, until the file has the text.
		bool saves_until( Config& config, const std::string& file, const char* text ) {
			for( int wait = 0; wait < 1000; ++wait ) {
				if( read_text( file ).find( text ) != std::string::npos )
					return true;

				config.save( );
				std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
			}

			return false;
		}

		// a write that failed is tried again by the next save, though nothing changed since.
		bool test_config_write_retried( ) {
			TempFolder        folder{ "config_retry" };
			const std::string file    = folder.file( settings_file_name );
			const fs::path    blocked = fs::u8path( file + ".tmp" );
			fs::create_directories( blocked );

			Config             config;
			const setting_id_t timer = config.add( toggle_setting( "hud_timer", true ) );

			if( !config.load( folder.path( ) ) || !config.set_toggle( timer, false ) || !config.save( ) )
				return false;

			// the file can't be written until the first try has failed.
			const bool failed = saves_again( config );
			fs::remove( blocked );

			return failed && saves_until( config, file, "hud_timer = off" );
		}

		// loading tells listeners about every value that changed.
		bool test_config_load_notifies( ) {
			TempFolder         folder{ "config_notify" };
			Config             config;
			const setting_id_t restart = config.add( toggle_setting( "auto_restart", false ) );
			const setting_id_t timer   = config.add( toggle_setting( "hud_timer", true ) );
			changes_t          changes;
			config.add_listener( &count_change, &changes );

			// only one of the two values differs from the default.
			write_file( folder.file( config_file_name ), "version = 2\nhud_timer = 1\nauto_restart = 1\n" );
			return config.load( folder.path( ) ) && changes.m_calls == 1 && changes.m_last == restart &&
			       config.toggle( restart ) && config.toggle( timer );
		}

		// the new files: sections, places, bare values, state names by section; a bad line is skipped and named, the
		// rest read.
		bool ini_format( ) {
			ini_document_t ini{ };

			if( parse_ini( "\xEF\xBB\xBF# c\r\nversion = 3\r\n[hud]\r\nname = \"a \\\"b\\\" \\\\ \\n\"\r\nsway = "
			               "off\r\nsway @ coop  blue = on\r\n"
			               "bad line\nsway @ coop! = on\nx = \"open\n[bad section\nlast = 1\n",
			               3, false, ini ) != ini_parse_t::parsed ||
			    ini.m_lines.size( ) != 4 || ini.m_lines[ 0 ].m_value != "a \"b\" \\ \n" || !ini.m_lines[ 0 ].m_quoted ||
			    ini.m_lines[ 0 ].m_section != "hud" || ini.m_lines[ 2 ].m_place != "coop blue" ||
			    ini.m_lines[ 2 ].m_value != "on" || ini.m_lines[ 3 ].m_name != "last" ||
			    ini.m_lines[ 3 ].m_section != "" || ini.m_skipped.size( ) != 4 || ini.m_skipped[ 0 ].m_line != 7 )
				return false;

			// state files keep the section in the name.
			if( parse_ini( "version = 1\n[cm]\nboard_tab = 1\n[client]\nplain = 2\n", 1, true, ini ) !=
			        ini_parse_t::parsed ||
			    ini.m_lines.size( ) != 2 || ini.m_lines[ 0 ].m_name != "cm.board_tab" ||
			    ini.m_lines[ 1 ].m_name != "plain" )
				return false;

			// no version, a zero byte and a newer version.
			if( parse_ini( "name = 1\n", 3, false, ini ) != ini_parse_t::unusable ||
			    parse_ini( std::string{ "version = 3\n\0", 13 }, 3, false, ini ) != ini_parse_t::unusable ||
			    parse_ini( "version = 4\nname = 1\n", 3, false, ini ) != ini_parse_t::newer ||
			    ini.m_lines.size( ) != 1 )
				return false;

			return true;
		}

		// numbers and names read and write the same in any locale.
		bool number_format( ) {
			double value{ };

			return parse_config_number( setting_type_t::toggle, "on", value ) && value == 1.0 &&
			       parse_config_number( setting_type_t::toggle, "off", value ) && value == 0.0 &&
			       format_config_number( setting_type_t::decimal, 0.1f ) == "0.1" &&
			       format_config_number( setting_type_t::decimal, 1.0 ) == "1" &&
			       format_config_number( setting_type_t::integer, -5.0 ) == "-5" &&
			       format_config_number( setting_type_t::toggle, 1.0 ) == "1" &&
			       parse_config_number( setting_type_t::decimal, "0.1", value ) &&
			       static_cast< float >( value ) == 0.1f &&
			       parse_config_number( setting_type_t::decimal, "1e-7", value ) &&
			       !parse_config_number( setting_type_t::decimal, "1,5", value ) &&
			       !parse_config_number( setting_type_t::decimal, "nan", value ) &&
			       !parse_config_number( setting_type_t::decimal, "1e999", value ) &&
			       parse_config_number( setting_type_t::integer, "+5", value ) && value == 5.0 &&
			       !parse_config_number( setting_type_t::integer, "2147483648", value ) &&
			       !parse_config_number( setting_type_t::integer, "1.5", value ) &&
			       parse_config_number( setting_type_t::toggle, "false", value ) && value == 0.0 &&
			       !parse_config_number( setting_type_t::toggle, "2", value ) &&
			       config_name_valid( "mod.speedometer-v2_size" ) && !config_name_valid( "" ) &&
			       !config_name_valid( "a b" );
		}

		// the file format itself: comments, a BOM and CRLF are fine; a later
		// line for a name wins; every structural error is malformed; numbers
		// don't depend on the locale.
		bool test_config_format( ) {
			config_document_t document{ };

			// a well-formed file.
			if( parse_config( "\xEF\xBB\xBF# comment\r\n; another\r\nversion = 2\r\n\r\nname = \"a \\\"b\\\" \\\\ "
			                  "\\n\"\r\nnumber = 4\r\nnumber = -3\r\n",
			                  document ) != config_parse_t::parsed ||
			    document.m_version != 2 || document.m_lines.size( ) != 2 ||
			    document.m_lines[ 0 ].m_value != "a \"b\" \\ \n" || !document.m_lines[ 0 ].m_quoted ||
			    document.m_lines[ 1 ].m_value != "-3" )
				return false;

			// broken ones.
			const char* const malformed[]{
			    "",
			    "name = 1\n",
			    "version = 2\n[unknown]\n",
			    "version = 1\n[shared\n",
			    "version = 2\nbad name = 1\n",
			    "version = 2\nname = \"unterminated\n",
			    "version = 2\nname = \"bad \\q escape\"\n",
			    "version = 2\nname = \"a\" trailing\n",
			    "version = 2\nno equals sign\n",
			    "version = one\n",
			};

			for( const char* text : malformed )
				if( parse_config( text, document ) != config_parse_t::malformed )
					return false;

			// one from a newer client.
			if( parse_config( "garbage first\nversion = 3\n[future]\n", document ) != config_parse_t::newer )
				return false;

			return ini_format( ) && number_format( );
		}

		// a choice setting that offers the first three of choices.
		setting_info_t choice_setting( const char* fallback, const setting_choice_t* choices ) {
			setting_info_t info{ "timer_compare",
			                     "client",
			                     "Timer",
			                     "Compare against",
			                     "What splits are measured against.",
			                     setting_type_t::choice,
			                     0.0,
			                     0.0,
			                     0.0,
			                     fallback };
			info.m_choices      = choices;
			info.m_choice_count = choices ? 3 : 0;

			return info;
		}

		// a choice setting: stored as its id, read with text( ), refusing ids
		// it doesn't offer. an id it doesn't offer (a removed choice, or one
		// hidden for now) reads as the default and is kept in the file.
		bool test_config_choice( ) {
			setting_choice_t choices[]{
			    { "pb", "Personal best" }, { "sum_of_best", "Sum of best" }, { "none", "Nothing" } };

			// the list must exist and offer the default.
			Config     refuses;
			const bool added = refuses.add( choice_setting( "golds", choices ) ) == invalid_setting &&
			                   refuses.add( choice_setting( nullptr, choices ) ) == invalid_setting &&
			                   refuses.add( choice_setting( "pb", nullptr ) ) == invalid_setting;

			// a choice is saved as its id.
			TempFolder folder{ "config_choice" };
			{
				Config             config;
				const setting_id_t compare = config.add( choice_setting( "pb", choices ) );
				if( !added || !config.load( folder.path( ) ) || std::strcmp( config.text( compare ), "pb" ) != 0 ||
				    !config.set_text( compare, "sum_of_best" ) || config.set_text( compare, "golds" ) ||
				    config.set_text( compare, nullptr ) || std::strcmp( config.text( compare ), "sum_of_best" ) != 0 ||
				    config.set_decimal( compare, 1.0f ) || !config.save( ) )
					return false;
			}

			if( read_text( folder.file( settings_file_name ) )
			        .find( "Default: pb (pb, sum_of_best, none).\ntimer_compare = sum_of_best\n" ) ==
			    std::string::npos )
				return false;

			// read back; then the owner hides "none" (a null id ends the list).
			Config             config;
			const setting_id_t compare = config.add( choice_setting( "pb", choices ) );
			if( !config.load( folder.path( ) ) || std::strcmp( config.text( compare ), "sum_of_best" ) != 0 ||
			    !config.set_text( compare, "none" ) )
				return false;

			// a hidden choice reads as the default until it is back.
			choices[ 2 ]      = { };
			const bool hidden = std::strcmp( config.text( compare ), "pb" ) == 0 && !config.set_text( compare, "none" );
			choices[ 2 ]      = { "none", "Nothing" };
			const bool shown  = std::strcmp( config.text( compare ), "none" ) == 0 && config.reset( compare ) &&
			                   std::strcmp( config.text( compare ), "pb" ) == 0;

			// a stored id the list doesn't have reads as the default and stays.
			const setting_id_t timer = config.add( toggle_setting( "hud_timer", true ) );
			write_file( folder.file( settings_file_name ), "version = 3\ntimer_compare = golds\n" );
			const bool removed = config.load( folder.path( ) ) && std::strcmp( config.text( compare ), "pb" ) == 0 &&
			                     config.set_toggle( timer, false ) && config.save( );
			config.load( folder.path( ) );

			return hidden && shown && removed &&
			       read_text( folder.file( settings_file_name ) ).find( "timer_compare = golds\n" ) !=
			           std::string::npos;
		}

		// a choice's id can be any text, such as the name of someone's viewsnap route. a line break in it stays within the
		// comment above the setting: the next start reads the same choice, and no other setting from the comment.
		bool test_config_choice_comment( ) {
			const setting_choice_t choices[]{ { "first\ntimer_show = off\n# one", "First" },
			                                  { "say \"hi\"\ntimer_show = off\n# two", "Second" },
			                                  { "none", "Nothing" } };
			TempFolder             folder{ "config_choice_comment" };
			{
				Config config;
				config.add( toggle_setting( "timer_show", true ) );
				const setting_id_t compare = config.add( choice_setting( choices[ 0 ].m_id, choices ) );
				if( !config.load( folder.path( ) ) || !config.set_text( compare, choices[ 1 ].m_id ) || !config.save( ) )
					return false;
			}

			Config             config;
			const setting_id_t timer   = config.add( toggle_setting( "timer_show", true ) );
			const setting_id_t compare = config.add( choice_setting( choices[ 0 ].m_id, choices ) );
			return config.load( folder.path( ) ) && config.toggle( timer ) &&
			       std::strcmp( config.text( compare ), choices[ 1 ].m_id ) == 0;
		}

		// an override is what the getters return, while the saved value keeps
		// taking writes; listeners hear only what changes the value read.
		bool test_config_override( ) {
			TempFolder folder{ "config_override" };
			Config     config;

			if( !config.load( folder.path( ) ) )
				return false;

			// an override changes what is read, not what is saved.
			const file_settings_t settings = add_file_settings( config );
			changes_t             changes;
			config.add_listener( &count_change, &changes );

			if( !config.set_override( settings.m_timer, 0.0 ) || config.toggle( settings.m_timer ) ||
			    config.saved( settings.m_timer ) != 1.0 || !config.overridden( settings.m_timer ) ||
			    changes.m_calls != 1 || changes.m_last != settings.m_timer )
				return false;

			// the same value again, and one equal to the saved value, change nothing.
			if( !config.set_override( settings.m_timer, 0.0 ) || !config.set_override( settings.m_limit, 50.0 ) ||
			    changes.m_calls != 1 )
				return false;

			// writes, resets and a load go to the saved value behind it.
			if( !config.set_integer( settings.m_limit, 7 ) || config.integer( settings.m_limit ) != 50 ||
			    config.saved( settings.m_limit ) != 7.0 || !config.reset( settings.m_timer ) ||
			    config.toggle( settings.m_timer ) || changes.m_calls != 1 )
				return false;

			write_file( folder.file( config_file_name ), "version = 2\nhud_timer = 1\ndemo_limit = 9\n" );

			if( !config.load( folder.path( ) ) || config.integer( settings.m_limit ) != 50 ||
			    config.saved( settings.m_limit ) != 9.0 || changes.m_calls != 1 )
				return false;

			// cleared, the saved value is read again.
			if( !config.clear_override( settings.m_limit ) || config.clear_override( settings.m_limit ) ||
			    config.overridden( settings.m_limit ) || config.integer( settings.m_limit ) != 9 ||
			    changes.m_calls != 2 || changes.m_last != settings.m_limit )
				return false;

			// values a type can't hold are refused.
			return config.set_override( settings.m_opacity, 0.25 ) && config.decimal( settings.m_opacity ) == 0.25f &&
			       !config.set_override( settings.m_opacity, 1.5 ) && !config.set_override( settings.m_timer, 2.0 ) &&
			       !config.set_override( settings.m_limit, 1.5 ) && !config.set_override( settings.m_key, 1.0 ) &&
			       !config.set_override( settings.m_url, 0.0 ) && !config.set_override( invalid_setting, 0.0 ) &&
			       !config.clear_override( invalid_setting ) && config.saved( settings.m_url ) == 0.0 &&
			       config.saved( invalid_setting ) == 0.0;
		}

		// the file holds the saved value, not the override.
		bool test_config_override_not_saved( ) {
			TempFolder folder{ "config_override_file" };
			{
				Config config;

				if( !config.load( folder.path( ) ) )
					return false;

				// a stand-in changes nothing to save.
				const setting_id_t timer = config.add( toggle_setting( "hud_timer", true ) );
				if( !config.set_override( timer, 0.0 ) || config.save( ) )
					return false;
			}

			// no file was written.
			return folder.count( settings_file_name ) == 0;
		}

		// the settings the migration fixture holds, a client's and a mod's,
		// two of them state.
		struct migrated_t {
			setting_id_t m_sway;
			setting_id_t m_reflex;
			setting_id_t m_fov;
			setting_id_t m_colour;
			setting_id_t m_chamber;
			setting_id_t m_tab;
			setting_id_t m_partner;
			setting_id_t m_livesplit;
		};

		constexpr setting_choice_t reflex_choices[]{ { "off", "Off" }, { "on", "On" }, { "boost", "On + boost" } };

		migrated_t add_migrated( Config& config ) {
			setting_info_t reflex{ "video_reflex",
			                       "client",
			                       "Frame rate & latency",
			                       "NVIDIA Reflex",
			                       "Lowers input latency on NVIDIA cards.",
			                       setting_type_t::choice,
			                       0.0,
			                       0.0,
			                       0.0,
			                       "off" };
			reflex.m_choices      = reflex_choices;
			reflex.m_choice_count = 3;

			setting_info_t chamber{ "menu.last_chamber",
			                        "client",
			                        "Menu",
			                        "Last chamber",
			                        "The chamber the menu opened last.",
			                        setting_type_t::text,
			                        0.0,
			                        0.0,
			                        0.0,
			                        "" };
			setting_info_t tab{ "cm.board_tab",
			                    "client",
			                    "Challenge mode",
			                    "Board tab",
			                    "The board's tab.",
			                    setting_type_t::integer,
			                    0.0,
			                    0.0,
			                    3.0,
			                    nullptr };
			setting_info_t partner{ "practice.with_partner",
			                        "client",
			                        "Practice",
			                        "With partner",
			                        "Practice with a partner.",
			                        setting_type_t::toggle,
			                        0.0,
			                        0.0,
			                        1.0,
			                        nullptr };
			chamber.m_store = tab.m_store = partner.m_store = setting_store_t::state;

			migrated_t settings{ };
			settings.m_sway   = config.add( { "feature_no_weapon_sway", "client", "Rendering", "Remove weapon sway",
			                                  "Keeps the portal gun still while you move.", setting_type_t::toggle, 1.0,
			                                  0.0, 1.0, nullptr } );
			settings.m_reflex = config.add( reflex );
			settings.m_fov =
			    config.add( { "game_options.fov", "client", "Display", "Field of view", "The game's field of view.",
			                  setting_type_t::integer, 90.0, 75.0, 120.0, nullptr } );
			settings.m_colour =
			    config.add( { "crosshair_colour", "client", "Crosshair", "Colour", "The drawn crosshair's colour.",
			                  setting_type_t::text, 0.0, 0.0, 0.0, "#FFFFFF" } );
			settings.m_chamber = config.add( chamber );
			settings.m_tab     = config.add( tab );
			settings.m_partner = config.add( partner );
			settings.m_livesplit =
			    config.add( { "livesplit_enabled", "livesplit", "LiveSplit", "Connect to LiveSplit",
			                  "Sends splits to LiveSplit.", setting_type_t::toggle, 1.0, 0.0, 1.0, nullptr } );

			return settings;
		}

		// the file order features/settings installs, for three of them.
		bool order_migrated( void*, const setting_info_t& info, setting_file_place_t& place ) {
			// page, section and position of each.
			if( std::strcmp( info.m_name, "game_options.fov" ) == 0 )
				place = { "video", "Display", 10 };
			else if( std::strcmp( info.m_name, "video_reflex" ) == 0 )
				place = { "video", "Frame rate & latency", 11 };
			else if( std::strcmp( info.m_name, "feature_no_weapon_sway" ) == 0 )
				place = { "performance", "Rendering", 50 };
			else
				return false;

			return true;
		}

		// a real-shaped config.ini fixture moves to settings.ini and state.ini once: the first save writes both, then
		// backs the old file up; a start stopped before that migrates again.
		bool test_config_migration( ) {
			TempFolder        folder{ "config_migration" };
			const std::string old = read_text( fixture_path( "fixtures/config/config-v2.ini" ) );
			write_file( folder.file( config_file_name ), old );

			// the game stops before its first save: nothing moved.
			{
				Config config;
				add_migrated( config );

				if( old.empty( ) || !config.load( folder.path( ) ) )
					return false;
			}

			if( folder.count( settings_file_name ) != 0 || read_text( folder.file( config_file_name ) ) != old )
				return false;

			{
				Config config;

				// the first save writes the new files.
				config.set_file_order( &order_migrated, nullptr );

				const migrated_t settings = add_migrated( config );
				if( !config.load( folder.path( ) ) || config.toggle( settings.m_sway ) ||
				    std::strcmp( config.text( settings.m_reflex ), "boost" ) != 0 ||
				    config.integer( settings.m_fov ) != 105 ||
				    std::strcmp( config.text( settings.m_chamber ), "sp_a3_crazy_box" ) != 0 ||
				    config.integer( settings.m_tab ) != 1 || !config.toggle( settings.m_partner ) ||
				    !config.toggle( settings.m_livesplit ) || !config.save( ) )
					return false;
			}

			// they match the fixtures, and the old file is backed up.
			const std::string settings_text = read_text( folder.file( settings_file_name ) );
			const std::string state_text    = read_text( folder.file( state_file_name ) );

			if( settings_text != read_text( fixture_path( "fixtures/config/settings-v3.ini" ) ) ||
			    state_text != read_text( fixture_path( "fixtures/config/state-v1.ini" ) ) ||
			    read_text( folder.file( "backups/config-v2.ini" ) ) != old || folder.count( config_file_name ) != 0 )
				return false;

			// a second start reads the new files and has nothing to save.
			Config config;
			config.set_file_order( &order_migrated, nullptr );
			const migrated_t settings = add_migrated( config );

			return config.load( folder.path( ) ) && !config.save( ) && config.integer( settings.m_fov ) == 105 &&
			       config.integer( settings.m_tab ) == 1 &&
			       read_text( folder.file( settings_file_name ) ) == settings_text && folder.count( "backups" ) == 1;
		}

		// values by place: kept beside the value, in order, checked against
		// the setting's type; they survive a save and a load.
		bool test_config_variants( ) {
			TempFolder folder{ "config_variants" };
			{
				Config config;
				config.set_file_order( &order_migrated, nullptr );
				const migrated_t settings = add_migrated( config );

				if( !config.load( folder.path( ) ) )
					return false;

				// good and bad values by place.
				const setting_variant_t sway[]{ { "coop", 0.0, nullptr }, { "cm  sp_a1_intro1", 1.0, nullptr } };
				const setting_variant_t bad_value[]{ { "coop", 2.0, nullptr } };
				const setting_variant_t bad_place[]{ { "co=op", 1.0, nullptr } };
				const setting_variant_t reflex[]{ { "fullgame", 0.0, "on" } };
				const setting_variant_t unknown_choice[]{ { "fullgame", 0.0, "max" } };

				if( !config.set_variants( settings.m_sway, sway, 2 ) ||
				    config.set_variants( settings.m_sway, bad_value, 1 ) ||
				    config.set_variants( settings.m_sway, bad_place, 1 ) ||
				    config.set_variants( settings.m_reflex, unknown_choice, 1 ) ||
				    !config.set_variants( settings.m_reflex, reflex, 1 ) ||
				    config.variant_count( settings.m_sway ) != 2 ||
				    config.set_variants( invalid_setting, nullptr, 0 ) || !config.save( ) )
					return false;
			}

			// the file lists each place under its setting.
			const std::string text = read_text( folder.file( settings_file_name ) );
			if( text.find( "[performance]\n# --- Rendering ---\n# Remove weapon sway. Keeps the portal gun still while "
			               "you move. Default: on.\n"
			               "feature_no_weapon_sway @ coop = off\nfeature_no_weapon_sway @ cm sp_a1_intro1 = on\n" ) ==
			        std::string::npos ||
			    text.find( "video_reflex @ fullgame = on\n" ) == std::string::npos ||
			    text.find( "video_reflex = " ) != std::string::npos )
				return false;

			// they load back, and can be removed.
			Config            config;
			const migrated_t  settings = add_migrated( config );
			setting_variant_t first{ };
			setting_variant_t reflex{ };

			return config.load( folder.path( ) ) && config.variant_count( settings.m_sway ) == 2 &&
			       config.variant( settings.m_sway, 0, first ) && std::strcmp( first.m_place, "coop" ) == 0 &&
			       first.m_value == 0.0 && config.variant( settings.m_reflex, 0, reflex ) &&
			       std::strcmp( reflex.m_text, "on" ) == 0 && !config.variant( settings.m_sway, 2, first ) &&
			       config.set_variants( settings.m_sway, nullptr, 0 ) && config.variant_count( settings.m_sway ) == 0;
		}

		// a line that doesn't read is skipped: the others load, a copy of the
		// file is kept once, and the next save leaves the line out.
		bool test_config_bad_line( ) {
			TempFolder        folder{ "config_bad_line" };
			const std::string text =
			    "version = 3\n[general]\nhud_timer = off\nthis is not a setting\ndemo_limit = 7\nboard_url = \"open\n";
			write_file( folder.file( settings_file_name ), text );

			// two starts: one copy of the file is kept.
			for( int start = 0; start < 2; ++start ) {
				Config                config;
				const file_settings_t settings = add_file_settings( config );
				if( !config.load( folder.path( ) ) || config.toggle( settings.m_timer ) ||
				    config.integer( settings.m_limit ) != 7 ||
				    std::strcmp( config.text( settings.m_url ), "https://example.invalid/api/v1" ) != 0 ||
				    folder.count( "settings.ini.bad-" ) != 1 )
					return false;
			}

			Config                config;
			const file_settings_t settings = add_file_settings( config );

			if( !config.load( folder.path( ) ) || !config.save( ) )
				return false;

			config.load( folder.path( ) );
			const std::string saved = read_text( folder.file( settings_file_name ) );

			return saved.find( "this is not" ) == std::string::npos &&
			       saved.find( "demo_limit = 7\n" ) != std::string::npos && !config.toggle( settings.m_timer );
		}

		// settings.ini from a newer client is read but never written; one
		// without a version is moved aside.
		bool test_config_newer_settings( ) {
			TempFolder        folder{ "config_newer_settings" };
			const std::string future = "version = 4\n[general]\nhud_timer = off\n";
			write_file( folder.file( settings_file_name ), future );
			Config config;

			// a newer version is left as it is.
			const setting_id_t timer = config.add( toggle_setting( "hud_timer", true ) );
			if( config.load( folder.path( ) ) || config.toggle( timer ) || !config.set_toggle( timer, true ) ||
			    config.save( ) || read_text( folder.file( settings_file_name ) ) != future )
				return false;

			// without a version the file is moved aside.
			write_file( folder.file( settings_file_name ), "hud_timer = off\n" );
			return !config.load( folder.path( ) ) && config.toggle( timer ) &&
			       folder.count( "settings.ini.corrupt-" ) == 1;
		}

		constexpr test_t tests[]{
		    { "config_defaults", test_config_defaults },
		    { "config_find_or_add", test_config_find_or_add },
		    { "config_listeners", test_config_listeners },
		    { "config_files", test_config_files },
		    { "config_old_profiles", test_config_old_profiles },
		    { "config_before_regroup", test_config_before_regroup },
		    { "config_unknown_kept", test_config_unknown_kept },
		    { "config_corrupt", test_config_corrupt },
		    { "config_newer", test_config_newer },
		    { "config_invalid_values", test_config_invalid_values },
		    { "config_unfit_kept", test_config_unfit_kept },
		    { "config_state_alone", test_config_state_alone },
		    { "config_locked", test_config_locked },
		    { "config_write_retried", test_config_write_retried },
		    { "config_load_notifies", test_config_load_notifies },
		    { "config_format", test_config_format },
		    { "config_choice", test_config_choice },
		    { "config_choice_comment", test_config_choice_comment },
		    { "config_override", test_config_override },
		    { "config_override_not_saved", test_config_override_not_saved },
		    { "config_migration", test_config_migration },
		    { "config_variants", test_config_variants },
		    { "config_bad_line", test_config_bad_line },
		    { "config_newer_settings", test_config_newer_settings },
		};
	}

	test_table_t config_tests( ) noexcept {
		return make_table( tests );
	}
}
