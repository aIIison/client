#pragma once

#include "module.h"
#include "sdk.h"

namespace p2sr::frontend {

	// the engine's IEngineVGui.
	inline constexpr const char* engine_vgui_interface{ "VEngineVGui001" };

	// one of the game's interfaces by module file name and version, through
	// the module's CreateInterface; null while the module isn't loaded or
	// doesn't have it. frontend/ talks to vgui and the engine's vgui
	// interfaces this way, without a typed wrapper.
	inline void* create_interface( const char* module_name, const char* version ) noexcept {
		if( !module_name || !version )
			return nullptr;

		const Module module{ module_name };
		const auto   factory = module ? module.export_function< sdk::create_interface_fn_t >( "CreateInterface" ) : nullptr;
		return factory ? factory( version, nullptr ) : nullptr;
	}

}
