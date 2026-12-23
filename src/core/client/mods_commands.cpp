#include "mods_part.h"

#include "console.h"
#include "game_part.h"
#include "text.h"

#include <cstdint>
#include <cstring>

// the modpacks' console commands, for development and the game tests (tests/game/modpacks.cfg).
namespace p2sr {

	namespace {
		// anything but 0 switches on.
		bool on_argument( const char* text ) {
			return std::strcmp( text, "0" ) != 0;
		}

		void P2SR_CDECL modpacks_command( const sdk::CCommand& ) {
			g_client.mods( ).m_modpacks.print( &console_print_line, nullptr );
		}

		void P2SR_CDECL modpacks_reload_command( const sdk::CCommand& ) {
			const bool reloading = g_client.mods( ).m_modpacks.reload( );

			console_print( reloading ? "[p2sr] modpacks: reloading\n"
			                         : "[p2sr] modpacks: off; the list is read again only\n" );
		}

		void P2SR_CDECL modpacks_enable_command( const sdk::CCommand& command ) {
			const char* name = command.Arg( 1 );
			const bool  on   = on_argument( command.Arg( 2 ) );

			if( !g_client.mods( ).m_modpacks.set_pack_enabled( name, on ) ) {
				console_print( "[p2sr] modpacks: no modpack %s in the list yet (p2sr_modpacks lists them)\n", name );
				return;
			}

			console_print( "[p2sr] modpacks: %s %s\n", name, on ? "on" : "off" );
		}

		void P2SR_CDECL modpacks_watch_command( const sdk::CCommand& command ) {
			modpacks::Modpacks& modpacks = g_client.mods( ).m_modpacks;

			modpacks.set_watch_enabled( on_argument( command.Arg( 1 ) ) );

			console_print( "[p2sr] modpacks: apply changes on their own %s\n",
			               modpacks.watch_enabled( ) ? "on" : "off" );
		}

		void P2SR_CDECL modpacks_move_command( const sdk::CCommand& command ) {
			const char*  name = command.Arg( 1 );
			std::int32_t places{ };

			const bool has_places = parse_whole( command.Arg( 2 ), places );

			if( !has_places || !g_client.mods( ).m_modpacks.move_pack( name, places ) ) {
				console_print( "[p2sr] modpacks: no modpack %s in the list, or no number of places\n", name );
				return;
			}

			console_print( "[p2sr] modpacks: moved %s\n", name );
		}

		// for the maintainers, who add a modpack the moderators approved.
		void P2SR_CDECL modpacks_manifest_command( const sdk::CCommand& command ) {
			const char* name    = command.Arg( 1 );
			const bool  mounted = g_client.mods( ).m_modpacks.print_manifest( name, &console_print_line, nullptr );

			if( !mounted )
				console_print( "[p2sr] modpacks: %s isn't a mounted modpack (switch it on in Practice mode first)\n",
				               name );
		}

		// the page over whatever shows, for the game test that clicks its switch.
		void P2SR_CDECL modpacks_page_command( const sdk::CCommand& ) {
			if( !g_client.mods( ).m_mods_screen.open( ) )
				console_print( "[p2sr] modpacks: the Mods & modpacks page isn't there\n" );
		}
	}

	// players use the Mods & modpacks page in Settings, which does the same.
	void ModsPart::add_commands( ) {
		EngineBridge& engine = m_client->game( ).m_engine;

		engine.add_command( "p2sr_modpacks", "List the modpacks, their state and what is mounted.", &modpacks_command );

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

		engine.add_command( "p2sr_modpacks_page", "Open the Mods & modpacks page.", &modpacks_page_command );
	}
}
