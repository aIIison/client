#pragma once

#include "interface.h"
#include "on_linux.h"
#include "virtual.h"

namespace p2sr::sdk {

	// GameConsole004 (client): the stock console panel. the engine's start-up path for -console activates it directly.
	// GCC gives its virtual destructor two slots, so every slot is one further on Linux (docs/re/console.md).
	class IGameConsole final : public Interface {
	public:
		static constexpr const char* version{ "GameConsole004" };

		union {
			Virtual< void( ), 1, on_linux( 2 ) > Activate;
			Virtual< void( ), 3, on_linux( 4 ) > Hide;
			Virtual< bool( ), 5, on_linux( 6 ) > IsConsoleVisible;
		};
	};
	static_assert( sizeof( IGameConsole ) == 1, "nothing may stand before a Virtual" );

}
