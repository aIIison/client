#pragma once

#include "function.h"
#include "game_modules.h"
#include "global.h"
#include "virtual.h"

// how the client turns the view with the mouse (docs/re/angle_decay.md).
namespace p2sr::sdk {

	class CInput {
	public:
		union {
			// turns angles, the view's, by the mouse's counts.
			Virtual< void( int slot, float* angles, void* command, float mouse_x, float mouse_y ), 56 > ApplyMouse;
		};
	};
	static_assert( sizeof( CInput ) == 1, "nothing may stand before a Virtual" );

	// Portal 2's own.
	class C_Paint_Input : public CInput {
	public:
		// 1 is its call of C_BasePlayer::GetLocalPlayer, 2 the one of C_Portal_Player::GetPortalPlayerLocalData.
		static inline Function< void( C_Paint_Input* input, int slot, float* angles, void* command, float mouse_x,
		                              float mouse_y ) >
		    ApplyMouse{
		        client,
		        "55 8B EC 81 EC 98 00 00 00 | 56 6A FF 89 4D FC [1: E8 ? ? ? ?] 8B F0 83 C4 04 85 F6 0F 84 ? ? ? ? 53 "
		        "8B CE [2: E8 ? ? ? ?] F3 0F 7E 80 C4 00 00 00 66 0F D6 45 E4",
		        on_linux( "55 57 56 53 81 EC B8 00 00 00 | 8B B4 24 D4 00 00 00 8B AC 24 D8 00 00 00 6A FF [1: E8 ? ? "
		                  "? ?] 83 C4 10 85 C0 0F 84 ? ? ? ? 83 EC 0C 89 C3 50 [2: E8 ? ? ? ?] 8B 90 C4 00 00 00" ) };
	};

	// the client's one input object, from three functions of CHLClient that pass on to it.
	inline Global< CInput* > input{ client,
	                                "8B 0D [? ? ? ?] 8B 01 8B 50 68 FF E2 CC CC CC 8B 0D ? ? ? ? 8B 01 8B 50 6C FF E2 "
	                                "CC CC CC 8B 0D ? ? ? ? 8B 01 8B 50 70 FF E2",
	                                on_linux( "A1 [? ? ? ?] 8B 10 89 44 24 04 FF 62 68 66 90 A1 ? ? ? ? 8B 10 89 44 24 "
	                                          "04 FF 62 6C 66 90 A1 ? ? ? ? 8B 10 89 44 24 04 FF 62 70" ) };

}
