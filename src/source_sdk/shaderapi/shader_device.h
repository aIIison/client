#pragma once

#include "game_modules.h"
#include "global.h"

struct IDirect3DDevice9;

namespace p2sr::sdk {

	// the Direct3D 9 device that shaderapivk renders with, from its device init (docs/re/renderer.md). the name is
	// ours.
	inline constexpr Global< IDirect3DDevice9* > d3d_device{
	    shader_api, "53 8B CE E8 ? ? ? ? 68 ? ? ? ? 8B CE 89 1D [? ? ? ?] E8 ? ? ? ? 8B 55 08",
	    on_linux( "83 EC 08 89 2D [? ? ? ?] 68 E1 0D 74 5E 53 E8" ) };

}
