#pragma once

#include <cstddef>
#include <cstdint>

// the memory the engine reserves directly instead of through tier0 (#619):
// above all the hunk, a CMemoryStack in engine.dll that reserves its range
// once and commits pages as it grows. it holds the BSP's data, such as each
// surface's head into the shadow decal list, whose nodes are in the arena;
// left out of a savestate, the two halves disagree after a restore and the
// engine spins forever. ntdll's NtAllocateVirtualMemory and
// NtFreeVirtualMemory are hooked, and a reservation is recorded only when
// the game itself asked for it (call_site.h). adapted from ChocolateLoading
// (MIT, Copyright (c) 2026 Blenderiste09; see arena.h).
namespace p2sr::savestates::address_space {

	// hook ntdll before the engine makes the hunk; modules are the game's
	// modules whose reservations count. false when the hooks failed.
	bool install( const char* modules );
	bool installed( ) noexcept;

	struct reservation_t {
		std::uintptr_t m_base;
		std::size_t    m_size;
	};

	// up to max of the recorded reservations. safe while the other threads
	// are stopped.
	std::size_t reservations( reservation_t* out, std::size_t max );

	// a reservation couldn't be recorded: savestates taken from then on may
	// miss it.
	bool overflowed( ) noexcept;

}
