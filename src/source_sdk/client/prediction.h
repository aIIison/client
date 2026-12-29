#pragma once

#include "interface.h"
#include "virtual.h"

namespace p2sr::sdk {

	// the client's guess of what the server will say (docs/re/coop_spawn.md).
	class IPrediction final : public Interface {
	public:
		static constexpr const char* version{ "VClientPrediction001" };

		using VirtualDtor::Virtual;

		union {
			// before a snapshot is read: how many of the player's commands it acknowledges, and how many ticks have
			// passed since the last one.
			Virtual< void( int acknowledged, int world_update, int ticks_elapsed ), 4 > PreEntityPacketReceived;
		};
	};
	static_assert( sizeof( IPrediction ) == 1, "nothing may stand before a Virtual" );

}
