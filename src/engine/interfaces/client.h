#pragma once

#include "interface.h"

namespace p2sr::sdk {

	// VClient016 receives entity lifecycle stages on host and remote clients.
	class IBaseClientDLL final : public Interface {
	public:
		static constexpr const char* version{ "VClient016" };
		// Portal 2 has one slot more than the Alien Swarm SDK after Connect and
		// another before FrameStageNotify (docs/re/engine_events.md).
		static constexpr std::size_t shutdown_slot{ 4 };
		static constexpr std::size_t level_init_post_entity_slot{ 6 };
		static constexpr std::size_t level_shutdown_slot{ 7 };
		static constexpr std::size_t hud_update_slot{ 11 };
		static constexpr std::size_t frame_stage_notify_slot{ 35 };

		void** ShutdownSlot( ) noexcept {
			return method_slot( shutdown_slot );
		}

		void** LevelInitPostEntitySlot( ) noexcept {
			return method_slot( level_init_post_entity_slot );
		}

		void** LevelShutdownSlot( ) noexcept {
			return method_slot( level_shutdown_slot );
		}

		Address HudUpdateAddress( ) const noexcept {
			return method( hud_update_slot );
		}

		Address FrameStageNotifyAddress( ) const noexcept {
			return method( frame_stage_notify_slot );
		}

		void** FrameStageNotifySlot( ) noexcept {
			return method_slot( frame_stage_notify_slot );
		}
	};

}
