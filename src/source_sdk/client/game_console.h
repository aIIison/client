#pragma once

#include "interface.h"
#include "virtual.h"

namespace p2sr::sdk {

	// GameConsole004 (client): the stock console panel. the engine's start-up path for -console activates it directly
	// (docs/re/console.md).
	class IGameConsole final : public Interface {
	public:
		static constexpr const char* version{ "GameConsole004" };

		using VirtualDtor::Virtual;

		union {
			Virtual< void( ), 1 > Activate;
			Virtual< void( ), 3 > Hide;
			Virtual< bool( ), 5 > IsConsoleVisible;
		};
	};
	static_assert( sizeof( IGameConsole ) == 1, "nothing may stand before a Virtual" );

}
