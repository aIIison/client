#pragma once

#include "function.h"
#include "game_modules.h"
#include "interface.h"
#include "linux_build.h"

#include <cstdint>

namespace p2sr::sdk {

	// SIGNONSTATE_FULL in the public SDK's const.h: the client has the full game state and runs.
	inline constexpr int signon_state_full{ 6 };

	// the engine's side of this client's connection (docs/re/coop_spawn.md).
	class CClientState final : public Interface {
	public:
		// how far into it its fields are.
		static constexpr std::int32_t command_ack_offset{ os::linux_build ? 0x49f0 : 0x4a0c };
		static constexpr std::int32_t last_command_ack_offset{ os::linux_build ? 0x49e8 : 0x4a04 };
		static constexpr std::int32_t server_tick_offset{ os::linux_build ? 0xb8 : 0xc4 };

		// the newest of the player's commands that the server has acknowledged.
		std::int32_t& command_ack( ) noexcept {
			return field< std::int32_t >( command_ack_offset );
		}

		// the same as of the snapshot before.
		std::int32_t last_command_ack( ) noexcept {
			return field< std::int32_t >( last_command_ack_offset );
		}

		std::int32_t m_nServerTick( ) noexcept {
			return field< std::int32_t >( server_tick_offset );
		}
	};

	// gives it, as CL_PreprocessEntities calls it. that reads the three fields right after: [1: ] is the offset of
	// command_ack, [2: ] of last_command_ack and [3: ] of m_nServerTick. which register holds the prediction differs
	// between builds.
	inline Function< Free< CClientState*( ) > > GetBaseLocalClient{
	    engine,
	    "[E8 ? ? ? ?] 8D B0 [1: ? ? ? ?] E8 ? ? ? ? 8B 36 2B B0 [2: ? ? ? ?] E8 ? ? ? ? 8B B8 [3: ? ? ? ?] E8 ? ? ? ? "
	    "2B B8 ? ? ? ? 8B ? ? ? ? ? 8B ? 57 E8",
	    on_linux(
	        "[E8 ? ? ? ?] 8B 98 [1: ? ? ? ?] E8 ? ? ? ? 2B 98 [2: ? ? ? ?] E8 ? ? ? ? 8B B0 [3: ? ? ? ?] E8 ? ? ? "
	        "? 8B 3D ? ? ? ? 2B B0 ? ? ? ? 8B 07 8B 68 14" ) };

}
