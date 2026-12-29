#pragma once

#include "function.h"
#include "game_modules.h"

#include <cstddef>

// the client's split screen (docs/re/splitscreen.md).
namespace p2sr::sdk {

	class C_BasePlayer;

	// lays out the screen of so many players. 1 is where it keeps the whole screen's rect, which comes right after the
	// rects of the two slots.
	inline Function< void*( int count, int x, int y, int width, int height ) > ComputeSplitscreenRendererViewports{
	    client,
	    "55 8B EC 83 EC 14 | 8B 45 0C 8B 4D 10 53 8B 5D 18 56 A3 [1: ? ? ? ?]",
	    "55 31 D2 89 E5 | 57 56 8D 7D D4 31 F6 53 31 DB 83 EC 3C 8B 45 0C C7 45 D4 00 00 00 00 C7 45 D8 00 00 00 00 C7 45 DC 00 00 00 00 C7 45 E0 00 00 00 00 A3 [1: ? ? ? ?]",
	};

	// the player whose view a slot shows. 1 is the mask of the slots with a local player, 2 the table of the others'
	// remote players (docs/re/fixes.md).
	inline Function< C_BasePlayer*( int slot ) > GetSplitScreenViewPlayer{
	    client,
	    "55 8B EC 8B 45 08 8B C8 83 E1 1F BA 01 00 00 00 D3 E2 8B C8 C1 F9 05 85 14 8D [1: ? ? ? ?] 74 0B 50 E8 ? ? ? ? 83 C4 04 5D C3 8B 04 85 [2: ? ? ? ?]",
	    "8B 4C 24 04 B8 01 00 00 00 89 CA D3 E0 C1 FA 05 23 04 95 [1: ? ? ? ?] 75 0F 8B 04 8D [2: ? ? ? ?]",
	};

	// the client's update of its layout when a local player comes or goes, and when a remote one goes. both write the
	// fields of view (docs/re/fov.md). GCC has them as one function.
	inline Function< void( ) > VGui_OnSplitScreenStateChanged{
	    client,
	    "55 8B EC 83 EC 2C 53 56 57 33",
	    "55 89 E5 57 56 8D 75 D4 53 83 EC 58",
	};

	inline Function< void( int slot ) > RemoveRemoteSplitScreenViewPlayer{
	    client,
	    "55 8B EC 8B 4D 08 83 EC 2C",
	    nullptr,
	};

	// one of those writes, a ConVarRef's SetValue. its code fits in every copy of the update and in other functions, so
	// it is no Signature: it is only looked for from the start of a copy (docs/re/fov.md).
	struct cvar_write_t {
		const char* m_name;

		// where each copy of the update builds a ConVarRef for the cvar, on first use: 1 is the cvar's name, 2 the ref.
		// other cvars' refs match too, so the name has to be right.
		const char* m_cvar_ref;

		// the SetValue( float ) through that ref: 1 is the ref, 2 the call.
		const char* m_write;

		// how far into each copy all of it is.
		std::size_t m_search_length;
	};

	// Windows. the two copies test for the second ref's first use in different ways, so only the end they share is
	// matched, which is there for every cvar.
	inline constexpr cvar_write_t windows_fov_write{
	    "cl_fov", "F6 05 ? ? ? ? 01 75 16 83 0D ? ? ? ? 01 68 [1: ? ? ? ?] B9 [2: ? ? ? ?] E8",
	    "8B 0D [1: ? ? ? ?] 8B 11 F3 0F 10 45 F8 8B 42 08 83 C4 14 F3 0F 11 04 24 [2: FF D0]", 0x400 };
	inline constexpr cvar_write_t windows_viewmodel_fov_write{
	    "cl_viewmodelfov", "68 [1: ? ? ? ?] B9 [2: ? ? ? ?] E8",
	    "8B 0D [1: ? ? ? ?] 8B 11 F3 0F 10 45 F4 8B 42 08 51 F3 0F 11 04 24 [2: FF D0]", 0x400 };

	// Linux.
	inline constexpr const char*  linux_cvar_ref{ "83 EC 08 68 [1: ? ? ? ?] 68 [2: ? ? ? ?] E8" };
	inline constexpr cvar_write_t linux_fov_write{
	    "cl_fov", linux_cvar_ref,
	    "A1 [1: ? ? ? ?] 83 C4 18 8B 10 FF 75 BC 50 [2: FF 52 04]", 0x500 };
	inline constexpr cvar_write_t linux_viewmodel_fov_write{
	    "cl_viewmodelfov", linux_cvar_ref,
	    "A1 [1: ? ? ? ?] 59 5B 8B 10 FF 75 C0 50 [2: FF 52 04]", 0x500 };

}
