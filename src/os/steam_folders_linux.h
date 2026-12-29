#pragma once

// where Steam is on Linux, for the *_linux.cpp files only.
namespace p2sr::os {
	// below the home folder: the first one that exists has it.
	inline constexpr const char* steam_folders[]{
	    "/.local/share/Steam",
	    "/.steam/steam",
	    "/.steam/root",
	    "/snap/steam/common/.local/share/Steam",
	};

	// below a library's folder: the runtime Portal 2 is made for, "Steam Linux Runtime 1.0 (scout)".
	inline constexpr const char* steam_runtime_tool{ "/steamapps/common/SteamLinuxRuntime" };
}
