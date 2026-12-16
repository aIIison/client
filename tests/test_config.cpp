#include "config.h"
#include "config_file.h"
#include "settings/settings_layout.h"
#include "test_support.h"
#include "tests.h"

#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>

namespace p2sr::tests {
	namespace {
		namespace fs = std::filesystem;

		setting_info_t toggle_setting( const char* name, bool fallback ) {
			return { name, "client", "HUD", "Show timer", "Shows the timer while a run is going.", setting_type_t::toggle, fallback ? 1.0 : 0.0, 0.0, 1.0, nullptr };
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
			settings.m_timer   = config.add( toggle_setting( "hud_timer", true ) );
			settings.m_restart = config.add( toggle_setting( "auto_restart", false ) );
			settings.m_limit   = config.add( { "demo_limit", "client", "Demos", "Demos kept", "How many non-PB demos to keep per chamber.", setting_type_t::integer, 50.0, 0.0, 1000.0, nullptr } );
			settings.m_opacity = config.add( { "ghost.opacity", "client", "Ghost", "Opacity", "How solid the PB ghost looks.", setting_type_t::decimal, 0.5, 0.0, 1.0, nullptr } );
			settings.m_url     = config.add( { "board_url", "client", "Leaderboards", "Board address", "Where the boards are read from.", setting_type_t::text, 0.0, 0.0, 0.0, "https://example.invalid/api/v1" } );
			settings.m_key     = config.add( { "restart_key", "client", "Binds", "Restart", "Restarts the chamber.", setting_type_t::key, 19.0, 0.0, 0.0, nullptr } );
			return settings;
		}

		// settings start at their defaults, are found by name, and reject
		// duplicates, incomplete descriptions, names the file can't hold and
		// out-of-range defaults.
		bool test_config_defaults( ) {
			Config config;
			if( !config.load( "p2sr_test_data_missing_folder" ) || config.count( ) != 0 || config.load( nullptr ) || config.load( "" ) )
				return false;

			const setting_id_t timer = config.add( toggle_setting( "hud_timer", true ) );
			const setting_id_t limit = config.add( { "demo_limit", "client", "Demos", "Demos kept", "How many non-PB demos to keep per chamber.", setting_type_t::integer, 50.0, 0.0, 1000.0, nullptr } );
			const setting_id_t base  = config.add( { "board_url", "client", "Leaderboards", "Board address", "Where the boards are read from.", setting_type_t::text, 0.0, 0.0, 0.0, "https://example.invalid/api/v1" } );
			if( timer == invalid_setting || limit == invalid_setting || base == invalid_setting )
				return false;

			if( config.add( toggle_setting( "hud_timer", false ) ) != invalid_setting ||
			    config.add( { "bad_range", "client", "HUD", "Bad", "Default out of range.", setting_type_t::integer, 5.0, 0.0, 1.0, nullptr } ) != invalid_setting ||
			    config.add( { "no_description", "client", "HUD", "Bad", nullptr, setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } ) != invalid_setting ||
			    config.add( toggle_setting( "has space", false ) ) != invalid_setting || config.add( toggle_setting( "a=b", false ) ) != invalid_setting ||
			    config.add( toggle_setting( nullptr, false ) ) != invalid_setting )
				return false;

			if( !config.toggle( timer ) || config.integer( limit ) != 50 || std::strcmp( config.text( base ), "https://example.invalid/api/v1" ) != 0 )
				return false;

			// a wrong type reads as zero and can't be written.
			if( config.integer( timer ) != 0 || config.set_integer( timer, 1 ) || config.set_integer( limit, 1001 ) )
				return false;

			if( !config.set_integer( limit, 10 ) || config.integer( limit ) != 10 || !config.reset( limit ) || config.integer( limit ) != 50 )
				return false;

			const setting_info_t* info = config.info( timer );
			return config.find( "demo_limit" ) == limit && config.find( "missing" ) == invalid_setting && info &&
			       std::strcmp( info->m_description, "Shows the timer while a run is going." ) == 0 && !config.info( 99 );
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
			Config             config;
			const setting_id_t restart = config.add( toggle_setting( "auto_restart", false ) );
			const setting_id_t timer   = config.add( toggle_setting( "hud_timer", true ) );

			changes_t changes;
			if( !config.add_listener( &count_change, &changes ) || config.add_listener( &count_change, &changes ) )
				return false;

			if( !config.set_toggle( restart, true ) || !config.set_toggle( restart, true ) || changes.m_calls != 1 || changes.m_last != restart )
				return false;

			if( !config.set_toggle( timer, false ) || changes.m_calls != 2 || changes.m_last != timer )
				return false;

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
				if( !config.load( folder.path( ) ) || !config.save( ) )
					return false;

				const file_settings_t settings = add_file_settings( config );
				if( !config.set_toggle( settings.m_timer, false ) || !config.set_toggle( settings.m_restart, true ) || !config.set_integer( settings.m_limit, -0 ) ||
				    !config.set_decimal( settings.m_opacity, 0.1f ) || !config.set_text( settings.m_url, url.c_str( ) ) || !config.set_key( settings.m_key, 42 ) ||
				    !config.save( ) )
					return false;
			}

			// the destructor finished the write.
			const std::string text = read_text( folder.file( config_file_name ) );
			if( text.find( "version = 2\n" ) == std::string::npos || text.find( "\nhud_timer = 0\nauto_restart = 1\n" ) == std::string::npos ||
			    text.find( "ghost.opacity = 0.1\n" ) == std::string::npos || text.find( '[' ) != std::string::npos || folder.count( "config.ini.tmp" ) != 0 )
				return false;

			Config config;
			if( !config.load( folder.path( ) ) )
				return false;

			const file_settings_t settings = add_file_settings( config );
			return !config.toggle( settings.m_timer ) && config.toggle( settings.m_restart ) && config.integer( settings.m_limit ) == 0 &&
			       config.decimal( settings.m_opacity ) == 0.1f && config.text( settings.m_url ) == url && config.key( settings.m_key ) == 42;
		}

		// a file from before Settings was regrouped (#1058): the rows that
		// moved keep their names, so their saved values still load, and each
		// now shows where the layout puts it.
		bool test_config_before_regroup( ) {
			TempFolder folder{ "config_before_regroup" };
			write_file( folder.file( config_file_name ), "version = 2\nfeature_prevent_ehm = 1\nfeature_no_weapon_sway = 1\nfeature_cm_timer = 0\n" );
			Config config;
			if( !config.load( folder.path( ) ) )
				return false;

			const setting_id_t ehm   = config.add( { "feature_prevent_ehm", "client", "Fixes", "Prevent EHM", "", setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } );
			const setting_id_t sway  = config.add( { "feature_no_weapon_sway", "client", "Portal gun", "No weapon sway", "", setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } );
			const setting_id_t timer = config.add( { "feature_cm_timer", "client", "Timer", "Challenge mode timer", "", setting_type_t::toggle, 1.0, 0.0, 1.0, nullptr } );
			const bool         kept  = config.toggle( ehm ) && config.toggle( sway ) && !config.toggle( timer );
			const bool         shown = std::strcmp( settings::shown_section( *config.info( ehm ) ), "EHM" ) == 0 && std::strcmp( settings::shown_section( *config.info( sway ) ), "Portal gun" ) == 0 &&
			                   std::strcmp( settings::layout_pages[ settings::shown_page( *config.info( ehm ) ) ].m_id, "session" ) == 0 &&
			                   std::strcmp( settings::layout_pages[ settings::section_page( "Timer" ) ].m_id, "timer" ) == 0;
			return kept && shown;
		}

		// a version 1 file with profile sections loads the challenge mode
		// (first) profile's values, over [shared], and ignores the other
		// profiles and the profile line; the next save writes no sections.
		bool test_config_old_profiles( ) {
			TempFolder folder{ "config_old_profiles" };
			write_file( folder.file( config_file_name ), "version = 1\nprofile = practice\n\n[shared]\nhud_timer = 0\ndemo_limit = 7\n\n"
			                                             "[challenge_mode]\nauto_restart = 1\nghost.opacity = 0.25\ndemo_limit = 9\nmod.speedometer.label = \"km/h\"\n\n"
			                                             "[fullgame]\nauto_restart = 0\nghost.opacity = 0.5\n\n[practice]\nauto_restart = 0\nghost.opacity = 0.75\nhud_timer = 1\n" );
			{
				Config config;
				if( !config.load( folder.path( ) ) )
					return false;

				const file_settings_t settings = add_file_settings( config );
				if( config.toggle( settings.m_timer ) || !config.toggle( settings.m_restart ) || config.decimal( settings.m_opacity ) != 0.25f ||
				    config.integer( settings.m_limit ) != 9 || !config.save( ) )
					return false;
			}

			const std::string text = read_text( folder.file( config_file_name ) );
			if( text.find( "version = 2\n" ) == std::string::npos || text.find( '[' ) != std::string::npos || text.find( "profile" ) != std::string::npos ||
			    text.find( "auto_restart = 1\n" ) == std::string::npos || text.find( "ghost.opacity = 0.25\n" ) == std::string::npos ||
			    text.find( "mod.speedometer.label = \"km/h\"\n" ) == std::string::npos )
				return false;

			Config config;
			if( !config.load( folder.path( ) ) )
				return false;

			const file_settings_t settings = add_file_settings( config );
			return !config.toggle( settings.m_timer ) && config.toggle( settings.m_restart ) && config.decimal( settings.m_opacity ) == 0.25f &&
			       config.integer( settings.m_limit ) == 9;
		}

		// a value for a setting nobody added (a mod that isn't loaded) is kept
		// and written back, so it is there when the setting returns.
		bool test_config_unknown_kept( ) {
			TempFolder folder{ "config_unknown" };
			write_file( folder.file( config_file_name ), "version = 2\nhud_timer = 0\nmod.speedometer.size = 3\nmod.speedometer.label = \"km/h\"\n" );
			{
				Config config;
				if( !config.load( folder.path( ) ) )
					return false;

				const setting_id_t timer = config.add( toggle_setting( "hud_timer", true ) );
				if( config.toggle( timer ) || !config.set_toggle( timer, true ) || !config.save( ) )
					return false;
			}

			const std::string text = read_text( folder.file( config_file_name ) );
			if( text.find( "hud_timer = 1" ) == std::string::npos || text.find( "mod.speedometer.size = 3" ) == std::string::npos ||
			    text.find( "mod.speedometer.label = \"km/h\"" ) == std::string::npos )
				return false;

			Config config;
			if( !config.load( folder.path( ) ) )
				return false;

			const setting_id_t size  = config.add( { "mod.speedometer.size", "speedometer", "HUD", "Size", "How big the speedometer is.", setting_type_t::integer, 1.0, 1.0, 5.0, nullptr } );
			const setting_id_t label = config.add( { "mod.speedometer.label", "speedometer", "HUD", "Label", "The unit shown.", setting_type_t::text, 0.0, 0.0, 0.0, "ups" } );
			return config.integer( size ) == 3 && std::strcmp( config.text( label ), "km/h" ) == 0;
		}

		// a corrupt file is moved aside (the user's edits aren't lost), the
		// defaults stay, and the next save writes a good file.
		bool test_config_corrupt( ) {
			TempFolder        folder{ "config_corrupt" };
			const std::string garbage = "\x01\x02 this is not a config file\nhud_timer 0\n";
			write_file( folder.file( config_file_name ), garbage );
			{
				Config             config;
				const setting_id_t timer = config.add( toggle_setting( "hud_timer", true ) );
				if( config.load( folder.path( ) ) || !config.toggle( timer ) || folder.count( "config.ini.corrupt-" ) != 1 || fs::exists( fs::u8path( folder.file( config_file_name ) ) ) )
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

			Config             config;
			const setting_id_t timer = config.add( toggle_setting( "hud_timer", true ) );
			return !config.load( folder.path( ) ) && config.toggle( timer ) && !config.save( ) && read_text( folder.file( config_file_name ) ) == future &&
			       folder.count( "config.ini.corrupt-" ) == 0;
		}

		// in a well-formed file, a value of the wrong type or out of range is
		// dropped and that setting keeps its default; the rest load.
		bool test_config_invalid_values( ) {
			TempFolder folder{ "config_values" };
			write_file( folder.file( config_file_name ), "version = 2\nhud_timer = maybe\ndemo_limit = 5000\nboard_url = 12\nrestart_key = 7.5\n"
			                                             "ghost.opacity = \"0.75\"\nauto_restart = true\n" );

			Config config;
			if( !config.load( folder.path( ) ) )
				return false;

			const file_settings_t settings = add_file_settings( config );
			return config.toggle( settings.m_timer ) && config.integer( settings.m_limit ) == 50 && std::strcmp( config.text( settings.m_url ), "12" ) == 0 &&
			       config.key( settings.m_key ) == 19 && config.decimal( settings.m_opacity ) == 0.5f && config.toggle( settings.m_restart );
		}

		// loading tells listeners about every value that changed.
		bool test_config_load_notifies( ) {
			TempFolder         folder{ "config_notify" };
			Config             config;
			const setting_id_t restart = config.add( toggle_setting( "auto_restart", false ) );
			const setting_id_t timer   = config.add( toggle_setting( "hud_timer", true ) );
			changes_t          changes;
			config.add_listener( &count_change, &changes );

			write_file( folder.file( config_file_name ), "version = 2\nhud_timer = 1\nauto_restart = 1\n" );
			return config.load( folder.path( ) ) && changes.m_calls == 1 && changes.m_last == restart && config.toggle( restart ) && config.toggle( timer );
		}

		// the file format itself: comments, a BOM and CRLF are fine; a later
		// line for a name wins; every structural error is malformed; numbers
		// don't depend on the locale.
		bool test_config_format( ) {
			config_document_t document{ };
			if( parse_config( "\xEF\xBB\xBF# comment\r\n; another\r\nversion = 2\r\n\r\nname = \"a \\\"b\\\" \\\\ \\n\"\r\nnumber = 4\r\nnumber = -3\r\n", document ) !=
			        config_parse_t::parsed ||
			    document.m_version != 2 || document.m_lines.size( ) != 2 || document.m_lines[ 0 ].m_value != "a \"b\" \\ \n" || !document.m_lines[ 0 ].m_quoted ||
			    document.m_lines[ 1 ].m_value != "-3" )
				return false;

			config_document_t round_trip{ };
			if( parse_config( format_config( document ), round_trip ) != config_parse_t::parsed || round_trip.m_lines.size( ) != 2 ||
			    round_trip.m_lines[ 0 ].m_value != document.m_lines[ 0 ].m_value )
				return false;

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

			if( parse_config( "garbage first\nversion = 3\n[future]\n", document ) != config_parse_t::newer )
				return false;

			double value{ };
			return format_config_number( setting_type_t::decimal, 0.1f ) == "0.1" && format_config_number( setting_type_t::decimal, 1.0 ) == "1" &&
			       format_config_number( setting_type_t::integer, -5.0 ) == "-5" && format_config_number( setting_type_t::toggle, 1.0 ) == "1" &&
			       parse_config_number( setting_type_t::decimal, "0.1", value ) && static_cast< float >( value ) == 0.1f &&
			       parse_config_number( setting_type_t::decimal, "1e-7", value ) && !parse_config_number( setting_type_t::decimal, "1,5", value ) &&
			       !parse_config_number( setting_type_t::decimal, "nan", value ) && !parse_config_number( setting_type_t::decimal, "1e999", value ) &&
			       parse_config_number( setting_type_t::integer, "+5", value ) && value == 5.0 && !parse_config_number( setting_type_t::integer, "2147483648", value ) &&
			       !parse_config_number( setting_type_t::integer, "1.5", value ) && parse_config_number( setting_type_t::toggle, "false", value ) && value == 0.0 &&
			       !parse_config_number( setting_type_t::toggle, "2", value ) && config_name_valid( "mod.speedometer-v2_size" ) && !config_name_valid( "" ) &&
			       !config_name_valid( "a b" );
		}

		// a choice setting: stored as its id, read with text( ), refusing ids
		// it doesn't offer. an id it doesn't offer (a removed choice, or one
		// hidden for now) reads as the default and is kept in the file.
		setting_info_t choice_setting( const char* fallback, const setting_choice_t* choices ) {
			setting_info_t info{ "timer_compare", "client", "Timer", "Compare against", "What splits are measured against.", setting_type_t::choice, 0.0, 0.0, 0.0, fallback };
			info.m_choices      = choices;
			info.m_choice_count = choices ? 3 : 0;
			return info;
		}

		bool test_config_choice( ) {
			setting_choice_t choices[]{ { "pb", "Personal best" }, { "sum_of_best", "Sum of best" }, { "none", "Nothing" } };

			// the list must exist and offer the default.
			Config     refuses;
			const bool added = refuses.add( choice_setting( "golds", choices ) ) == invalid_setting && refuses.add( choice_setting( nullptr, choices ) ) == invalid_setting &&
			                   refuses.add( choice_setting( "pb", nullptr ) ) == invalid_setting;

			TempFolder folder{ "config_choice" };
			{
				Config             config;
				const setting_id_t compare = config.add( choice_setting( "pb", choices ) );
				if( !added || !config.load( folder.path( ) ) || std::strcmp( config.text( compare ), "pb" ) != 0 || !config.set_text( compare, "sum_of_best" ) ||
				    config.set_text( compare, "golds" ) || config.set_text( compare, nullptr ) || std::strcmp( config.text( compare ), "sum_of_best" ) != 0 ||
				    config.set_decimal( compare, 1.0f ) || !config.save( ) )
					return false;
			}
			if( read_text( folder.file( config_file_name ) ).find( "timer_compare = \"sum_of_best\"\n" ) == std::string::npos )
				return false;

			// read back; then the owner hides "none" (a null id ends the list).
			Config             config;
			const setting_id_t compare = config.add( choice_setting( "pb", choices ) );
			if( !config.load( folder.path( ) ) || std::strcmp( config.text( compare ), "sum_of_best" ) != 0 || !config.set_text( compare, "none" ) )
				return false;

			choices[ 2 ]      = { };
			const bool hidden = std::strcmp( config.text( compare ), "pb" ) == 0 && !config.set_text( compare, "none" );
			choices[ 2 ]      = { "none", "Nothing" };
			const bool shown  = std::strcmp( config.text( compare ), "none" ) == 0 && config.reset( compare ) && std::strcmp( config.text( compare ), "pb" ) == 0;

			// a stored id the list doesn't have reads as the default and stays.
			write_file( folder.file( config_file_name ), "version = 2\ntimer_compare = \"golds\"\n" );
			const bool removed = config.load( folder.path( ) ) && std::strcmp( config.text( compare ), "pb" ) == 0 && config.save( );
			config.load( folder.path( ) );

			return hidden && shown && removed && read_text( folder.file( config_file_name ) ).find( "timer_compare = \"golds\"\n" ) != std::string::npos;
		}

		// an override is what the getters return, while the saved value keeps
		// taking writes; listeners hear only what changes the value read.
		bool test_config_override( ) {
			TempFolder folder{ "config_override" };
			Config     config;
			if( !config.load( folder.path( ) ) )
				return false;

			const file_settings_t settings = add_file_settings( config );
			changes_t             changes;
			config.add_listener( &count_change, &changes );

			if( !config.set_override( settings.m_timer, 0.0 ) || config.toggle( settings.m_timer ) || config.saved( settings.m_timer ) != 1.0 ||
			    !config.overridden( settings.m_timer ) || changes.m_calls != 1 || changes.m_last != settings.m_timer )
				return false;

			// the same value again, and one equal to the saved value, change nothing.
			if( !config.set_override( settings.m_timer, 0.0 ) || !config.set_override( settings.m_limit, 50.0 ) || changes.m_calls != 1 )
				return false;

			// writes, resets and a load go to the saved value behind it.
			if( !config.set_integer( settings.m_limit, 7 ) || config.integer( settings.m_limit ) != 50 || config.saved( settings.m_limit ) != 7.0 ||
			    !config.reset( settings.m_timer ) || config.toggle( settings.m_timer ) || changes.m_calls != 1 )
				return false;

			write_file( folder.file( config_file_name ), "version = 2\nhud_timer = 1\ndemo_limit = 9\n" );
			if( !config.load( folder.path( ) ) || config.integer( settings.m_limit ) != 50 || config.saved( settings.m_limit ) != 9.0 || changes.m_calls != 1 )
				return false;

			// cleared, the saved value is read again.
			if( !config.clear_override( settings.m_limit ) || config.clear_override( settings.m_limit ) || config.overridden( settings.m_limit ) ||
			    config.integer( settings.m_limit ) != 9 || changes.m_calls != 2 || changes.m_last != settings.m_limit )
				return false;

			return config.set_override( settings.m_opacity, 0.25 ) && config.decimal( settings.m_opacity ) == 0.25f && !config.set_override( settings.m_opacity, 1.5 ) &&
			       !config.set_override( settings.m_timer, 2.0 ) && !config.set_override( settings.m_limit, 1.5 ) && !config.set_override( settings.m_key, 1.0 ) &&
			       !config.set_override( settings.m_url, 0.0 ) && !config.set_override( invalid_setting, 0.0 ) && !config.clear_override( invalid_setting ) &&
			       config.saved( settings.m_url ) == 0.0 && config.saved( invalid_setting ) == 0.0;
		}

		// the file holds the saved value, not the override.
		bool test_config_override_not_saved( ) {
			TempFolder folder{ "config_override_file" };
			{
				Config config;
				if( !config.load( folder.path( ) ) )
					return false;

				const setting_id_t timer = config.add( toggle_setting( "hud_timer", true ) );
				if( !config.set_override( timer, 0.0 ) || !config.save( ) )
					return false;
			}
			return read_text( folder.file( config_file_name ) ).find( "hud_timer = 1\n" ) != std::string::npos;
		}

		constexpr test_t tests[]{
		    { "config_defaults", test_config_defaults },
		    { "config_listeners", test_config_listeners },
		    { "config_files", test_config_files },
		    { "config_old_profiles", test_config_old_profiles },
		    { "config_before_regroup", test_config_before_regroup },
		    { "config_unknown_kept", test_config_unknown_kept },
		    { "config_corrupt", test_config_corrupt },
		    { "config_newer", test_config_newer },
		    { "config_invalid_values", test_config_invalid_values },
		    { "config_load_notifies", test_config_load_notifies },
		    { "config_format", test_config_format },
		    { "config_choice", test_config_choice },
		    { "config_override", test_config_override },
		    { "config_override_not_saved", test_config_override_not_saved },
		};
	}

	test_table_t config_tests( ) noexcept {
		return make_table( tests );
	}
}
