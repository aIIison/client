#pragma once

#include "linux_build.h"

namespace p2sr::savestates {

	// the game's modules, with a space around each name: a savestate copies their writable sections, and their
	// calls are the game's (docs/re/savestates.md).
	inline constexpr const char* saved_modules_on_windows{
	    " engine.dll client.dll server.dll matchmaking.dll vstdlib.dll materialsystem.dll "
	    "shaderapivk.dll datacache.dll studiorender.dll stdshader_dx9.dll vphysics.dll "
	    "vscript.dll vgui2.dll vguimatsurface.dll inputsystem.dll soundsystem.dll "
	    "soundemittersystem.dll scenefilecache.dll filesystem_stdio.dll localize.dll mdllib.dll "
	    "vaudio_miles.dll vaudio_speex.dll valve_avi.dll launcher.dll " };

	inline constexpr const char* saved_modules_on_linux{
	    " engine.so client.so server.so matchmaking.so libvstdlib.so materialsystem.so "
	    "shaderapivk.so datacache.so studiorender.so stdshader_dx9.so vphysics.so vscript.so "
	    "vgui2.so vguimatsurface.so inputsystem.so soundemittersystem.so scenefilecache.so "
	    "filesystem_stdio.so localize.so vaudio_miles.so vaudio_speex.so valve_avi.so launcher.so " };

	inline constexpr const char* saved_modules{ os::linux_build ? saved_modules_on_linux : saved_modules_on_windows };

}
