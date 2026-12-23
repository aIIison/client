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
		const char* value = m_engine ? m_engine->console_variable( "sv_alternateticks" ) : nullptr;

		return value ? value : "";
	}

	bool EngineStartFix::run( const char* command_line ) {
		return m_engine && m_engine->run_command( command_line );
	}
}
