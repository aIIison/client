#pragma once

#include "game_modules.h"
#include "signature.h"

namespace p2sr::sdk {

	// the engine's server plugins (docs/re/server_plugins.md).
	class CServerPlugin {
	public:
		// LoadPlugins, where it reads the "file" of an addons/*.vdf. 1 is its call of LoadPlugin, which loads that.
		static constexpr Signature load_plugin_call{
		    engine, "E8 ? ? ? ? 8B 4D FC 50 [1: E8 ? ? ? ?]",
		    "6A 00 68 ? ? ? ? 56 E8 ? ? ? ? 83 C4 10 85 C0 74 1F 83 EC 04 68 ? ? ? ? 68 ? ? ? ? 56 E8 ? ? ? ? 5A "
		    "59 50 57 [1: E8 ? ? ? ?]" };
	};

}
