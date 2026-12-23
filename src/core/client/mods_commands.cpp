#include "mods_part.h"

#include "boards/playback.h"
#include "challenge_mode/cm_finish_screen.h"
#include "challenge_mode/cm_screen.h"
#include "console.h"
#include "console/console.h"
#include "coop/chat.h"
#include "coop/coop_lobby_screen.h"
#include "custom_actions/custom_actions_page.h"
#include "demos/demos_screen.h"
#include "fullgame/fullgame_screen.h"
#include "game_options/game_options_screen.h"
#include "game_part.h"
#include "hud/hud_editor.h"
#include "import/livesplit_import.h"
#include "import/sar_import_screen.h"
#include "loading/boot_screen.h"
#include "loading/loading_screen.h"
#include "menus/menu_screen.h"
#include "menus/pause_screen.h"
#include "practice/practice_screen.h"
#include "run/preflight_screen.h"
#include "settings/about_page.h"
#include "settings/feature_settings.h"
#include "settings/session_panel.h"
#include "settings/settings_model.h"
#include "settings/settings_screen.h"
#include "text.h"
#include "triggers/trigger_tools.h"
#include "triggers/triggers_page.h"
#include "viewsnaps/viewsnaps.h"
#include "viewsnaps/viewsnaps_page.h"
#include "viewsnaps/viewsnaps_panel.h"

#include <cstdint>
#include <cstring>

namespace p2sr {

	namespace {
		void P2SR_CDECL modpacks_reload_command( const sdk::CCommand& ) {
			console_print( g_client.mods( ).m_modpacks.reload( )
			                   ? "[p2sr] modpacks: reloading\n"
			                   : "[p2sr] modpacks: off; the list is read again only\n" );
		}

		void P2SR_CDECL modpacks_enable_command( const sdk::CCommand& command ) {
			const bool on = std::strcmp( command.Arg( 2 ), "0" ) != 0;
			if( g_client.mods( ).m_modpacks.set_pack_enabled( command.Arg( 1 ), on ) )
				console_print( "[p2sr] modpacks: %s %s\n", command.Arg( 1 ), on ? "on" : "off" );
			else
				console_print( "[p2sr] modpacks: no modpack %s in the list yet (p2sr_modpacks lists them)\n",
				               command.Arg( 1 ) );
		}

		void P2SR_CDECL modpacks_watch_command( const sdk::CCommand& command ) {
			g_client.mods( ).m_modpacks.set_watch_enabled( std::strcmp( command.Arg( 1 ), "0" ) != 0 );
			console_print( "[p2sr] modpacks: apply changes on their own %s\n",
			               g_client.mods( ).m_modpacks.watch_enabled( ) ? "on" : "off" );
		}

		void P2SR_CDECL modpacks_move_command( const sdk::CCommand& command ) {
			std::int32_t places{ };
			if( parse_whole( command.Arg( 2 ), places ) &&
			    g_client.mods( ).m_modpacks.move_pack( command.Arg( 1 ), places ) )
				console_print( "[p2sr] modpacks: moved %s\n", command.Arg( 1 ) );
			else
				console_print( "[p2sr] modpacks: no modpack %s in the list, or no number of places\n",
				               command.Arg( 1 ) );
		}

		// a mounted modpack's manifest as an entry of the approved list,
		// for the maintainers adding one the moderators approved.
		void P2SR_CDECL modpacks_manifest_command( const sdk::CCommand& command ) {
			if( !g_client.mods( ).m_modpacks.print_manifest( command.Arg( 1 ), &console_print_line, nullptr ) )
				console_print( "[p2sr] modpacks: %s isn't a mounted modpack (switch it on in Practice mode first)\n",
				               command.Arg( 1 ) );
		}
	}

	void ModsPart::add_commands( ) {
		EngineBridge& engine = m_client->game( ).m_engine;

		// the modpacks' commands, for development and game tests
		// (tests/game/modpacks.cfg); the Modpacks page in Settings does the same.
		engine.add_command(
		    "p2sr_modpacks", "List the modpacks, their state and what is mounted.",
		    []( const sdk::CCommand& ) { g_client.mods( ).m_modpacks.print( &console_print_line, nullptr ); } );

		engine.add_command( "p2sr_modpacks_reload", "Read the modpack folders again and reload what changed.",
		                    &modpacks_reload_command );

		engine.add_command( "p2sr_modpacks_enable", "Switch a modpack on or off: p2sr_modpacks_enable <name> <0|1>.",
		                    &modpacks_enable_command );

		engine.add_command( "p2sr_modpacks_watch", "Apply changes on their own: p2sr_modpacks_watch <0|1>.",
		                    &modpacks_watch_command );

		engine.add_command( "p2sr_modpacks_move",
		                    "Move a modpack up (negative) or down the load order: p2sr_modpacks_move <name> <places>.",
		                    &modpacks_move_command );

		engine.add_command(
		    "p2sr_modpacks_manifest",
		    "Print a mounted modpack's files and hashes as an approved list entry: p2sr_modpacks_manifest <name>.",
		    &modpacks_manifest_command );

		// the Modpacks page over whatever shows, for the game test that clicks
		// its switch through p2sr_ui_probe.
		engine.add_command( "p2sr_modpacks_page", "Open the Modpacks page.", []( const sdk::CCommand& ) {
			if( !g_client.ui( ).open( modpacks::ModpacksPage::screen_id ) )
				console_print( "[p2sr] modpacks: the Modpacks page isn't there\n" );
		} );
	}
}
