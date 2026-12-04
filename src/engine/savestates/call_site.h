#pragma once

#include <cstddef>

// whether a hooked OS function was called by the game itself (#619). the
// address space, file and Steam hooks see every call of the process: heap
// growth in ntdll, the GPU driver, Steam, the overlay, the client. only the
// game's own concern a savestate. walking the stack out of the hook, the
// client's frames and the thin API layers (kernelbase, kernel32, the
// compatibility shims) are skipped and the first other frame decides: it
// must be in one of the game's modules. the Steam overlay's detours are
// skipped too, but only a frame that called the API layer directly (one
// forwarding the game's call). lock-free, so it is safe in a hook that runs
// while the other threads are stopped. adapted from ChocolateLoading (MIT,
// Copyright (c) 2026 Blenderiste09; see arena.h).
namespace p2sr::savestates::call_site {

	// the game's modules, space separated ("engine.dll client.dll ...").
	void set_game_modules( const char* modules );

	// true when the hook calling this was called directly by a game module;
	// owner (optional) receives the module's name.
	bool game_caller( char* owner = nullptr, std::size_t size = 0 );

}
