#pragma once

#include "function.h"
#include "game_modules.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	struct edict_t;

	// what the server networks of an entity; only its edict (m_pPev).
	struct CServerNetworkProperty {
		std::uint8_t m_unknown_00[ 0xc ];
		edict_t*     m_pPev;

		// whether a client can see the entity, which takes a CCheckTransmitInfo (docs/re/server_fixes.md).
		static inline Function< bool( CServerNetworkProperty* property, const void* info ) > IsInPVS{
		    server, "55 8B EC 51 53 | 8B 5D 08 56 57 33 FF 89 4D FC 66 39 79 1A 75 ? 3B BB 10 20 00 00 0F 8D",
		    on_linux( "55 57 56 53 31 DB | 83 EC 0C 8B 74 24 20 8B 7C 24 24 66 83 7E 1A 00 8B 87 10 20 00 00 89 C2 "
		              "0F 85" ) };
	};

	static_assert( offsetof( CServerNetworkProperty, m_pPev ) == 0x0c, "CServerNetworkProperty ABI changed" );

}
