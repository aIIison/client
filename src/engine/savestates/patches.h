#pragma once

#include "detour.h"

#include <cstdint>

// the hooks instant savestates install (#619). a vtable slot stays patched
// for the rest of the process, never undone: the game allocates and frees
// through tier0's slots until it exits, after the client's own globals are
// gone, and an arena block can only ever go back to the arena.
namespace p2sr::savestates {

	// point one vtable slot at replacement; original receives what it held.
	// false, changing nothing, when the slot can't be written.
	bool patch_slot( void** slot, void* replacement, void** original );

	// an inline hook on an export, following jump thunks inside its module;
	// the replacement calls the original through hook.trampoline( ), which
	// is set before the hook goes live. false when the function's first
	// bytes can't be moved, e.g. because another tool already hooked it.
	bool detour( Detour& hook, void* function, void* replacement );

	// a function library exports, taken over: an inline hook on Windows. on
	// Linux, where a function's first bytes can't be moved (GCC's
	// position-independent code), the game's modules import the replacement
	// instead, so only the game's own calls reach it. for a library that was
	// just mapped, before the modules calling it.
	class function_hook_t {
	public:
		bool install( std::uintptr_t library, const char* name, void* replacement );

		// the library's own function.
		void* original( ) noexcept;

	private:
		Detour m_detour;
		void*  m_original{ };
	};

	// a function the library exports, read without the loader's lock.
	void* exported( std::uintptr_t library, const char* name ) noexcept;

	// Linux only: what the game's modules mapped from now on import under
	// name.
	bool replace_import( const char* name, void* replacement );

	// a module was mapped and hasn't run yet: its imports are replaced when it
	// is one of the game's (Linux).
	void module_mapped( const char* name, std::uintptr_t base );

}
