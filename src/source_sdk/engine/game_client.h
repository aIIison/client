#pragma once

#include "function.h"
#include "game_modules.h"
#include "linux_build.h"
#include "signature.h"
#include "virtual.h"

#include <array>
#include <cstddef>

// an online guest's connection as the server has it (docs/re/savestates_online.md).
namespace p2sr::sdk {

	// the server's CGameClient, one for each player.
	class CGameClient {
	public:
		union {
			// the client confirms the tick of a snapshot it got.
			Virtual< bool( int tick ), 4, on_linux( 51 ) > UpdateAcknowledgedFramecount;
		};

		// what must stand in that slot.
		static inline Function< bool( CGameClient* client, int tick ) > own_UpdateAcknowledgedFramecount{
		    engine, "55 8B EC 51 56 57 8B 7D 08 8B F1 3B BE E8 00 00 00 74 ? 8B 0D",
		    on_linux( "56 53 83 EC 14 8B 5C 24 20 8B 74 24 24 39 B3 E8 00 00 00 74 ? A1" ) };
	};
	static_assert( sizeof( CGameClient ) == 1, "nothing may stand before a Virtual" );

	// where it is kept: byte offsets in the connection (CNetChan), then in the client.
	struct online_guest_layout_t {
		std::ptrdiff_t m_counters;  // the packet counters and reliable states, m_counter_bytes of them
		std::size_t    m_counter_bytes;
		std::ptrdiff_t m_stream_bits;       // bits of the reliable stream not sent yet
		std::ptrdiff_t m_waiting_messages;  // reliable data waiting to be sent: messages, then files
		std::ptrdiff_t m_waiting_files;
		std::ptrdiff_t m_received_messages;  // reliable data arriving in parts: messages, then files
		std::ptrdiff_t m_received_files;
		std::ptrdiff_t m_sub_channels;  // the parts on their way
		std::ptrdiff_t m_sub_channel_size;
		std::ptrdiff_t m_sub_channel_count;
		std::ptrdiff_t m_sub_channel_state;  // 0 when free
		std::ptrdiff_t m_connect_time;       // double, the engine's time it connected at

		std::ptrdiff_t m_client_handler;  // the channel's message handler inside the client object
		std::ptrdiff_t m_client_channel;
		std::ptrdiff_t m_client_confirmed_tick;
		std::ptrdiff_t m_client_tables_tick;  // the string table changes up to it are confirmed
		std::ptrdiff_t m_client_full_update_tick;
	};

	// GCC has everything after the reliable stream 4 bytes earlier.
	inline constexpr std::ptrdiff_t channel_shift{ os::linux_build ? 4 : 0 };

	inline constexpr online_guest_layout_t online_guest_layout{
	    0x8,                    // m_counters
	    0x18,                   // m_counter_bytes
	    0x2c,                   // m_stream_bits
	    0xcc - channel_shift,   // m_waiting_messages
	    0xe0 - channel_shift,   // m_waiting_files
	    0x1f0 - channel_shift,  // m_received_messages
	    0x320 - channel_shift,  // m_received_files
	    0x348 - channel_shift,  // m_sub_channels
	    0x1c,                   // m_sub_channel_size
	    8,                      // m_sub_channel_count
	    0x14,                   // m_sub_channel_state
	    0xa8,                   // m_connect_time
	    0x4,                    // m_client_handler
	    0xe0,                   // m_client_channel
	    0xe8,                   // m_client_confirmed_tick
	    0xec,                   // m_client_tables_tick
	    0x208,                  // m_client_full_update_tick
	};

	// the engine's code that shows each of these offsets. all that this OS has must be there before anything uses them.
	inline constexpr std::array< Signature, 9 > online_guest_checks{ {
	    // a new connection's counters
	    { engine, "C7 46 08 01 00 00 00 89 5E 0C 89 5E 10 89 5E 14 89 5E 18 89 9E",
	      on_linux( "C7 43 08 01 00 00 00 83 C4 10 31 D2 C7 83 B0 00 00 00 10 27 00 00 8D 83 44 03 00 00 C7 83 08 42 "
	                "00 00 00 00 96 43 C7 43 0C 00 00 00 00 C7 43 10 00 00 00 00 C7 43 14 00 00 00 00 C7 43 18 00 00 "
	                "00 00 C7 43 1C 00 00 00 00" ) },
	    { engine, "B8 01 00 00 00 01 41 08 01 41 1C C3", on_linux( nullptr ) },

	    // the reliable data: what waits, what has arrived and the parts on their way
	    { engine, "83 79 2C 00 7F ? 83 B9 CC 00 00 00 00 7F ? 83 B9 E0 00 00 00 00 7F",
	      on_linux( "8B 4A 2C 85 C9 7E 08 C3 8D B4 26 00 00 00 00 8B 8A C8 00 00 00 85 C9 7F EE 8B 82 DC 00 00 00 85 "
	                "C0 0F 9F C0 C3" ) },
	    { engine, "69 C0 30 01 00 00 56 57 8B F9 83 BC 38 F0 01 00 00 00",
	      on_linux( "69 C6 30 01 00 00 01 D8 8B B8 EC 01 00 00 85 FF 0F 84" ) },
	    { engine, "8D 8F 48 03 00 00 8D 64 24 00 83 79 14 01 8B D9 89 5D ? 74 ? 40 83 C1 1C 83 F8 08 7C",
	      on_linux( "8D 90 58 03 00 00 31 C0 8D 76 00 83 3A 01 74 ? 83 C0 01 83 C2 1C 83 F8 08 75 F0" ) },

	    // when it connected
	    { engine, "55 8B EC 51 DD 05 ? ? ? ? DC A1 A8 00 00 00",
	      on_linux( "F2 0F 10 05 ? ? ? ? 8B 44 24 10 F2 0F 5C 80 A8 00 00 00" ) },

	    // the client's ticks and its connection
	    { engine, nullptr,
	      on_linux( "8B 93 08 02 00 00 85 D2 7E ? 39 D6 0F 8F ? ? ? ? 83 FE FF 74 ? 39 D6 0F 8C ? ? ? ? C7 83 08 02 "
	                "00 00 FF FF FF FF 89 B3 E8 00 00 00" ) },
	    { engine,
	      "83 CB FF 3B FB 75 ? 8B 8E E0 00 00 00 8B 01 8B 90 F0 00 00 00 FF D2 84 C0 75 ? 68 ? ? ? ? FF 15 ? ? ? ? 83 "
	      "C4 04 68 ? ? ? ? 8B CE 89 9E E8 00 00 00 89 9E 08 02 00 00",
	      on_linux( "8B 83 E0 00 00 00 83 EC 0C 8B 10 50 FF 92 F4 00 00 00 83 C4 10 84 C0 0F 84 ? ? ? ? C7 83 E8 00 "
	                "00 00 FF FF FF FF" ) },
	    { engine, "8B 81 EC 00 00 00 8B 91 E4 00 00 00 8B 89 E8 00 00 00 3B D0 0F 4F C2 3B C8 7E 02 8B C1 C3",
	      on_linux( "8B 54 24 04 8B 82 F0 00 00 00 39 82 E8 00 00 00 0F 4D 82 E8 00 00 00 39 82 EC 00 00 00 0F 4D 82 "
	                "EC 00 00 00 C3" ) },
	} };

}
