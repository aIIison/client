#pragma once

#include "engine/net_channel.h"
#include "game_modules.h"
#include "signature.h"
#include "virtual.h"

#include <array>
#include <cstddef>
#include <cstdint>

// an online guest's connection as the server has it (docs/re/savestates_online.md).
namespace p2sr::sdk {

	// the server's CGameClient, one for each player.
	struct CGameClient {
		union {
			void* m_vmt;

			// the client confirms the tick of a snapshot it got.
			Virtual< bool( int tick ), 4, 51 > UpdateAcknowledgedFramecount;
		};

		// its CBaseClient, which takes the connection's messages, starts here.
		void* message_handler_vmt;

		std::uint8_t m_unknown_008[ 0x9c ];
		std::int32_t received_settings;  // in this connection. past 1000 the server drops every further one
		void*        settings;           // the last value of each
		std::uint8_t m_unknown_0ac[ 0x34 ];
		CNetChan*    m_NetChannel;
		std::uint8_t m_unknown_0e4[ 0x4 ];
		std::int32_t acknowledged_tick;
		std::int32_t acknowledged_tables_tick;  // the string table changes up to it are confirmed
		std::uint8_t m_unknown_0f0[ 0x118 ];
		std::int32_t m_nForceWaitForTick;  // the full update it waits for, 0 or less before that went out

		// the client that takes a connection's messages; null when what takes them isn't one.
		static CGameClient* of( INetChannelInfo* channel ) noexcept {
			auto* const handler = reinterpret_cast< std::uint8_t* >( channel->GetMsgHandler( ) );
			if( !handler )
				return nullptr;

			auto* const client = reinterpret_cast< CGameClient* >( handler - offsetof( CGameClient, message_handler_vmt ) );
			return client->m_NetChannel == &channel->channel( ) ? client : nullptr;
		}
	};

	static_assert( offsetof( CGameClient, message_handler_vmt ) == 0x4, "CGameClient ABI changed" );
	static_assert( offsetof( CGameClient, received_settings ) == 0xa4, "CGameClient ABI changed" );
	static_assert( offsetof( CGameClient, m_NetChannel ) == 0xe0, "CGameClient ABI changed" );
	static_assert( offsetof( CGameClient, acknowledged_tick ) == 0xe8, "CGameClient ABI changed" );
	static_assert( offsetof( CGameClient, acknowledged_tables_tick ) == 0xec, "CGameClient ABI changed" );
	static_assert( offsetof( CGameClient, m_nForceWaitForTick ) == 0x208, "CGameClient ABI changed" );

	// the engine's code that shows where received_settings is (docs/re/coop.md, "The guest's settings after many loads").
	inline constexpr std::array< Signature, 2 > received_settings_checks{ {
	    // a new connection starts it at 0, next to the settings themselves. on Windows this code counts from
	    // message_handler_vmt
	    {
	        engine,
	        "C7 86 A0 00 00 00 00 00 00 00 E8 ? ? ? ? 83 C4 04 85 C0 74 ? 68 ? ? ? ? 8B C8 E8 ? ? ? ? EB 02 33 C0 89 86 A4 00 00 00",
	        "C7 83 A4 00 00 00 00 00 00 00 C7 04 24 24 00 00 00 E8 ? ? ? ? 5A 59 68 ? ? ? ? 89 C6 50 E8 ? ? ? ? 83 C4 10 89 B3 A8 00 00 00",
	    },

	    // the limit of 1000
	    {
	        engine,
	        "81 BE A4 00 00 00 E8 03 00 00 7F",
	        "81 BB A4 00 00 00 E8 03 00 00 7F ? 8B 45 1C",
	    },
	} };

	// the engine's code that shows the offsets of CNetChan and CGameClient. all that this OS has must be there before
	// anything uses them.
	inline constexpr std::array< Signature, 9 > online_guest_checks{ {
	    // a new connection's counters
	    {
	        engine,
	        "C7 46 08 01 00 00 00 89 5E 0C 89 5E 10 89 5E 14 89 5E 18 89 9E",
	        "C7 43 08 01 00 00 00 83 C4 10 31 D2 C7 83 B0 00 00 00 10 27 00 00 8D 83 44 03 00 00 C7 83 08 42 00 00 00 00 96 43 C7 43 0C 00 00 00 00 C7 43 10 00 00 00 00 C7 43 14 00 00 00 00 C7 43 18 00 00 00 00 C7 43 1C 00 00 00 00",
	    },
	    {
	        engine,
	        "B8 01 00 00 00 01 41 08 01 41 1C C3",
	        nullptr,
	    },

	    // the reliable data: what waits, what has arrived and the parts on their way
	    {
	        engine,
	        "83 79 2C 00 7F ? 83 B9 CC 00 00 00 00 7F ? 83 B9 E0 00 00 00 00 7F",
	        "8B 4A 2C 85 C9 7E 08 C3 8D B4 26 00 00 00 00 8B 8A C8 00 00 00 85 C9 7F EE 8B 82 DC 00 00 00 85 C0 0F 9F C0 C3",
	    },
	    {
	        engine,
	        "69 C0 30 01 00 00 56 57 8B F9 83 BC 38 F0 01 00 00 00",
	        "69 C6 30 01 00 00 01 D8 8B B8 EC 01 00 00 85 FF 0F 84",
	    },
	    {
	        engine,
	        "8D 8F 48 03 00 00 8D 64 24 00 83 79 14 01 8B D9 89 5D ? 74 ? 40 83 C1 1C 83 F8 08 7C",
	        "8D 90 58 03 00 00 31 C0 8D 76 00 83 3A 01 74 ? 83 C0 01 83 C2 1C 83 F8 08 75 F0",
	    },

	    // when it connected
	    {
	        engine,
	        "55 8B EC 51 DD 05 ? ? ? ? DC A1 A8 00 00 00",
	        "F2 0F 10 05 ? ? ? ? 8B 44 24 10 F2 0F 5C 80 A8 00 00 00",
	    },

	    // the client's ticks and its connection
	    {
	        engine,
	        nullptr,
	        "8B 93 08 02 00 00 85 D2 7E ? 39 D6 0F 8F ? ? ? ? 83 FE FF 74 ? 39 D6 0F 8C ? ? ? ? C7 83 08 02 00 00 FF FF FF FF 89 B3 E8 00 00 00",
	    },
	    {
	        engine,
	        "83 CB FF 3B FB 75 ? 8B 8E E0 00 00 00 8B 01 8B 90 F0 00 00 00 FF D2 84 C0 75 ? 68 ? ? ? ? FF 15 ? ? ? ? 83 C4 04 68 ? ? ? ? 8B CE 89 9E E8 00 00 00 89 9E 08 02 00 00",
	        "8B 83 E0 00 00 00 83 EC 0C 8B 10 50 FF 92 F4 00 00 00 83 C4 10 84 C0 0F 84 ? ? ? ? C7 83 E8 00 00 00 FF FF FF FF",
	    },
	    {
	        engine,
	        "8B 81 EC 00 00 00 8B 91 E4 00 00 00 8B 89 E8 00 00 00 3B D0 0F 4F C2 3B C8 7E 02 8B C1 C3",
	        "8B 54 24 04 8B 82 F0 00 00 00 39 82 E8 00 00 00 0F 4D 82 E8 00 00 00 39 82 EC 00 00 00 0F 4D 82 EC 00 00 00 C3",
	    },
	} };

}
