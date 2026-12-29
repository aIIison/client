#pragma once

#include "function.h"
#include "game_modules.h"
#include "global.h"
#include "tier1/convar.h"

#include <cstddef>

// the console's aliases, and how it runs a command (docs/re/console.md, "Aliases" and "Running a command").
namespace p2sr::sdk {

	// one alias. they are linked, newest first.
	struct cmdalias_t {
		cmdalias_t* next;
		char        name[ 32 ];
		char*       value;  // ends in a newline
	};

	static_assert( sizeof( void* ) != 4 || offsetof( cmdalias_t, value ) == 0x24, "cmdalias_t ABI changed" );

	// the first. the alias command lists them all when it gets no name.
	inline constexpr Global< cmdalias_t* > cmd_alias{
	    engine,
	    "75 ? 8B 3D ? ? ? ? 68 ? ? ? ? FF D7 8B 35 [? ? ? ?]",
	    "[? ? ? ?] 83 C4 10 85 DB 74 ? 8D B6 00 00 00 00 8D 43 04 83 EC 04 FF 73 24",
	};

	// who gave a command: a client, to the server, or this computer's own console.
	enum cmd_source_t : int {
		src_client  = 0,
		src_command = 1,
	};

	// runs one command. null when it didn't: the game refused it, sent it to the server, or knows no command of that
	// name (an alias is none: what it stands for comes on its own).
	inline Function< const ConCommandBase*( int slot, const CCommand& command, cmd_source_t source, int client_slot ) > Cmd_ExecuteCommand{
	    engine,
	    "55 8B EC 57 8B 7D 0C | 8B 07 85 C0 74 48 B8",
	    "55 89 E5 57 56 | 53 83 EC 2C 8B 75 0C 8B 3E",
	};

}
