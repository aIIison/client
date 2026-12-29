#pragma once

#include <cstddef>

// what the engine's idle threads wait on. on Linux the waiters are in the condition variable or semaphore itself, in
// the game's memory, and a thread asleep in one has its place there on its own stack: with the savestate's copy it
// would sleep for good, so the current bytes stay. Windows keeps them in the kernel.
namespace p2sr::savestates::waits {

	// with the other threads running.
	bool install( );
	void on_save( std::size_t slot );
	void on_drop( std::size_t slot );

	// around the copy back of slot's memory, with the other threads stopped.
	void keep( std::size_t slot );
	void put_back( std::size_t slot );

}
