#pragma once

#include "exported.h"
#include "game_modules.h"

#include <cstdint>

// tier0's prints to the console.
namespace p2sr::sdk {

	struct Color {
		std::uint8_t r;
		std::uint8_t g;
		std::uint8_t b;
		std::uint8_t a;
	};
	static_assert( sizeof( Color ) == 4, "Color ABI changed" );

	inline constexpr Exported< Free< void( const char* format, ... ) > > Msg{ tier0, "Msg" };

	// it has C++ linkage, so its name is what each compiler makes of it.
	inline constexpr Exported< Free< void( const Color& color, const char* format, ... ) > > ConColorMsg{ tier0, "?ConColorMsg@@YAXABVColor@@PBDZZ", "_Z11ConColorMsgRK5ColorPKcz" };

}
