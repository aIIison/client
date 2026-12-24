#pragma once

#include "exported.h"
#include "game_modules.h"
#include "interface.h"
#include "virtual.h"

namespace p2sr::sdk {

	// the engine's allocator.
	class IMemAlloc final : public Interface {
	public:
		union {
			Virtual< void( void* memory ), 5, on_linux( 2 ) > Free;
		};
	};
	static_assert( sizeof( IMemAlloc ) == 1, "nothing may stand before a Virtual" );

	// tier0's pointer to it (docs/re/fixes.md). nothing needs it on Windows.
	inline constexpr ExportedGlobal< IMemAlloc* > g_pMemAlloc{ tier0, nullptr, on_linux( "g_pMemAlloc" ) };

}
