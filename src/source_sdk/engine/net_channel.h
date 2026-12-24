#pragma once

#include "interface.h"
#include "virtual.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	// the engine's CBaseClient, the server's side of a connected player: above 0,
	// the client still waits for a full update (docs/re/coop_spawn.md).
	struct CBaseClient {
		std::uint8_t m_unknown_000[ 0x204 ];
		std::int32_t m_nForceWaitForTick;
	};

	static_assert( offsetof( CBaseClient, m_nForceWaitForTick ) == 0x204, "CBaseClient ABI changed" );

	// INetChannelInfo: what a net channel measures of its connection (docs/re/coop.md, "Connection quality"). the
	// engine hands it out, never through CreateInterface. every average is the engine's own, over its last packets.
	class INetChannelInfo final : public Interface {
	public:
		// the public SDK's FLOW_OUTGOING and FLOW_INCOMING.
		static constexpr int flow_outgoing{ 0 };
		static constexpr int flow_incoming{ 1 };

		// it has no destructor, so GCC's slots are the same.
		union {
			// seconds from a packet going out to its answer: net_graph's ping.
			Virtual< float( int flow ), 10 > GetAvgLatency;

			// the share of packets lost, 0 to 1.
			Virtual< float( int flow ), 11 > GetAvgLoss;

			// the share of packets the sender held back (choked), 0 to 1.
			Virtual< float( int flow ), 12 > GetAvgChoke;

			// INetChannel's own, after a destructor: who takes the channel's messages. on the server, that is the
			// client the channel belongs to.
			Virtual< CBaseClient*( ), 50, on_linux( 51 ) > GetMsgHandler;
		};
	};
	static_assert( sizeof( INetChannelInfo ) == 1, "nothing may stand before a Virtual" );

}
