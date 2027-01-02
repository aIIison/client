#pragma once

#include "interface.h"
#include "linux_build.h"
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

	// the engine's CNetChan, a connection, only what a savestate with a guest needs of it
	// (docs/re/savestates_online.md). GCC has everything after the time it connected at 4 bytes earlier.
	struct CNetChan {
		// a part of the reliable data on its way.
		struct subchannel_t {
			std::uint8_t m_unknown_00[ 0x14 ];
			std::int32_t state;  // 0 when free
			std::uint8_t m_unknown_18[ 0x4 ];
		};

		std::uint8_t m_unknown_000[ 0x8 ];
		std::uint8_t packet_counters[ 0x18 ];  // and the reliable states
		std::uint8_t m_unknown_020[ 0xc ];
		std::int32_t reliable_bits;  // of the reliable stream, not sent yet
		std::uint8_t m_unknown_030[ 0x78 ];
		double       connect_time;  // the engine's time it connected at

		// reliable data waiting to be sent: messages, then files.
		std::uint8_t m_unknown_0b0[ os::linux_build ? 0x18 : 0x1c ];
		std::int32_t waiting_messages;
		std::uint8_t m_unknown_0d0[ 0x10 ];
		std::int32_t waiting_files;

		// reliable data arriving in parts: messages, then files.
		std::uint8_t m_unknown_0e4[ 0x10c ];
		std::int32_t received_messages;
		std::uint8_t m_unknown_1f4[ 0x12c ];
		std::int32_t received_files;

		std::uint8_t m_unknown_324[ 0x24 ];
		subchannel_t subchannels[ 8 ];
	};

	static_assert( offsetof( CNetChan, packet_counters ) == 0x8, "CNetChan ABI changed" );
	static_assert( offsetof( CNetChan, reliable_bits ) == 0x2c, "CNetChan ABI changed" );
	static_assert( offsetof( CNetChan, connect_time ) == 0xa8, "CNetChan ABI changed" );
	static_assert( offsetof( CNetChan, waiting_messages ) == ( os::linux_build ? 0xc8 : 0xcc ),
	               "CNetChan ABI changed" );
	static_assert( offsetof( CNetChan, waiting_files ) == ( os::linux_build ? 0xdc : 0xe0 ), "CNetChan ABI changed" );
	static_assert( offsetof( CNetChan, received_messages ) == ( os::linux_build ? 0x1ec : 0x1f0 ),
	               "CNetChan ABI changed" );
	static_assert( offsetof( CNetChan, received_files ) == ( os::linux_build ? 0x31c : 0x320 ),
	               "CNetChan ABI changed" );
	static_assert( offsetof( CNetChan, subchannels ) == ( os::linux_build ? 0x344 : 0x348 ), "CNetChan ABI changed" );
	static_assert( sizeof( CNetChan::subchannel_t ) == 0x1c, "CNetChan ABI changed" );

	// INetChannelInfo: what a net channel measures of its connection (docs/re/coop.md, "Connection quality"). the
	// engine hands it out, never through CreateInterface. every average is the engine's own, over its last packets.
	class INetChannelInfo final : public Interface {
	public:
		static constexpr int FLOW_OUTGOING{ 0 };
		static constexpr int FLOW_INCOMING{ 1 };

		static constexpr float shortest_timeout{ 4.0f };

		// it has no destructor, so GCC's slots are the same.
		union {
			// nothing arrived for 4 seconds, on a channel that can time out: on the client's own channel, that is
			// when the game shows its connection warning (docs/re/coop.md, "Connection warning").
			Virtual< bool( ), 7 > IsTimingOut;

			// seconds from a packet going out to its answer: net_graph's ping.
			Virtual< float( int flow ), 10 > GetAvgLatency;

			// the share of packets lost, 0 to 1.
			Virtual< float( int flow ), 11 > GetAvgLoss;

			// the share of packets the sender held back (choked), 0 to 1.
			Virtual< float( int flow ), 12 > GetAvgChoke;

			// INetChannel's own, after a destructor: after how many seconds without a packet the connection is over.
			// without exactly, at least shortest_timeout (docs/re/coop.md, "A partner who is gone").
			Virtual< void( float seconds, bool exactly ), 32, 33 > SetTimeout;

			// who takes the channel's messages. on the server, that is the client the channel belongs to.
			Virtual< CBaseClient*( ), 50, 51 > GetMsgHandler;
		};

		// the connection itself, which starts with this interface.
		CNetChan& channel( ) noexcept {
			return *reinterpret_cast< CNetChan* >( this );
		}
	};
	static_assert( sizeof( INetChannelInfo ) == 1, "nothing may stand before a Virtual" );

}
