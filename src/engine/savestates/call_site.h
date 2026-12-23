#pragma once

#include <cstddef>

// was a hooked OS function called by the game itself? the hooks see every call of the process, and only the game's own
// concern a savestate. takes no lock, so it is safe while the other threads are stopped.
// adapted from ChocolateLoading (MIT, Copyright (c) 2026 Blenderiste09; see THIRD_PARTY_NOTICES.md).
namespace p2sr::savestates::call_site {

	// the game's modules, space separated ("engine.dll client.dll ...").
	void set_game_modules( const char* modules );

	// true when the hook calling this was called directly by a game module;
	// owner (optional) receives the module's name.
	bool game_caller( char* owner = nullptr, std::size_t size = 0 );

	// the same for its events, semaphores and mutexes, which it makes and closes through tier0.
	bool wait_object_caller( );

}
