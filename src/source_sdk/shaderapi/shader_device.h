#pragma once

#include "game_modules.h"
#include "global.h"

struct IDirect3DDevice9;

namespace p2sr::sdk {

	// the Direct3D 9 device that shaderapivk renders with, from its device init (docs/re/renderer.md). the name is
	// ours.
	inline constexpr Global< IDirect3DDevice9* > d3d_device{ shader_api, "1D [? ? ? ?] E8 ? ? ? ? 8B 55 08",
	                                                         "83 EC 08 89 2D [? ? ? ?] 68 E1 0D 74 5E 53 E8" };

	// shaderapivk's CommitSetViewports skips a viewport without a width or a height: [1: ] and [2: ] are its two
	// branches (docs/re/display_adjustments.md).
	inline constexpr Signature viewport_commit_skip{
	    shader_api, "83 7E 08 00 [1: 74 ?] 83 7E 0C 00 [2: 74 ?]",
	    "8B 53 08 85 D2 [1: 74 ?] 8B 43 0C 85 C0 [2: 74 ?] A1 ? ? ? ? 83 EC 08 8B 10 53 50 FF 92 BC 00 00 00" };

}
