#pragma once

#include "function.h"
#include "game_modules.h"

// the client's handlers of what the server tells it.
namespace p2sr::sdk {

	struct bf_read;

	// the types of two user messages: their places in the game's RegisterUserMessages, which the server and the client
	// share. the SDK has no constants for them, so the names are ours after the messages'.
	inline constexpr int CloseCaption{ 20 };
	inline constexpr int CloseCaptionDirect{ 21 };
	inline constexpr int AddLocator{ 40 };
	inline constexpr int ScoreboardTempUpdate{ 60 };

	// a challenge mode run ended that had cheats on: it opens the stock dialog about that. the message carries nothing
	// (docs/re/frontend.md, "Challenge mode popups").
	inline Function< Free< void( bf_read* message ) > > MsgFunc_ChallengeModeCheatSession{
	    client,
	    "55 8B EC 83 EC 38 | 56 E8 ? ? ? ? 8B C8",
	    "56 53 83 EC 44 | E8 ? ? ? ? 83 EC 0C 50 E8 ? ? ? ? 83 C4 10 E8",
	};

}
