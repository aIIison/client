#pragma once

#include "demo_start.h"
#include "bridge/engine_bridge.h"

namespace p2sr::demos {
	// the demo start fix's engine: the bridge's demo player (#545,
	// engine/demo_player.h), its console and its variables.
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
		EngineBridge* m_engine{ };
	};
}
