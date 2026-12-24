#pragma once

#include "game_profile.h"

#include <cstddef>

namespace p2sr::game {

	// everything fixes/ scans for. the running OS' values are in signatures_windows.cpp and
	// signatures_linux.cpp, each with a note in docs/re/fixes.md or the file named below. a null signature
	// or a zero slot is unknown on that OS, and what needs it stays off.
	struct fixes_signatures_t {
		// frame_queue_depth: CMaterialSystem's EndFrame and BeginFrame, and CMemoryStack's Init and Term.
		const char* materials_end_frame{ };
		const char* materials_begin_frame{ };
		const char* materials_memory_stack_init{ };
		const char* materials_memory_stack_term{ };

		// the queued render context's constructor. null where the build inlines it: the material system's layout
		// then names CreateRenderContext's slot instead.
		const char* materials_queued_context_ctor{ };

		// the function that holds the render data's stacks and which one is current: LockRenderData on Windows,
		// the render data's allocator on Linux.
		const char* materials_lock_render_data{ };

		// CMaterialSystem::ForceSingleThreaded, which a save, a load or a config change calls outside
		// EndFrame. the queue is detoured into it to empty itself first. the prologue is how many bytes the
		// detour moves.
		const char* materials_force_single_threaded{ };
		std::size_t materials_force_single_threaded_prologue{ };

		// material_cache_flush: the slot of IMaterialSystem::CacheUsedMaterials. the fix runs
		// ForceSingleThreaded before it.
		std::size_t materials_cache_used_slot{ };

		// the material system's current render context is in a thread-local slot the engine got from the
		// OS. the queue switches it as EndFrame does, and waits for a job's completion event, through the
		// same functions of this module as the engine. on Windows they are kernel32's.
		const char* thread_module{ };
		const char* tls_get_value_export{ };
		const char* tls_set_value_export{ };
		const char* wait_for_object_export{ };

		// on Linux: the dynamic linker's __tls_get_addr, which gives the slot's address on this thread, then
		// tier0's CThreadSyncObject::Wait, and its g_pMemAlloc, which frees the context CreateRenderContext made.
		const char* tls_address_export{ };
		const char* event_wait_export{ };
		const char* mem_alloc_export{ };
	};

	// Portal 2's values for the running OS.
	const fixes_signatures_t& portal2_fixes_signatures( ) noexcept;

	// the active game's fixes signatures; null before game::detect succeeds.
	inline const fixes_signatures_t* fixes( ) noexcept {
		const profile_t* profile = active( );
		return profile ? profile->fixes : nullptr;
	}
}
