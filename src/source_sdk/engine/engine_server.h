#pragma once

#include "game_state.h"
#include "interface.h"
#include "tier1/utl_containers.h"
#include "virtual.h"

#include <cstdint>

namespace p2sr::sdk {

	class INetChannelInfo;
	struct KeyValues;

	// VEngineServer022: the server side of the engine, the calls the coop channel needs (docs/re/coop.md, "The
	// detection channel") and the guest's connection. it has no destructor, so the slots are the same on both
	// compilers. a client is meant by its index, 1-based as the player's entity index.
	class IVEngineServer final : public Interface {
	public:
		static constexpr const char* version{ "VEngineServer022" };

		union {
			// the server's channel to a client; null for one that isn't connected.
			Virtual< INetChannelInfo*( int client ), 21 > GetPlayerNetInfo;

			// sends the client a console command line through its reliable stream. the line goes in as "%s"'s text.
			Virtual< void( void* edict, const char* format, ... ), 39 > ClientCommand;

			// a client's userinfo setting as its last NET_SetConVar gave it. "" when unset.
			Virtual< const char*( int client, const char* name ), 55 > GetClientConVarValue;

			Virtual< bool( ), 81 > IsPaused;

			// pauses or resumes the server; with force, whatever sv_pausable says.
			Virtual< void( bool pause, bool force ), 121 > ServerPause;

			// reads the gel on model's paintable surfaces inside the ball around position, where they face normal,
			// one paint power per texel into colors: 0 bounce, 2 speed, 3 portal, 4 none. colors is emptied first
			// and grows with the engine's allocator; a map without a paint map gives nothing (docs/re/paint.md).
			Virtual< void( const void* model, const vector_t& position, const vector_t& normal, float radius, CUtlVector< std::uint8_t >& colors ), 131 > SphereTracePaintSurface;

			// sends the client a command with values, and frees it (docs/re/coop_campaign.md, "The game's own writes").
			Virtual< void( void* edict, KeyValues* command ), 135 > ClientCommandKeyValues;
		};
	};
	static_assert( sizeof( IVEngineServer ) == 1, "nothing may stand before a Virtual" );

}
