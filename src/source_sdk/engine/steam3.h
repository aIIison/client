#pragma once

#include "function.h"
#include "game_modules.h"
#include "method_table.h"
#include "virtual.h"

#include <cstddef>
#include <cstdint>

// how the engine takes Steam's answer that a player isn't let in (docs/re/server_fixes.md).
namespace p2sr::sdk {

	// the public Steam API's callback for a client a server's Steam denied.
	struct ClientGameServerDeny_t {
		std::uint32_t m_uAppID;
		std::uint32_t m_unGameServerIP;
		std::uint16_t m_usGameServerPort;
		std::uint16_t m_bSecure;
		std::int32_t  m_uReason;
	};

	static_assert( offsetof( ClientGameServerDeny_t, m_uReason ) == 0x0c, "ClientGameServerDeny_t ABI changed" );

	// the host's side.
	class CSteam3Server {
	public:
		// drops a client Steam denied or kicked, with Steam's text for a kick. the name is ours.
		static inline Function< void( CSteam3Server* server, void* client, std::int32_t reason, const char* text ) >
		    DropDenied{ engine,
		                "55 8B EC 83 EC 08 | 53 56 57 8B F1 E8 ? ? ? ? 8B 7D 10 83 F8 02 0F 94 C3 84 DB 74 ? 57 68",
		                on_linux( "55 57 56 53 83 EC 2C | 8B 7C 24 40 8B 74 24 44 8B 5C 24 48 8B 6C 24 4C E8 ? ? ? ? "
		                          "83 F8 02 74 ? 83 3D ? ? ? ? 01 7E ? 83 FB 0E 0F 87" ) };
	};

	// the guest's side: CCallback< CSteam3Client, ClientGameServerDeny_t >, which no other callback shares a table with.
	class CSteam3ClientDenyCallback {
	public:
		// GCC keeps the overloads of Run in the order they are declared, MSVC reverses them.
		union {
			Virtual< void( ClientGameServerDeny_t* deny ), 1, on_linux( 0 ) > Run;
		};

		// CSteam3Client's constructor stores it, up to where it registers the callback, which is number 113 (6A 71).
		static inline MethodTable< CSteam3ClientDenyCallback > table{
		    engine, "C7 00 [? ? ? ?] 89 58 0C 89 58 10 3B F3 74 ? B9 ? ? ? ? 85 C9 74 ? 6A 71",
		    on_linux( "C7 43 5C [? ? ? ?] C7 43 68 00 00 00 00 C7 43 6C 00 00 00 00 C7 43 70 00 00 00 00 85 DB 0F 84 "
		              "? ? ? ? 8D 43 5C 83 EC 08 89 5B 68 C7 43 6C ? ? ? ? 6A 71" ) };
	};
	static_assert( sizeof( CSteam3ClientDenyCallback ) == 1, "nothing may stand before a Virtual" );

}
