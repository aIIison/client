#pragma once

#include "exported.h"
#include "game_modules.h"

#include <cstdint>

// Bink, which plays the elevators' videos and the video panels. on Windows its exports are __stdcall.
namespace p2sr::sdk {

	inline constexpr Exported< WinApi< void*( const char* name, std::uint32_t flags ) > > BinkOpen{ bink, "_BinkOpen@8", "BinkOpen" };
	inline constexpr Exported< WinApi< void( void* video ) > >                            BinkClose{ bink, "_BinkClose@4", "BinkClose" };

}
