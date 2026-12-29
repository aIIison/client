#pragma once

#include "demo_start.h"
#include "bridge/engine_bridge.h"

// the demo start fix's engine: the bridge's demo player (engine/demo_player.h), its console and its variables.
// connect( ) it to the bridge first.
namespace p2sr::demos {
	class EngineStartFix final : public StartFixEngine {
	public:
		void connect( EngineBridge* engine ) noexcept {
			m_engine = engine;
		}

		bool         ready( ) override;
		std::int32_t playback_tick( ) override;
		bool         skipping( ) override;
		void         block_commands( bool held ) override;
		std::string  alternate_ticks( ) override;
		bool         run( const char* command_line ) override;

	private:
		DemoPlayer* demo_player( ) const noexcept {
			return m_engine ? m_engine->demo_player( ) : nullptr;
		}

		EngineBridge* m_engine{ };
	};
}
