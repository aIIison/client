#pragma once

#include <cstddef>
#include <cstdint>

// a few threads that share a savestate's large copies with the game thread. they run while every other thread is
// stopped (thread_ids), so they never allocate, log or lock anything the game holds.
// adapted from ChocolateLoading (MIT, Copyright (c) 2026 Blenderiste09; see THIRD_PARTY_NOTICES.md).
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
