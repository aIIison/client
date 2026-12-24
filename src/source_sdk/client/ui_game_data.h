#pragma once

#include "function.h"
#include "game_modules.h"
#include "signature.h"

namespace p2sr::sdk {

	// what the game's own menus start games through (docs/re/engine_events.md).
	class CUIGameData {
	public:
		// the fade-out screen starts a single-player map: 1 is its call of Get, 2 the one of InitiateSinglePlayerPlay.
		// the name is ours.
		static constexpr Signature start_after_fade{
		    client, "57 50 8D 8E ? ? ? ? E8 ? ? ? ? 50 [1: E8 ? ? ? ?] 8B C8 [2: E8 ? ? ? ?] 5B 5F 5E 8B E5 5D C3",
		    on_linux(
		        "[1: E8 ? ? ? ?] 83 EC 0C 31 FF 89 44 24 18 55 E8 ? ? ? ? 83 C4 10 85 C0 75 ? 83 EC 0C 53 E8 ? ? ? "
		        "? 83 C4 10 56 57 50 FF 74 24 18 [2: E8 ? ? ? ?] 83 C4 10" ) };

		static inline Function< Free< CUIGameData*( ) > > Get{ start_after_fade.mark( 1 ) };

		// a new game, or the one in save. play is "challenge" for a challenge mode run.
		static inline Function< void( CUIGameData* data, const char* map, const char* save, const char* play ) >
		    InitiateSinglePlayerPlay{ start_after_fade.mark( 2 ) };
	};

}
