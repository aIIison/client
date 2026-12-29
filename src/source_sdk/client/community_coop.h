#pragma once

#include "function.h"
#include "game_modules.h"

#include <cstddef>
#include <cstdint>

// how the stock game takes two players through a coop workshop map (docs/re/coop.md, "Coop workshop maps").
namespace p2sr::sdk {

	class C_CommunityCoopManager {
	public:
		// what Update waits for.
		enum state_t : std::int32_t {
			CCM_IDLE                   = 0,
			CCM_WAITING_FOR_DOWNLOAD   = 1,
			CCM_SENDING_CLIENT_HISTORY = 6,  // the maps this player played, for the host's quick play
		};

		// each frame, also at the menu.
		static inline Function< void( C_CommunityCoopManager* manager, float frame_time ) > Update{
		    client,
		    "55 8B EC 51 56 | 8B F1 E8 ? ? ? ? 8B 80 ? ? ? ? 83 F8 03",
		    "55 89 E5 57 56 | 53 83 EC 1C 8B 5D 08 E8 ? ? ? ? 8B 80 ? ? ? ? 83 E0 FD 83 F8 01",
		};

		std::uint8_t m_unknown[ 52 ];
		std::int32_t m_nState;
	};
	static_assert( offsetof( C_CommunityCoopManager, m_nState ) == 52 );

}
