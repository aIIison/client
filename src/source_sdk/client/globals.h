#pragma once

#include "game_modules.h"
#include "global.h"
#include "server/global_vars.h"

// what the client's code keeps in global variables (docs/re/fixes.md).
namespace p2sr::sdk {

	// the client's clock, where the view code reads its framecount before each view.
	inline Global< CGlobalVarsBase* > gpGlobals{
	    client, "55 8B EC 51 A1 [? ? ? ?] 53 56 57 8B F9 8B 48 04 49 89 0D ? ? ? ? 8B 0D ? ? ? ? 8B 11",
	    on_linux( "A1 [? ? ? ?] 83 EC 0C 8B 40 04 83 E8 01 A3 ? ? ? ? A1 ? ? ? ? 8B 10 50 FF 52 38" ) };

	// which kind of view renders now (view_id_t), and the one of a light's depth map.
	inline Global< int > g_CurrentViewID{ client, "8B 40 68 8D 55 0C 52 89 3D [? ? ? ?] FF D0 8B 0D ? ? ? ?",
	                                      on_linux( "0F B6 05 ? ? ? ? C3 8D B4 26 00 00 00 00 90 A1 [? ? ? ?] C3" ) };
	inline constexpr int view_shadow_depth_texture{ 7 };

}
