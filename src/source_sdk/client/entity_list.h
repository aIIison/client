#pragma once

#include "interface.h"
#include "linux_build.h"
#include "virtual.h"

#include <cstdint>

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

			// GetClientEntityFromHandle: MSVC passes the handle itself, GCC a pointer to a copy of it.
			Virtual< C_BaseEntity*( std::uint32_t handle ), 4 >        from_handle_on_windows;
			Virtual< C_BaseEntity*( const std::uint32_t* handle ), 4 > from_handle_on_linux;

			Virtual< int( ), 6 > GetHighestEntityIndex;
		};

		// an entity by its handle, one of this client alone too; null once it is gone.
		C_BaseEntity* GetClientEntityFromHandle( std::uint32_t handle ) {
			if constexpr( os::linux_build )
				return from_handle_on_linux( &handle );
			else
				return from_handle_on_windows( handle );
		}
	};
	static_assert( sizeof( IClientEntityList ) == 1, "nothing may stand before a Virtual" );

}
