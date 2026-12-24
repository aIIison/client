#pragma once

#include "game_modules.h"
#include "global.h"

#include <cstddef>

// the console's aliases (docs/re/console.md, "Aliases").
namespace p2sr::sdk {

	// one of them. they are linked, newest first.
	struct cmdalias_t {
		cmdalias_t* next;
		char        name[ 32 ];
		char*       value;  // ends in a newline
	};

	static_assert( sizeof( void* ) != 4 || offsetof( cmdalias_t, value ) == 0x24, "cmdalias_t ABI changed" );

	// the first. the alias command lists them all when it gets no name.
	inline constexpr Global< cmdalias_t* > cmd_alias{
	    engine,
	    "55 8B EC 81 EC 04 04 00 00 53 8B 5D 08 56 57 8B 3B 83 FF 01 75 ? 8B 3D ? ? ? ? 68 ? ? ? ? FF D7 8B 35 "
	    "[? ? ? ?]",
	    on_linux( "83 EC 0C 68 ? ? ? ? E8 ? ? ? ? 8B 1D [? ? ? ?] 83 C4 10 85 DB 74 ? 8D B6 00 00 00 00 8D 43 04 83 EC "
	              "04 FF 73 24 50 68" ) };

}
