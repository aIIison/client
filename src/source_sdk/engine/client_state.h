#pragma once

#include "function.h"
#include "game_modules.h"
#include "linux_build.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	// how far a client's sign-on is (the Alien Swarm SDK's protocol.h): a level's starts, and the client has the
	// full game state and runs.
	inline constexpr int SIGNONSTATE_NEW{ 3 };
	inline constexpr int SIGNONSTATE_FULL{ 6 };

	// the engine's side of this client's connection (docs/re/coop_spawn.md).
	struct CClientState {
		std::uint8_t m_unknown_0000[ os::linux_build ? 0xb8 : 0xc4 ];
		std::int32_t m_nServerTick;
		std::uint8_t m_unknown_00bc[ os::linux_build ? 0x492c : 0x493c ];

		// the newest of the player's commands that the server has acknowledged, as of the snapshot before and now.
		std::int32_t last_command_ack;
		std::uint8_t m_unknown_49ec[ 4 ];
		std::int32_t command_ack;
	};

	static_assert( offsetof( CClientState, m_nServerTick ) == ( os::linux_build ? 0xb8 : 0xc4 ),
	               "CClientState ABI changed" );
	static_assert( offsetof( CClientState, last_command_ack ) == ( os::linux_build ? 0x49e8 : 0x4a04 ),
	               "CClientState ABI changed" );
	static_assert( offsetof( CClientState, command_ack ) == ( os::linux_build ? 0x49f0 : 0x4a0c ),
	               "CClientState ABI changed" );

	// gives it, as CL_PreprocessEntities calls it. that reads the three fields right after: [1: ] is the offset of
	// command_ack, [2: ] of last_command_ack and [3: ] of m_nServerTick. which register holds the prediction differs
	// between builds.
	inline Function< Free< CClientState*( ) > > GetBaseLocalClient{
	    engine,
	    "[E8 ? ? ? ?] 8D B0 [1: ? ? ? ?] E8 ? ? ? ? 8B 36 2B B0 [2: ? ? ? ?] E8 ? ? ? ? 8B B8 [3: ? ? ? ?]",
	    "[E8 ? ? ? ?] 8B 98 [1: ? ? ? ?] E8 ? ? ? ? 2B 98 [2: ? ? ? ?] E8 ? ? ? ? 8B B0 [3: ? ? ? ?] E8 ? ? ? ? 8B",
	};

}
