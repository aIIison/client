#pragma once

#include "function.h"
#include "game_modules.h"

#include <cstdint>

// the client's split screen (docs/re/splitscreen.md).
namespace p2sr::sdk {

	class C_BasePlayer;

	// lays out the screen of so many players. 1 is where it keeps the whole screen's rect, which comes right after the
	// rects of the two slots.
	inline Function< Free< void*( int count, int x, int y, int width, int height ) > >
	    ComputeSplitscreenRendererViewports{
	        client,
	        "55 8B EC 83 EC 14 | 8B 45 0C 8B 4D 10 53 8B 5D 18 56 A3 [1: ? ? ? ?] 33 C0 57 8B 7D 14 33 F6 89 0D ? ? ? "
	        "? 89 3D ? ? ? ? 89 1D",
	        on_linux( "55 31 D2 89 E5 | 57 56 8D 7D D4 31 F6 53 31 DB 83 EC 3C 8B 45 0C C7 45 D4 00 00 00 00 C7 45 D8 "
	                  "00 00 00 00 C7 45 DC 00 00 00 00 C7 45 E0 00 00 00 00 A3 [1: ? ? ? ?] 8B 45 10" ) };

	// the player whose view a slot shows. 1 is the mask of the slots with a local player, 2 the table of the others'
	// remote players (docs/re/fixes.md).
	inline Function< Free< C_BasePlayer*( int slot ) > > GetSplitScreenViewPlayer{
	    client,
	    "55 8B EC 8B 45 08 8B C8 83 E1 1F BA 01 00 00 00 D3 E2 8B C8 C1 F9 05 85 14 8D [1: ? ? ? ?] 74 0B 50 E8 ? ? ? "
	    "? 83 C4 04 5D C3 8B 04 85 [2: ? ? ? ?] 5D C3",
	    on_linux(
	        "8B 4C 24 04 B8 01 00 00 00 89 CA D3 E0 C1 FA 05 23 04 95 [1: ? ? ? ?] 75 0F 8B 04 8D [2: ? ? ? ?] C3" ) };

	// the client's update of its layout when a local player comes or goes, and when a remote one goes. both write the
	// fields of view (docs/re/fov.md). GCC has them as one function.
	inline Function< Free< void( ) > > VGui_OnSplitScreenStateChanged{
	    client,
	    "55 8B EC 83 EC 2C 53 56 57 33 FF 8D 45 D4 50 89 7D D4 89 7D D8 89 7D DC 89 7D E0 89 7D E4 E8 ? ? ? ? 8B 0D ? "
	    "? ? ? 89 3D",
	    on_linux( "55 89 E5 57 56 8D 75 D4 53 83 EC 58 C7 45 D4 00 00 00 00 56 C7 45 D8 00 00 00 00 C7 45 DC 00 00 00 "
	              "00 C7 45 E0 00 00 00 00 C7 45 E4 00 00 00 00 E8 ? ? ? ? A1" ) };
	inline Function< Free< void( int slot ) > > RemoveRemoteSplitScreenViewPlayer{
	    client, "55 8B EC 8B 4D 08 83 EC 2C 57 33 FF 33 C0 8B FF 39 0C 85 ? ? ? ? 74 0B 40 83 F8 02 75 F1",
	    on_linux( nullptr ) };

}
