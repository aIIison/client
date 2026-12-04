#pragma once

#include <cstddef>
#include <cstdint>

// a few threads that share a savestate's large copies with the game thread
// (#619). every other thread is stopped then, so the cores are free; these
// are made once, stay running through the stop (thread_ids), and never
// allocate, lock anything the game holds or log while they copy. adapted
// from ChocolateLoading (MIT, Copyright (c) 2026 Blenderiste09; see arena.h).
namespace p2sr::savestates::copy_pool {

	// start up to workers threads (0: everything runs on the caller).
	void                 start( std::size_t workers );
	std::size_t          workers( ) noexcept;
	const std::uint32_t* thread_ids( ) noexcept;

	// call part( context, index ) for every index in [0, parts), spread over
	// the workers and the calling thread; returns when all are done.
	using part_fn_t = void ( * )( void* context, std::size_t index );
	void run( part_fn_t part, void* context, std::size_t parts );

}
