#pragma once

#include <cstddef>
#include <cstdint>

// routes every allocation of tier0's allocator (g_pMemAlloc, the IMemAlloc
// every Source module uses) and of vstdlib's KeyValues pool into the arena,
// for instant savestates (#619, docs/re/savestates.md). adapted from
// ChocolateLoading (MIT, Copyright (c) 2026 Blenderiste09; see arena.h).
namespace p2sr::savestates::allocator_hook {

	// patch tier0's CStdMemAlloc vtable right after tier0 is mapped, before
	// its own initialisation, so not one engine allocation lands on tier0's
	// heap. reserves the arena first. false with the reason in error.
	bool install_early( std::uintptr_t tier0, std::size_t arena_reserve, char* error, std::size_t size );

	// patch vstdlib's KeyValuesSystem once vstdlib has initialised it. false
	// until it has (call it again later); true once patched.
	bool install_key_values( std::uintptr_t vstdlib );

	bool installed( ) noexcept;
	bool key_values_installed( ) noexcept;

	// tier0's allocator table as it is now, for p2sr_status (#1019): how many
	// of the slots install_early would patch it found, and how many of those
	// point outside tier0. false when the table can't be read this way (it
	// isn't found, or the OS hooks imports instead).
	bool check_table( std::uintptr_t tier0, std::size_t& checked, std::size_t& foreign );

	// an allocation the arena couldn't take went to tier0's heap: savestates
	// taken from then on may miss it.
	bool overflowed( ) noexcept;

}
