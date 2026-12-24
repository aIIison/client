#include "fixes_signatures.h"

#include "abi.h"

#include <cstddef>

namespace p2sr::game {

	namespace {

		// Portal 2 on Linux. every value was found by matching the Windows function in the stripped Linux binary, and
		// has a note in docs/re/fixes.md ("Linux", with the files' hashes) or in the file named below. a null field is
		// a fix that isn't ported: it stays off, and the note says why.
		fixes_signatures_t portal2_linux( ) noexcept {
			fixes_signatures_t signatures{ };

			// clang-format off: a byte pattern stays one line.

			// frame_queue_depth, in materialsystem.so. GCC inlines the queued context's constructor, so the
			// layout names CreateRenderContext's slot instead. relocated operands are left open.
			signatures.materials_end_frame                      = "55 89 E5 57 56 53 83 EC 2C 8B 75 08 E8 ? ? ? ? 84 C0 74 1E 8B 06 8B 80 00 02 00 00 3D ? ? ? ? 0F 85 ? ? ? ? 0F B6 86 7F 2B 00 00 84 C0";
			signatures.materials_begin_frame                    = "55 89 E5 57 56 53 83 EC 1C 8B 75 08 E8 ? ? ? ? 84 C0 74 1E 8B 06 8B 80 00 02 00 00 3D ? ? ? ? 0F 85 ? ? ? ? 0F B6 86 7F 2B 00 00 84 C0";

			// the render data's allocator reads which stack is current ( mov esi, [index] ) and the stacks
			// ( lea ecx, [eax + stacks] ).
			signatures.materials_lock_render_data               = "55 57 56 53 83 EC 0C 8B 35 ? ? ? ? 8B 54 24 24 8B 6C 24 20 89 F0 C1 E0 05 8D 88 ? ? ? ? 8B B8 ? ? ? ? 8B 59 1C";
			signatures.materials_memory_stack_init              = "55 57 56 53 83 EC 14 8B 74 24 28 8B 5C 24 3C 8B 44 24 30 C6 46 11 00 89 46 18 8D 43 03 83 E0 FC 89 46 1C";
			signatures.materials_memory_stack_term              = "53 83 EC 08 8B 5C 24 10 8B 43 0C 85 C0 74 ? 3B 43 04 72 ? 8B 15 ? ? ? ? 83 EC 08 83 E0 FC 8B 0A FF 70 FC 52 FF 51 08 C7 43 0C 00 00 00 00";

			// the detour moves push edi; push esi; push ebx; sub esp, 10h: 6 bytes, none relative.
			signatures.materials_force_single_threaded          = "57 56 53 83 EC 10 8B 74 24 20 E8 ? ? ? ? 84 C0 0F 84 ? ? ? ? 8B 06 8B 40 38 3D ? ? ? ? 0F 85 ? ? ? ? 8B 86 74 2A 00 00";
			signatures.materials_force_single_threaded_prologue = 6;
			signatures.materials_cache_used_slot                = 78;

			// the render context's thread-local slot, through the dynamic linker, and tier0's event wait
			// and allocator.
			signatures.thread_module      = "ld-linux.so.2";
			signatures.tls_address_export = "__tls_get_addr";
			signatures.event_wait_export  = "_ZN17CThreadSyncObject4WaitEj";
			signatures.mem_alloc_export   = "g_pMemAlloc";

			// clang-format on
			return signatures;
		}
	}

	// Portal 2 on Linux.
	const fixes_signatures_t& portal2_fixes_signatures( ) noexcept {
		static const fixes_signatures_t signatures{ portal2_linux( ) };
		return signatures;
	}
}
