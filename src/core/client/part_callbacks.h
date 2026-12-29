#pragma once

#include "callback.h"
#include "client.h"
#include "game_part.h"

namespace p2sr {

	// callbacks that several parts give their features. the context is the
	// Client, as for every callback of a part.

	// one that calls the engine bridge: engine_callback< &EngineBridge::robot >.
	template < auto... path >
	inline constexpr auto engine_callback = member_callback< &Client::game, &GamePart::m_engine, path... >;

	// one that calls what adds itself: component_callback< &takeover::Takeover::plays >.
	template < typename component_t, typename member_t >
	component_t owner_of( member_t component_t::* );

	template < auto member >
	inline constexpr auto component_callback = member_callback< &Client::get< decltype( owner_of( member ) ) >, member >;

	template < toast_t kind >
	void show_toast( void* client, const char* text ) {
		static_cast< Client* >( client )->ui( ).toast( text, kind );
	}

}
