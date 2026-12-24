#pragma once

#include "function.h"
#include "game_modules.h"
#include "global.h"
#include "virtual.h"

#include <cstdint>

// what the client does with the player's input: turning the view with the mouse (docs/re/angle_decay.md), and the
// buttons it holds.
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
		        "8B CE [2: E8 ? ? ? ?] F3 0F 7E 80 C4 00 00 00",
		        on_linux( "55 57 56 53 81 EC B8 00 00 00 | 8B B4 24 D4 00 00 00 8B AC 24 D8 00 00 00 6A FF [1: E8 ? ? "
		                  "? ?] 83 C4 10 85 C0 0F 84 ? ? ? ? 83 EC 0C 89 C3 50 [2: E8 ? ? ? ?] 8B 90 C4 00 00 00" ) };

		// the pitch's arc cosine in ApplyMouse: fld; call _CIacos (1); fmul 57.29578. the
		// Linux game computes it in float itself.
		static constexpr Signature apply_mouse_acos{ client, "0C D9 45 0C [1: E8 ? ? ? ?]", on_linux( nullptr ) };
	};

	// a button of the client's, such as +forward's: for each split screen slot the two keys that hold it down, and its
	// state (docs/re/savestates.md, "Held keys").
	struct kbutton_t {
		struct split_t {
			std::int32_t down[ 2 ];
			std::int32_t state;
		};

		split_t m_split[ 2 ];
	};

	static_assert( sizeof( kbutton_t ) == 24, "kbutton_t ABI changed" );

	// the client's one input object, from three functions of CHLClient that pass on to it.
	inline Global< CInput* > input{ client, "[? ? ? ?] 8B 01 8B 50 68 FF E2",
	                                on_linux( "A1 [? ? ? ?] 8B 10 89 44 24 04 FF 62 68 66 90 A1 ? ? ? ? 8B 10 89 44 24 "
	                                          "04 FF 62 6C 66 90 A1 ? ? ? ? 8B 10 89 44 24 04 FF 62 70" ) };

	// the client's two calls of the input system's GetRawMouseAccumulators that drop what they read, up to their
	// return: the game takes the mouse, and clears it while it leaves a level. a call returns to [1: ].
	inline constexpr Signature mouse_taken{ client, "F8 50 FF D2 [1: 5E 5F 8B E5 5D C3]", on_linux( nullptr ) };

	inline constexpr Signature mouse_cleared{ client, "F8 52 FF D0 [1: 5E 5F 8B E5 5D C3]", on_linux( nullptr ) };

}
