#include "settings_part.h"

#include "command_arguments.h"
#include "config.h"
#include "console.h"
#include "game_part.h"
#include "run/run_mode.h"
#include "settings/setting_binds.h"
#include "settings/settings_model.h"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

// the settings' console commands: what the rows' binds run, and what the game tests use.
namespace p2sr {

	namespace {
		// the lock of the row the command names; null for a free one.
		const char* lock_of( const char* setting ) {
			const setting_id_t id = g_client.config( ).find( setting );

			return g_client.settings( ).m_feature_settings.section_lock( id );
		}

		// -- what both consoles complete --

		// the name of every setting that is of the first type, or the second.
		int offer_settings( const char* line, CompletionLines::lines_t lines, setting_type_t first,
		                    setting_type_t second ) {
			const Config&   config = g_client.config( );
			CompletionLines offered{ line, lines };

			for( setting_id_t setting = 0; setting < config.count( ); ++setting ) {
				const setting_info_t& info  = *config.info( setting );
				const bool            typed = info.m_type == first || info.m_type == second;

				// what the client keeps for itself has no row.
				if( typed && info.m_store == setting_store_t::settings )
					offered.offer( info.m_name );
			}

			return offered.count( );
		}

		int complete_toggles( const char* line, CompletionLines::lines_t lines ) {
			return offer_settings( line, lines, setting_type_t::toggle, setting_type_t::toggle );
		}

		int complete_numbers( const char* line, CompletionLines::lines_t lines ) {
			return offer_settings( line, lines, setting_type_t::integer, setting_type_t::decimal );
		}

		int complete_features( const char* line, CompletionLines::lines_t lines ) {
			CompletionLines offered{ line, lines };

			for( const feature_info_t& feature : feature_table )
				offered.offer( feature.m_name );

			return offered.count( );
		}

		// the player's custom actions by number; the client's console shows their names beside it.
		int complete_actions( const char* line, CompletionLines::lines_t lines ) {
			CompletionLines offered{ line, lines };

			for( const custom_actions::action_t& action : g_client.settings( ).m_custom_actions.actions( ) )
				offered.offer( std::to_string( action.m_id ) );

			return offered.count( );
		}

		// -- features and options --

		void feature_command( const sdk::CCommand& command ) {
			g_client.feature_command( command.ArgC( ), command.Arg( 1 ), command.Arg( 2 ), &console_print_line,
			                          nullptr );
		}

		// p2sr_options: the game options pages' reads and edits (tests/game/options.cfg).
		void options_command( const sdk::CCommand& command ) {
			const auto arguments = arguments_of< 5 >( command );

			g_client.settings( ).m_game_options.command( command.ArgC( ), arguments.data( ), &console_print_line,
			                                             nullptr );
		}

		// Settings > Audio's menu sound rows run these, as the game's rows run their cvars.
		void menu_sounds_command( const sdk::CCommand& command ) {
			settings::MenuSounds& sounds    = g_client.settings( ).m_menu_sounds;
			const char*           name      = command.Arg( 0 );
			const bool            has_value = command.ArgC( ) >= 2;

			if( has_value && !sounds.set( name, command.Arg( 1 ) ) ) {
				console_print( "[p2sr] usage: %s <0..1>\n", name );
				return;
			}

			// the value it has now.
			float value{ };

			if( sounds.value( name, value ) )
				console_print( "[p2sr] %s = %g\n", name, value );
		}

		// -- what a row's binds run --

		// p2sr_toggle <setting>.
		void setting_toggle_command( const sdk::CCommand& command ) {
			const char* setting = command.Arg( 1 );

			if( const char* lock = lock_of( setting ) ) {
				console_print( "[p2sr] %s: %s: %s\n", settings::toggle_command, setting, lock );
				return;
			}

			if( !g_client.settings( ).m_settings.toggle( setting ) )
				console_print( "[p2sr] %s: %s isn't an on/off row that can change now\n", settings::toggle_command,
				               setting );
		}

		// which of a number's binds runs the command, by its name with or without '+' or '-'.
		settings::bind_kind_t value_bind_kind( const char* name ) {
			const bool holds = name[ 0 ] == '+' || name[ 0 ] == '-';

			if( !holds )
				return settings::bind_kind_t::values;

			if( std::strcmp( name + 1, settings::hold_second_command + 1 ) == 0 )
				return settings::bind_kind_t::hold_second;

			return settings::bind_kind_t::hold_first;
		}

		// <command> <setting> <a> <b>: a number's two values, of a Settings row or a game option. the key
		// toggles between them, or holds one while it is down: the engine runs the '-' command with the
		// same words when it goes up.
		void press_value_command( const sdk::CCommand& command ) {
			const char* name    = command.Arg( 0 );
			const char* setting = command.Arg( 1 );
			const bool  pressed = name[ 0 ] != '-';

			// a locked row: one line at the press, nothing at the release.
			if( const char* lock = lock_of( setting ) ) {
				if( pressed )
					console_print( "[p2sr] %s: %s: %s\n", name, setting, lock );

				return;
			}

			// a row of the client's, else an option of the game's.
			const settings::bind_kind_t kind  = value_bind_kind( name );
			const std::string           words = std::string{ setting } + " " + command.Arg( 2 ) + " " + command.Arg( 3 );
			SettingsPart&               part  = g_client.settings( );
			settings::value_pair_t      pair;

			const bool changed = settings::parse_value_pair( words, pair ) &&
			                     ( part.m_settings.press_value( kind, pair, pressed ) ||
			                       part.m_game_options.press_value( kind, pair, pressed ) );

			if( !changed )
				console_print( "[p2sr] %s: %s isn't a number that can change now\n", name, setting );
		}

		// +p2sr_hold or +p2sr_setting_off <setting> holds a row while its key is down; the engine runs the '-'
		// command with the same setting when the key goes up.
		void hold_setting_command( const sdk::CCommand& command ) {
			settings::FeatureSettings& rows = g_client.settings( ).m_feature_settings;

			const char*        name    = command.Arg( 0 );
			const char*        setting = command.Arg( 1 );
			const setting_id_t id      = g_client.config( ).find( setting );
			const bool         pressed = name[ 0 ] == '+';

			// a release that names no row lets go of every hold, so one typed in the console works.
			if( !pressed && id == invalid_setting ) {
				rows.release_holds( );
				console_print( "[p2sr] %s: every held row let go\n", name );

				return;
			}

			// a locked row: one line at the press. a hold from before the map keeps until the level ends.
			if( const char* lock = rows.section_lock( id ) ) {
				if( pressed )
					console_print( "[p2sr] %s: %s: %s\n", name, setting, lock );

				return;
			}

			// hold it on or off, or let go.
			const bool       on     = std::strcmp( name + 1, settings::hold_off_command + 1 ) != 0;
			settings::hold_t hold   = settings::hold_t::none;
			const char*      answer = "let go";

			if( pressed ) {
				hold   = on ? settings::hold_t::on : settings::hold_t::off;
				answer = on ? "held on" : "held off";
			}

			if( !rows.hold( id, hold ) ) {
				console_print( "[p2sr] %s: %s isn't an on/off row that can be held\n", name, setting );
				return;
			}

			console_print( "[p2sr] %s: %s %s\n", name, setting, answer );
		}

		// +p2sr_action <id>: a custom action's key. the engine adds the key's code, and runs the '-' command with
		// the same id when the key goes up.
		void custom_action_command( const sdk::CCommand& command ) {
			const char*       name    = command.Arg( 0 );
			const bool        pressed = name[ 0 ] == '+';
			const std::string bind    = std::string{ custom_actions::press_command } + " " + command.Arg( 1 );
			std::uint32_t     id{ };

			if( !custom_actions::parse_action_bind( bind.c_str( ), id ) ) {
				console_print( "[p2sr] %s: give an action's number: %s <id>\n", name, custom_actions::press_command );
				return;
			}

			const std::int32_t key = std::atoi( command.Arg( 2 ) );

			switch( g_client.settings( ).m_custom_actions.press( id, pressed, key ) ) {
			case custom_actions::pressed_t::applied:
				console_detail( "[p2sr] custom action %u: set\n", id );
				break;

			case custom_actions::pressed_t::restored:
				console_detail( "[p2sr] custom action %u: put back\n", id );
				break;

			case custom_actions::pressed_t::released:
				console_detail( "[p2sr] custom action %u: let go\n", id );
				break;

			case custom_actions::pressed_t::elsewhere:
				console_detail( "[p2sr] custom action %u: not here (only in...)\n", id );
				break;

			case custom_actions::pressed_t::unknown:
				console_print( "[p2sr] custom action %u: there is no such action\n", id );
				break;

			case custom_actions::pressed_t::nothing:
				break;
			}
		}

		// -- values by place --

		// clear, or add <place> <value>: the row's list with that change.
		void edit_places( const sdk::CCommand& command, std::vector< settings::exception_t >& exceptions ) {
			const std::string action = command.Arg( 2 );

			if( action == "clear" ) {
				exceptions.clear( );
				return;
			}

			if( action != "add" || command.ArgC( ) < 5 )
				return;

			// read it as the settings file has it: "<setting>=<place>:<value>".
			const std::string                           entry = std::string{ command.Arg( 1 ) } + "=" + command.Arg( 3 ) + ":" + command.Arg( 4 );
			const std::vector< settings::row_places_t > added = settings::parse_places( entry.c_str( ) );

			if( !added.empty( ) )
				exceptions.push_back( added.front( ).m_exceptions.front( ) );
		}

		void print_places( const char* name, setting_id_t setting ) {
			const settings::FeatureSettings&           rows   = g_client.settings( ).m_feature_settings;
			const std::vector< settings::exception_t > places = rows.places( setting );
			const setting_info_t&                      info   = *g_client.config( ).info( setting );

			// each place as the row's menu lists it.
			std::string list;
			char        item[ 96 ];

			for( std::size_t index = 0; settings::place_item( places, info, index, item, sizeof( item ) ); ++index ) {
				if( index > 0 )
					list += " | ";

				list += item;
			}

			// the player's own value, and the place that stands in for it here.
			const std::string value = settings::SettingsModel::value_text( info, g_client.config( ).saved( setting ) );
			std::string       here  = "its own value";

			if( const settings::exception_t* holding = rows.holding_here( setting ) )
				here = settings::place_label( holding->m_place ) + ": " +
				       settings::SettingsModel::value_text( info, holding->m_value );

			console_print( "[p2sr] by place: %s is %s, %s; here: %s\n", name, value.c_str( ),
			               list.empty( ) ? "no places" : list.c_str( ), here.c_str( ) );
		}

		// p2sr_by_place <setting> [clear | add <place> <value>]: a row's values by place, as its place
		// editor sets them (tests/game/by_place.ps1, setting_conditions.cfg).
		void by_place_command( const sdk::CCommand& command ) {
			settings::FeatureSettings& rows    = g_client.settings( ).m_feature_settings;
			const char*                name    = command.Arg( 1 );
			const setting_id_t         setting = g_client.config( ).find( name );

			std::vector< settings::exception_t > exceptions = rows.places( setting );
			edit_places( command, exceptions );

			// can the row have places, and does it take these?
			const bool changes = command.ArgC( ) >= 3;

			if( !rows.placeable( setting ) || ( changes && !rows.set_places( setting, exceptions ) ) ) {
				console_print( "[p2sr] by place: %s can't change by place like that\n", name );
				return;
			}

			print_places( name, setting );
		}

		// -- for scripted checks only --

		// p2sr_test_crosshair_lock 0: the Crosshair section stays free in maps, for the tests that change
		// it there.
		void test_crosshair_lock_command( const sdk::CCommand& command ) {
			SettingsPart& settings    = g_client.settings( );
			settings.m_crosshair_lock = std::strcmp( command.Arg( 1 ), "0" ) != 0;

			// free it now; a lock waits for the next map.
			if( !settings.m_crosshair_lock )
				settings.follow_crosshair_lock( );

			console_print( "[p2sr] test: the Crosshair section %s while a map is loaded\n",
			               settings.m_crosshair_lock ? "locks" : "stays free" );
		}

		// anything but hold or toggle is press.
		custom_actions::mode_t action_mode( const std::string& name ) {
			if( name == "hold" )
				return custom_actions::mode_t::hold;

			if( name == "toggle" )
				return custom_actions::mode_t::toggle;

			return custom_actions::mode_t::press;
		}

		// p2sr_test_remap <hold|toggle|press> <key> <+action>: makes a custom action with one "Key
		// does..." step, and prints its number for +p2sr_action (tests/game/key_remap.cfg).
		void test_remap_command( const sdk::CCommand& command ) {
			custom_actions::CustomActions& actions = g_client.settings( ).m_custom_actions;

			// the action.
			const std::string   name = actions.free_name( "Test remap" );
			const std::uint32_t id   = actions.add( name.c_str( ) );

			// its step.
			custom_actions::step_t step{ };

			step.m_kind  = custom_actions::step_kind_t::key_remap;
			step.m_row   = command.Arg( 2 );
			step.m_value = command.Arg( 3 );

			const custom_actions::mode_t mode = action_mode( command.Arg( 1 ) );
			const bool                   made = id && actions.set_mode( id, mode ) && actions.add_step( id, step );

			console_print(
			    made ? "[p2sr] test remap: action %u\n" : "[p2sr] test remap: couldn't make the action (%u)\n", id );
		}
	}

	void SettingsPart::add_commands( ) {
		EngineBridge& engine = m_client->game( ).m_engine;

		// features and options.
		engine.add_command( "p2sr_feature", "List features, or read or set one: p2sr_feature [name] [value].",
		                    &feature_command, &complete_features );

		engine.add_word_command( settings::MenuSounds::enabled_command, "Menu sounds on or off", "0|1",
		                         &menu_sounds_command );

		engine.add_command( settings::MenuSounds::volume_command,
		                    "The menu sounds' volume: p2sr_menu_sounds_volume [0..1].", &menu_sounds_command );

		engine.add_word_command( "p2sr_options", "Check or change the game options pages",
		                         "refresh|check|set|bind|clear|keys|give", &options_command );

		// what a row's binds run.
		engine.add_command( settings::toggle_command,
		                    "Switch a Settings row on or off, as clicking it does: p2sr_toggle <setting>.",
		                    &setting_toggle_command, &complete_toggles );

		engine.add_command( settings::switch_command,
		                    "Switch a number between two values: p2sr_setting_switch <setting> <a> <b>.",
		                    &press_value_command, &complete_numbers );

		engine.add_command(
		    settings::hold_second_command,
		    "Hold a number at its second value while the key is down: +p2sr_setting_second <setting> <a> <b>.",
		    &press_value_command, &complete_numbers );

		engine.add_command( settings::hold_second_release,
		                    "Let go of +p2sr_setting_second: the number goes back to its first value.",
		                    &press_value_command );

		engine.add_command(
		    settings::hold_first_command,
		    "Hold a number at its first value while the key is down: +p2sr_setting_first <setting> <a> <b>.",
		    &press_value_command, &complete_numbers );

		engine.add_command( settings::hold_first_release,
		                    "Let go of +p2sr_setting_first: the number goes back to its second value.",
		                    &press_value_command );

		engine.add_command( settings::hold_on_command,
		                    "Hold a Settings row on while the key is down: +p2sr_hold <setting>.",
		                    &hold_setting_command, &complete_toggles );

		engine.add_command( settings::hold_on_release, "Let go of +p2sr_hold.", &hold_setting_command );

		engine.add_command( settings::hold_off_command,
		                    "Hold a Settings row off while the key is down: +p2sr_setting_off <setting>.",
		                    &hold_setting_command, &complete_toggles );

		engine.add_command( settings::hold_off_release, "Let go of +p2sr_setting_off.", &hold_setting_command );

		// the names from before two of them were shortened (game_options/old_keys.h moves the binds).
		engine.add_old_command( settings::old_toggle_command, "Now p2sr_toggle.", &setting_toggle_command );
		engine.add_old_command( settings::old_hold_on_command, "Now +p2sr_hold.", &hold_setting_command );
		engine.add_old_command( settings::old_hold_on_release, "Now -p2sr_hold.", &hold_setting_command );

		// a custom action's key.
		engine.add_command( custom_actions::press_command,
		                    "Run a custom action, as its key on Keys & mouse does: +p2sr_action <id>.",
		                    &custom_action_command, &complete_actions );

		engine.add_command( custom_actions::release_command,
		                    "Let go of +p2sr_action: a held action puts its values back.", &custom_action_command );

		// a row's values by place.
		engine.add_command(
		    "p2sr_by_place",
		    "Read or change a Settings row's values by place: p2sr_by_place <setting> [clear | add <place> <value>]; a "
		    "place is cm, coop+orange, @sp_a1_intro3 or cm@map1,map2.",
		    &by_place_command );

		// the rest only for a scripted check.
		if( !m_client->test_mode( ) )
			return;

		engine.add_command( "p2sr_test_crosshair_lock",
		                    "Lock the Crosshair section while a map is loaded, or not (test mode only): "
		                    "p2sr_test_crosshair_lock <0|1>.",
		                    &test_crosshair_lock_command );

		engine.add_command(
		    "p2sr_test_remap",
		    "Make a custom action of one Key does step (test mode only): p2sr_test_remap <press|toggle|hold> <key> "
		    "<+action>.",
		    &test_remap_command );
	}
}
