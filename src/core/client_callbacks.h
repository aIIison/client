#pragma once

#include "bridge/engine_bridge.h"
#include "callback.h"
#include "client.h"

// the callbacks a component gives its feature. their context is the Client.
namespace p2sr {
	// one that calls the engine bridge: engine_callback< &EngineBridge::robot >.
	template < auto... path >
	inline constexpr auto engine_callback = member_callback< &Client::game, path... >;

	// one that calls a component: component_callback< &boards::Boards::revision >.
	template < auto first, auto... rest >
	inline constexpr auto component_callback =
	    member_callback< &Client::get< typename detail::member_owner_t< decltype( first ) >::type >, first, rest... >;

	template < toast_t kind >
	void show_toast( void* client, const char* text ) {
		static_cast< Client* >( client )->ui( ).toast( text, kind );
	}
}
