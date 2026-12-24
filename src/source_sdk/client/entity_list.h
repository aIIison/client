#pragma once

#include "interface.h"
#include "virtual.h"

namespace p2sr::sdk {

	class C_BaseEntity;
	struct ClientClass;

	class IClientNetworkable final : public Interface {
	public:
		union {
			Virtual< const ClientClass*( ), 2 > GetClientClass;
		};
	};
	static_assert( sizeof( IClientNetworkable ) == 1, "nothing may stand before a Virtual" );

	// VClientEntityList003: the client's entities by index. the interface has no destructor, so the slots are
	// the same on both compilers.
	class IClientEntityList final : public Interface {
	public:
		static constexpr const char* version{ "VClientEntityList003" };

		union {
			// null for a free index.
			Virtual< IClientNetworkable*( int index ), 0 > GetClientNetworkable;

			// the entity itself, where the networked fields are.
			Virtual< C_BaseEntity*( int index ), 3 > GetClientEntity;

			Virtual< int( ), 6 > GetHighestEntityIndex;
		};
	};
	static_assert( sizeof( IClientEntityList ) == 1, "nothing may stand before a Virtual" );

}
