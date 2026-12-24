#pragma once

#include "function.h"
#include "game_modules.h"
#include "signature.h"

namespace p2sr::sdk {

	// the panel that holds every stock window (docs/re/frontend.md).
	class CBaseModPanel {
	public:
		// opens the stock pause menu: the last thing Esc does, once the game has paused.
		static inline Function< void( CBaseModPanel* panel ) > OnGameUIActivated{
		    client,
		    "55 8B EC 51 83 3D ? ? ? ? 00 | 56 8B F1 74",
		    "83 EC 1C 8B 15 ? ? ? ? | 8B 44 24 20 85",
		};

		// Linux only: where RunFrame calls that function's body itself, for a delayed activation, with the panel in
		// eax. 1 is the call. the name is ours.
		static inline constexpr Signature delayed_activation{
		    client,
		    nullptr,
		    "85 F6 75 1A 89 D8 [1: E8 ? ? ? ?]",
		};
	};

}
