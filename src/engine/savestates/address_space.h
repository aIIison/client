#pragma once

#include <cstddef>
#include <cstdint>

// the memory the engine reserves itself instead of through tier0, above all the
// hunk with the map's data (docs/re/savestates.md, "The engine's own reservations").
// adapted from ChocolateLoading (MIT, Copyright (c) 2026 Blenderiste09; see THIRD_PARTY_NOTICES.md).
namespace p2sr::savestates::address_space {

	// hook ntdll before the engine makes the hunk; modules are the game's
	// modules whose reservations count. false when the hooks failed.
	bool install( const char* modules );
	bool installed( ) noexcept;

	struct reservation_t {
		std::uintptr_t m_base;
		std::size_t    m_size;
	};

	// how many are recorded at most.
	inline constexpr std::size_t max_reservations{ 512 };

	// up to max of the recorded reservations. safe while the other threads
	// are stopped.
	std::size_t reservations( reservation_t* out, std::size_t max );

	// a reservation couldn't be recorded: savestates taken from then on may
	// miss it.
	bool overflowed( ) noexcept;

}
