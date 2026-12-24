#pragma once

#include "function.h"
#include "game_modules.h"

namespace p2sr::sdk {

	// the engine's server plugins (docs/re/server_plugins.md).
	class CServerPlugin {
	public:
		// loads one from its file.
		static inline Function< bool( CServerPlugin* plugins, const char* file ) > LoadPlugin{
		    engine,
		    "55 8B EC 53 56 57 68 90 00 00 00 8B F1 E8 ? ? ? ? 33 FF 83 C4 04 3B C7 74 1A 89 B8 84 00 00 00 89 B8 8C "
		    "00 00 00 C6 80 80 00 00 00 00 C6 00",
		    on_linux( "57 56 53 83 EC 1C 8B 74 24 2C 68 90 00 00 00 E8 ? ? ? ? C7 80 84 00 00 00 00 00 00 00 89 C3 C7 "
		              "80 8C 00 00 00 00 00 00 00 C6 80 80 00 00 00 00 C6 00 00" ) };
	};

}
