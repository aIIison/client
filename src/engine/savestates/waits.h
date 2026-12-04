#pragma once

#include <cstddef>

// what the engine's idle threads wait on. Windows keeps an event's waiters in
// the kernel; the C library on Linux keeps them in the condition variable or
// semaphore itself, in the game's memory. a thread asleep in one keeps its
// place there on its own stack, so the copy a savestate brings back would
// leave it asleep for good: the current bytes stay.
namespace p2sr::savestates::waits {

	// with the other threads running.
	bool install( );
	void on_save( std::size_t slot );
	void on_drop( std::size_t slot );

	// around the copy back of slot's memory, with the other threads stopped.
	void keep( std::size_t slot );
	void put_back( std::size_t slot );

}
