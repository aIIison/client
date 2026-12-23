#include "settings_part.h"

#include "boards/boards.h"
#include "boards/playback.h"
#include "challenge_mode/cm_screen.h"
#include "command_arguments.h"
#include "config.h"
#include "console.h"
#include "console/console.h"
#include "coop/remote_view.h"
#include "coop/robot_switch.h"
#include "demos/demo_commands.h"
#include "demos/demos_screen.h"
#include "demos/engine_demo_recorder.h"
#include "game_part.h"
#include "hud/hud.h"
#include "hud/hud_editor.h"
#include "import/sar_import_screen.h"
#include "menus/menu_screen.h"
#include "menus/pause_screen.h"
#include "mod_loader.h"
#include "modpacks/modpacks_page.h"
#include "mods_screen.h"
#include "practice/practice_screen.h"
#include "recorded_partner/test_drive.h"
#include "run/run_mode.h"
#include "run/timer.h"
#include "settings/setting_binds.h"
#include "settings/settings_model.h"
#include "triggers/trigger_tools.h"
#include "triggers/triggers_page.h"
#include "ui_backend.h"
#include "viewsnaps/viewsnaps.h"
#include "viewsnaps/viewsnaps_page.h"
#include "viewsnaps/viewsnaps_panel.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr {

	namespace {
		// Settings > Audio's menu sound rows set these, as the game's
		// rows run their cvars; without a value they print it.
		void P2SR_CDECL menu_sounds_command( const sdk::CCommand& command ) {
			float value{ };
			if( command.ArgC( ) >= 2 && !g_client.settings( ).m_menu_sounds.set( command.Arg( 0 ), command.Arg( 1 ) ) )
				console_print( "[p2sr] usage: %s <0..1>\n", command.Arg( 0 ) );
			else if( g_client.settings( ).m_menu_sounds.value( command.Arg( 0 ), value ) )
				console_print( "[p2sr] %s = %g\n", command.Arg( 0 ), value );
		}

		// p2sr_test_crosshair_lock 0: the Crosshair section stays free in
		// maps, for the crosshair's game tests that change it there.
		void P2SR_CDECL test_crosshair_lock_command( const sdk::CCommand& command ) {
			g_client.settings( ).m_crosshair_lock = std::strcmp( command.Arg( 1 ), "0" ) != 0;
			if( !g_client.settings( ).m_crosshair_lock )
				g_client.settings( ).follow_crosshair_lock( );
			console_print( "[p2sr] test: the Crosshair section %s while a map is loaded\n",
			               g_client.settings( ).m_crosshair_lock ? "locks" : "stays free" );
		}

		// p2sr_test_remap <hold|toggle|press> <key> <+action>: a custom action
		// with one "Key does..." step, for the game tests (tests/game/key_remap.cfg); it prints the action's number for
		// +p2sr_action.
		void P2SR_CDECL test_remap_command( const sdk::CCommand& command ) {
			custom_actions::CustomActions& actions = g_client.settings( ).m_custom_actions;
			const std::uint32_t            id      = actions.add( actions.free_name( "Test remap" ).c_str( ) );
			const std::string              mode    = command.Arg( 1 );
			const bool                     ok =
			    id &&
			    actions.set_mode( id, mode == "hold"     ? custom_actions::mode_t::hold
			                          : mode == "toggle" ? custom_actions::mode_t::toggle
			                                             : custom_actions::mode_t::press ) &&
			    actions.add_step( id, { custom_actions::step_kind_t::key_remap, command.Arg( 2 ), command.Arg( 3 ) } );
			console_print( ok ? "[p2sr] test remap: action %u\n" : "[p2sr] test remap: couldn't make the action (%u)\n",
			               id );
		}

		// a Settings row's binds: what the binds its menu adds run.
		void P2SR_CDECL setting_toggle_command( const sdk::CCommand& command ) {
			const char* lock =
			    g_client.settings( ).m_feature_settings.section_lock( g_client.config( ).find( command.Arg( 1 ) ) );
			if( lock )
				console_print( "[p2sr] %s: %s: %s\n", settings::toggle_command, command.Arg( 1 ), lock );
			else if( !g_client.settings( ).m_settings.toggle( command.Arg( 1 ) ) )
				console_print( "[p2sr] %s: %s isn't an on/off row that can change now\n", settings::toggle_command,
				               command.Arg( 1 ) );
		}

		// a number's two values: a Settings row, or a game option.
		// the key toggles between them, or holds one while it is down;
		// the engine runs the '-' command with the same words, and the key's
		// code after them, when the key goes up.
		void P2SR_CDECL press_value_command( const sdk::CCommand& command ) {
			const char* const name    = command.Arg( 0 );
			const bool        pressed = name[ 0 ] != '-';
			const bool        second  = std::strcmp( name + ( name[ 0 ] == '+' || name[ 0 ] == '-' ? 1 : 0 ),
			                                         settings::hold_second_command + 1 ) == 0;
			const auto        kind    = name[ 0 ] != '+' && name[ 0 ] != '-' ? settings::bind_kind_t::values
			                            : second                             ? settings::bind_kind_t::hold_second
			                                                                 : settings::bind_kind_t::hold_first;
			// a locked row: one line at the press, nothing at the release.
			if( const char* lock = g_client.settings( ).m_feature_settings.section_lock(
			        g_client.config( ).find( command.Arg( 1 ) ) ) ) {
				if( pressed )
					console_print( "[p2sr] %s: %s: %s\n", name, command.Arg( 1 ), lock );
				return;
			}
			settings::value_pair_t pair;
			if( !settings::parse_value_pair(
			        std::string{ command.Arg( 1 ) } + " " + command.Arg( 2 ) + " " + command.Arg( 3 ), pair ) ||
			    ( !g_client.settings( ).m_settings.press_value( kind, pair, pressed ) &&
			      !g_client.settings( ).m_game_options.press_value( kind, pair, pressed ) ) )
				console_print( "[p2sr] %s: %s isn't a number that can change now\n", name, command.Arg( 1 ) );
		}

		// +p2sr_setting_on/off holds a row while its key is down; the engine
		// runs the '-' command with the same setting when the key goes up. a
		// release that names no row lets go of every hold, so a release typed
		// in the console still ends one.
		void P2SR_CDECL hold_setting_command( const sdk::CCommand& command ) {
			const char* name    = command.Arg( 0 );
			const bool  pressed = name[ 0 ] == '+';

			const bool         holds_on = std::strcmp( name + 1, settings::hold_on_command + 1 ) == 0;
			const auto         kind     = holds_on ? settings::hold_t::on : settings::hold_t::off;
			const setting_id_t setting  = g_client.config( ).find( command.Arg( 1 ) );
			if( !pressed && setting == invalid_setting ) {
				g_client.settings( ).m_feature_settings.release_holds( );
				console_print( "[p2sr] %s: every held row let go\n", name );
			} else if( const char* lock = g_client.settings( ).m_feature_settings.section_lock( setting ) ) {
				// a locked row: one line at the press; a hold from
				// before the map keeps until the level ends.
				if( pressed )
					console_print( "[p2sr] %s: %s: %s\n", name, command.Arg( 1 ), lock );
			} else if(
			    !g_client.settings( ).m_feature_settings.hold( setting, pressed ? kind : settings::hold_t::none ) )
				console_print( "[p2sr] %s: %s isn't an on/off row that can be held\n", name, command.Arg( 1 ) );
			else
				console_print( "[p2sr] %s: %s %s\n", name, command.Arg( 1 ),
				               pressed ? ( kind == settings::hold_t::on ? "held on" : "held off" ) : "let go" );
		}

		// a custom action's key; the engine runs the '-' command with
		// the same id, and the key's code after it, when the key goes up.
		void P2SR_CDECL custom_action_command( const sdk::CCommand& command ) {
			const char* const name    = command.Arg( 0 );
			const bool        pressed = name[ 0 ] == '+';
			std::uint32_t     id{ };
			const std::string bind = std::string{ custom_actions::press_command } + " " + command.Arg( 1 );
			if( !custom_actions::parse_action_bind( bind.c_str( ), id ) ) {
				console_print( "[p2sr] %s: give an action's number: %s <id>\n", name, custom_actions::press_command );
				return;
			}
			switch( g_client.settings( ).m_custom_actions.press( id, pressed ) ) {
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

		// p2sr_by_place: a row's values by place, as its place editor sets
		// them, for game tests (tests/game/by_place.ps1,
		// setting_conditions.cfg); players use the row's menu.
		void P2SR_CDECL by_place_command( const sdk::CCommand& command ) {
			settings::FeatureSettings&           rows       = g_client.settings( ).m_feature_settings;
			const setting_id_t                   setting    = g_client.config( ).find( command.Arg( 1 ) );
			std::vector< settings::exception_t > exceptions = rows.places( setting );
			if( std::strcmp( command.Arg( 2 ), "clear" ) == 0 )
				exceptions.clear( );
			else if( std::strcmp( command.Arg( 2 ), "add" ) == 0 && command.ArgC( ) >= 5 ) {
				const std::string entry = std::string{ command.Arg( 1 ) } + "=" + command.Arg( 3 ) + ":" +
				                          command.Arg( 4 );
				const std::vector< settings::row_places_t > added = settings::parse_places( entry.c_str( ) );
				if( !added.empty( ) )
					exceptions.push_back( added.front( ).m_exceptions.front( ) );
			}
			if( !rows.placeable( setting ) || ( command.ArgC( ) >= 3 && !rows.set_places( setting, exceptions ) ) ) {
				console_print( "[p2sr] by place: %s can't change by place like that\n", command.Arg( 1 ) );
				return;
			}
			const setting_info_t& info = *g_client.config( ).info( setting );
			std::string           list;
			char                  item[ 96 ];
			for( std::size_t index = 0;
			     settings::place_item( rows.places( setting ), info, index, item, sizeof( item ) ); ++index )
				list += std::string{ index ? " | " : "" } + item;
			const settings::exception_t* here = rows.holding_here( setting );
			console_print( "[p2sr] by place: %s is %s, %s; here: %s\n", command.Arg( 1 ),
			               settings::SettingsModel::value_text( info, g_client.config( ).saved( setting ) ).c_str( ),
			               list.empty( ) ? "no places" : list.c_str( ),
			               here ? ( settings::place_label( here->m_place ) + ": " +
			                        settings::SettingsModel::value_text( info, here->m_value ) )
			                          .c_str( )
			                    : "its own value" );
		}
	}

	void SettingsPart::add_commands( ) {
		EngineBridge& engine = m_client->game( ).m_engine;

		engine.add_command( "p2sr_feature", "List features, or read or set one: p2sr_feature [name] [value].",
		                    []( const sdk::CCommand& command ) {
			                    g_client.feature_command( command.ArgC( ), command.Arg( 1 ), command.Arg( 2 ),
			                                              &console_print_line, nullptr );
		                    } );

		engine.add_command( settings::MenuSounds::enabled_command, "Menu sounds on or off: p2sr_menu_sounds [0|1].",
		                    &menu_sounds_command );

		engine.add_command( settings::MenuSounds::volume_command,
		                    "The menu sounds' volume: p2sr_menu_sounds_volume [0..1].", &menu_sounds_command );

		// p2sr_options: the game options pages' reads and edits, for the
		// game test (tests/game/options.cfg).
		engine.add_command(
		    "p2sr_options", "Check or change the game options pages: p2sr_options refresh|check|set|bind|clear|keys.",
		    []( const sdk::CCommand& command ) {
			    g_client.settings( ).m_game_options.command( command.ArgC( ), arguments_of< 4 >( command ).data( ),
			                                                 &console_print_line, nullptr );
		    } );

		engine.add_command( settings::toggle_command,
		                    "Switch a Settings row on or off, as clicking it does: p2sr_setting_toggle <setting>.",
		                    &setting_toggle_command );

		engine.add_command( settings::switch_command,
		                    "Switch a number between two values: p2sr_setting_switch <setting> <a> <b>.",
		                    &press_value_command );

		engine.add_command(
		    settings::hold_second_command,
		    "Hold a number at its second value while the key is down: +p2sr_setting_second <setting> <a> <b>.",
		    &press_value_command );

		engine.add_command( settings::hold_second_release,
		                    "Let go of +p2sr_setting_second: the number goes back to its first value.",
		                    &press_value_command );

		engine.add_command(
		    settings::hold_first_command,
		    "Hold a number at its first value while the key is down: +p2sr_setting_first <setting> <a> <b>.",
		    &press_value_command );

		engine.add_command( settings::hold_first_release,
		                    "Let go of +p2sr_setting_first: the number goes back to its second value.",
		                    &press_value_command );

		engine.add_command( settings::hold_on_command,
		                    "Hold a Settings row on while the key is down: +p2sr_setting_on <setting>.",
		                    &hold_setting_command );

		engine.add_command( settings::hold_on_release, "Let go of +p2sr_setting_on.", &hold_setting_command );

		engine.add_command( settings::hold_off_command,
		                    "Hold a Settings row off while the key is down: +p2sr_setting_off <setting>.",
		                    &hold_setting_command );

		engine.add_command( settings::hold_off_release, "Let go of +p2sr_setting_off.", &hold_setting_command );

		engine.add_command( custom_actions::press_command,
		                    "Run a custom action, as its key on Controls does: +p2sr_action <id>.",
		                    &custom_action_command );

		engine.add_command( custom_actions::release_command,
		                    "Let go of +p2sr_action: a held action puts its values back.", &custom_action_command );

		engine.add_command(
		    "p2sr_by_place",
		    "Read or change a Settings row's values by place: p2sr_by_place <setting> [clear | add <place> <value>]; a "
		    "place is cm, coop+orange, @sp_a1_intro3 or cm@map1,map2.",
		    &by_place_command );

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
