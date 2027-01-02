#include "custom_actions.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "console.h"
#include "console_commands.h"

#include <cstdint>
#include <cstdlib>
#include <string>

// the console command that a custom action's key is bound to.
namespace p2sr::custom_actions {
	namespace {
		// the player's custom actions by number; the client's console shows their names beside it.
		int complete_actions( const char* line, CompletionLines::lines_t lines ) {
			CompletionLines offered{ line, lines };

			for( const action_t& action : g_client.get< CustomActions >( ).actions( ) )
				offered.offer( std::to_string( action.m_id ) );

			return offered.count( );
		}

		// +p2sr_action <id>: a custom action's key. the engine adds the key's code, and runs the '-' command with
		// the same id when the key goes up.
		void custom_action_command( const sdk::CCommand& command ) {
			const char*       name    = command.Arg( 0 );
			const bool        pressed = name[ 0 ] == '+';
			const std::string bind    = std::string{ press_command } + " " + command.Arg( 1 );
			std::uint32_t     id{ };

			if( !parse_action_bind( bind.c_str( ), id ) ) {
				console_print( "[p2sr] %s: give an action's number: %s <id>\n", name, press_command );
				return;
			}

			const std::int32_t key = std::atoi( command.Arg( 2 ) );

			switch( g_client.get< CustomActions >( ).press( id, pressed, key ) ) {
			case pressed_t::applied:
				console_detail( "[p2sr] custom action %u: set\n", id );
				break;

			case pressed_t::restored:
				console_detail( "[p2sr] custom action %u: put back\n", id );
				break;

			case pressed_t::released:
				console_detail( "[p2sr] custom action %u: let go\n", id );
				break;

			case pressed_t::elsewhere:
				console_detail( "[p2sr] custom action %u: not here (only in...)\n", id );
				break;

			case pressed_t::unknown:
				console_print( "[p2sr] custom action %u: there is no such action\n", id );
				break;

			case pressed_t::nothing:
				break;
			}
		}
	}

	void CustomActions::first_frame( ) {
		game( ).add_command( press_command, "Run a custom action, as its key on Keys & mouse does: +p2sr_action <id>.",
		                     &custom_action_command, &complete_actions );

		game( ).add_command( release_command, "Let go of +p2sr_action: a held action puts its values back.",
		                     &custom_action_command );
	}
}
