#include "engine_demo_player.h"

// drives the engine's demo player for the demo start fix.
namespace p2sr::demos {
	bool EngineStartFix::ready( ) {
		return demo_player( ) != nullptr;
	}

	std::int32_t EngineStartFix::playback_tick( ) {
		DemoPlayer* player = demo_player( );

		return player ? player->playback_tick( ) : 0;
	}

	bool EngineStartFix::skipping( ) {
		DemoPlayer* player = demo_player( );

		return player && player->skipping( );
	}

	void EngineStartFix::block_commands( bool held ) {
		if( DemoPlayer* player = demo_player( ) )
			player->set_commands_blocked( held );
	}

	std::string EngineStartFix::alternate_ticks( ) {
		const char* value = game( ).console_variable( "sv_alternateticks" );

		return value ? value : "";
	}

	bool EngineStartFix::run( const char* command_line ) {
		return game( ).run_command( command_line );
	}
}
