#pragma once

#include "function.h"
#include "game_modules.h"

namespace p2sr::sdk {

	// the engine's server plugins (docs/re/server_plugins.md).
	class CServerPlugin {
	public:
		// loads one from its file.
		static inline Function< bool( CServerPlugin* plugins, const char* file ) > LoadPlugin{
		    engine, "55 8B EC 53 56 57 68 90",
		    on_linux( "57 56 53 83 EC 1C 8B 74 24 2C 68 90 00 00 00 E8 ? ? ? ? C7 80 84 00 00 00 00 00 00 00 89 C3 C7 "
		              "80 8C 00 00 00 00 00 00 00 C6 80 80 00 00 00 00 C6 00 00" ) };

		// LoadPlugins where it reads the "file" of an addons/*.vdf. [1: ] is its call of LoadPlugin with it.
		static constexpr Signature load_plugin_call{
		    engine, "E8 ? ? ? ? 8B 4D FC 50 [1: E8 ? ? ? ?]",
		    on_linux(
		        "6A 00 68 ? ? ? ? 56 E8 ? ? ? ? 83 C4 10 85 C0 74 1F 83 EC 04 68 ? ? ? ? 68 ? ? ? ? 56 E8 ? ? ? ? 5A "
		        "59 50 57 [1: E8 ? ? ? ?]" ) };
	};

}
