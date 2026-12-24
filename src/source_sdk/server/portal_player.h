#pragma once

#include "game_modules.h"
#include "method_table.h"
#include "virtual.h"

namespace p2sr::sdk {

	struct CUserCmd;

	// the class of Portal 2's players (docs/re/coop_spawn.md). what is in one is CBasePlayer's (interfaces/server.h).
	class CPortal_Player {
	public:
		union {
			// once a server tick, runs the commands that came in for the player.
			Virtual< void( ), 108, on_linux( 109 ) > PhysicsSimulate;

			// runs one of them.
			Virtual< void( CUserCmd* command, void* move_helper ), 453, on_linux( 454 ) > PlayerRunCommand;
		};

		// its constructor stores it. GCC has the constructors of its bases in there too.
		static inline MethodTable< CPortal_Player > table{
		    server, "55 8B EC 51 53 56 57 8B F1 E8 ? ? ? ? C7 86 ? ? ? ? ? ? ? ? C7 06 [? ? ? ?] C7 86",
		    on_linux(
		        "8B 45 08 83 EC 0C C7 00 [? ? ? ?] 05 DC 13 00 00 C7 80 5C FE FF FF ? ? ? ? C7 80 84 FE FF FF ? ? "
		        "? ? C7 80 8C FE FF FF ? ? ? ? C7 40 94" ) };
	};
	static_assert( sizeof( CPortal_Player ) == 1, "nothing may stand before a Virtual" );

}
