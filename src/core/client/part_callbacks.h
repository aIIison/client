#pragma once

#include "callback.h"
#include "client.h"
#include "game_part.h"

namespace p2sr {

	// callbacks that several parts give their features. the context is the
	// Client, as for every callback of a part.

	// one that calls the engine bridge: engine_callback< &EngineBridge::robot >.
	template < auto function >
	inline constexpr auto engine_callback = member_callback< &Client::game, &GamePart::m_engine, function >;

	template < toast_t kind >
	void show_toast( void* client, const char* text ) {
		static_cast< Client* >( client )->ui( ).toast( text, kind );
	}

}
