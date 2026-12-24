#pragma once

#include "interface.h"
#include "server/global_vars.h"
#include "virtual.h"

namespace p2sr::sdk {

	// ServerGameDLL005: what the engine tells the server.
	class IServerGameDLL final : public Interface {
	public:
		static constexpr const char* version{ "ServerGameDLL005" };

		union {
			// parses the map's entities and runs the game systems' level init (docs/re/engine_events.md).
			Virtual< bool( const char* map, const char* entities, const char* old_level, const char* landmark,
			               bool load_game, bool background ),
			         2 >
			    LevelInit;

			// once per server tick, not simulating while it is paused.
			Virtual< void( bool simulating ), 4 > GameFrame;
		};
	};
	static_assert( sizeof( IServerGameDLL ) == 1, "nothing may stand before a Virtual" );

	// PlayerInfoManager002: hands out the server's global variables.
	class IPlayerInfoManager final : public Interface {
	public:
		static constexpr const char* version{ "PlayerInfoManager002" };

		union {
			Virtual< CGlobalVars*( ), 1 > GetGlobalVars;
		};
	};
	static_assert( sizeof( IPlayerInfoManager ) == 1, "nothing may stand before a Virtual" );

}
