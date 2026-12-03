#pragma once

#include "detour.h"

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

}
