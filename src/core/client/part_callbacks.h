#pragma once

#include "client.h"

namespace p2sr {

	// callbacks of the void* context shape that several parts give their
	// features; the context is the Client, as for every callback of a part.

	template < toast_t kind >
	void show_toast( void* client, const char* text ) {
		static_cast< Client* >( client )->ui( ).toast( text, kind );
	}

}
