#include "custom_actions_commands.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "console.h"
#include "custom_actions/custom_actions.h"

#include <cstdint>
#include <string>

namespace p2sr::custom_actions {
	namespace {
		// anything but hold or toggle is press.
		mode_t action_mode( const std::string& name ) {
			if( name == "hold" )
				return mode_t::hold;

			if( name == "toggle" )
				return mode_t::toggle;

			return mode_t::press;
		}

		// p2sr_test_remap <hold|toggle|press> <key> <+action>: makes a custom action with one "Key
		// does..." step, and prints its number for +p2sr_action (tests/game/key_remap.cfg).
		void test_remap_command( const sdk::CCommand& command ) {
			CustomActions& actions = g_client.get< CustomActions >( );

			// the action.
			const std::string   name = actions.free_name( "Test remap" );
			const std::uint32_t id   = actions.add( name.c_str( ) );

			// its step.
			step_t step{ };

			step.m_kind  = step_kind_t::key_remap;
			step.m_row   = command.Arg( 2 );
			step.m_value = command.Arg( 3 );

			const mode_t mode = action_mode( command.Arg( 1 ) );
			const bool   made = id && actions.set_mode( id, mode ) && actions.add_step( id, step );

			console_print(
			    made ? "[p2sr] test remap: action %u\n" : "[p2sr] test remap: couldn't make the action (%u)\n", id );
		}
	}

	CustomActionsCommands::CustomActionsCommands( ) : SelfAdding{ "custom_actions_commands", stage_t::mods } {
	}

	void CustomActionsCommands::first_frame( ) {
		if( !client( ).test_mode( ) )
			return;

		game( ).add_command(
		    "p2sr_test_remap",
		    "Make a custom action of one Key does step (test mode only): p2sr_test_remap <press|toggle|hold> "
		    "<key> <+action>.",
		    &test_remap_command );
	}
}
