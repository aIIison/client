#pragma once

#include "function.h"
#include "game_modules.h"
#include "on_linux.h"
#include "signature.h"

namespace p2sr::sdk {

	// the panel that holds every stock window (docs/re/frontend.md).
	class CBaseModPanel {
	public:
		// opens the stock pause menu: the last thing Esc does, once the game has paused. on Linux it jumps to its body,
		// which is 1.
		static inline Function< void( CBaseModPanel* panel ) > OnGameUIActivated{
		    client, "55 8B EC 51 83 3D ? ? ? ? 00 | 56 8B F1 74 20 A1 ? ? ? ? 83 78 30 00 74 15 8B 8E A4 04 00 00",
		    on_linux( "83 EC 1C 8B 15 ? ? ? ? | 8B 44 24 20 85 D2 74 0D 8B 15 ? ? ? ? 8B 4A 30 85 C9 75 22 8B 90 5C 04 "
		              "00 00 85 D2 74 08 83 C4 1C C3 8D 74 26 00 83 C4 1C [1: E9 ? ? ? ?]" ) };

		// Linux only: where RunFrame calls that body itself, for a delayed activation, with the panel in eax. 1 is the
		// call. the name is ours.
		static inline constexpr Signature delayed_activation{
		    client, nullptr,
		    on_linux( "8B 3D ? ? ? ? 85 FF 74 0C A1 ? ? ? ? 8B 70 30 85 F6 75 1A 89 D8 [1: E8 ? ? ? ?]" ) };
	};

}
