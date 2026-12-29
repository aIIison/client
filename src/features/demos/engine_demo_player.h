#pragma once

#include "component.h"
#include "demo_start.h"
#include "bridge/engine_bridge.h"

// the demo start fix's engine: the bridge's demo player (engine/demo_player.h), its console and its variables.
namespace p2sr::demos {
	class EngineStartFix final : public SelfAdding< EngineStartFix, Component >, public StartFixEngine {
	public:
		EngineStartFix( ) : SelfAdding{ "demo_player", stage_t::demos } {
		}

		bool         ready( ) override;
		std::int32_t playback_tick( ) override;
		bool         skipping( ) override;
		void         block_commands( bool held ) override;
		std::string  alternate_ticks( ) override;
		bool         run( const char* command_line ) override;

	private:
		DemoPlayer* demo_player( ) const noexcept {
			return game( ).demo_player( );
		}
	};
}
