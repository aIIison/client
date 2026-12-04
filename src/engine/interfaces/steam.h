#pragma once

#include <cstddef>
#include <cstdint>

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

}
