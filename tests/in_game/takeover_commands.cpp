#include "takeover_commands.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "command_arguments.h"
#include "console.h"
#include "display_format.h"
#include "takeover/takeover.h"

#include <cstdint>

namespace p2sr {
	namespace {
		// p2sr_test_takeover points|<n>: lists what happens in the run, and takes over at the one of that number: 0 when
		// the key is pressed (tests/game/takeover*.ps1).
		void test_takeover_command( const sdk::CCommand& command ) {
			takeover::Takeover& takeover = g_client.get< takeover::Takeover >( );
			std::int32_t        picked{ -1 };
			std::int32_t        index{ };
			parse_whole( command.Arg( 1 ), picked );

			if( picked == 0 )
				takeover.set_point( 0 );

			for( const takeover::run_point_t& point : takeover.timeline( ).m_points ) {
				char time[ 16 ];
				display::format_time( point.m_ticks, time, sizeof( time ) );
				console_print( "[p2sr] takeover: %d %s %s\n", ++index, time, point.m_name );

				if( index == picked )
					takeover.set_point( point.m_ticks );
			}
		}
	}

	TakeoverCommands::TakeoverCommands( ) : SelfAdding{ "takeover_commands", stage_t::mods } {
	}

	void TakeoverCommands::first_frame( ) {
		if( !client( ).test_mode( ) )
			return;

		game( ).add_word_command( "p2sr_test_takeover",
		                          "List the points of the run a takeover plays, or pick one (test mode only).",
		                          "points|<n>", &test_takeover_command );
	}
}
