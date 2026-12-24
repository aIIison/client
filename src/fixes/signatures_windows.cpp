#include "fixes_signatures.h"

#include "abi.h"

#include <cstddef>

namespace p2sr::game {

	namespace {

		// Portal 2 build 23973718 on Windows. docs/re/fixes.md has a note for each value it shares with
		// p2boost, and the files named below have the others.
		fixes_signatures_t portal2_windows( ) noexcept {
			fixes_signatures_t signatures{ };

			// clang-format off: a byte pattern stays one line.

			// frame_queue_depth, in materialsystem.dll.
			signatures.materials_end_frame           = "55 8B EC 83 EC 0C 56 8B F1 FF 15 ? ? ? ? 84 C0 0F 84 ? ? ? ? 8B 06 8B 90 00 02 00 00 8B CE FF D2 84 C0 0F 84";
			signatures.materials_begin_frame         = "55 8B EC 83 EC 0C 57 8B F9 FF 15 ? ? ? ? 84 C0 0F 84 ? ? ? ? 8B 07 8B 90 00 02 00 00 8B CF FF D2 84 C0 0F 85";
			signatures.materials_queued_context_ctor = "56 57 8B F1 E8 ? ? ? ? 8D 8E F0 01 00 00 C7 06 ? ? ? ? C7 46 04 ? ? ? ? E8 ? ? ? ? 0F 57 C0 33 FF F3 0F 11 86 50 02 00 00";
			signatures.materials_lock_render_data    = "55 8B EC 51 A1 ? ? ? ? 53 56 8D 34 80 8B 04 F5 ? ? ? ? 89 4D FC 8B 4D 08 8D 34 F5 ? ? ? ? 3B C8 0F 46 C8";
			signatures.materials_memory_stack_init   = "55 8B EC 8B 45 0C 83 EC 24 53 56 8B F1 8B 4D 18 83 C1 03 57 8B 7D 08 83 E1 FC C6 46 11 00 89 46 18 89 4E 1C";
			signatures.materials_memory_stack_term   = "53 56 8B F1 8B 4E 0C 33 DB 3B CB 74 ? 3B 4E 04 73 ? 8B 56 1C 4A 8B C2 F7 D0 23 C2 03 C1 3B C1 72 ? 3B 06 77 ? 89 06 38 5E 11";

			// the detour moves push edi; mov edi, ecx; call [ThreadInMainThread]: 9 bytes, none relative.
			signatures.materials_force_single_threaded          = "57 8B F9 FF 15 ? ? ? ? 84 C0 75 0E 68 ? ? ? ? FF 15 ? ? ? ? 83 C4 04 8B 07 8B 50 38 8B CF FF D2 85 C0 0F 84 ? ? ? ? 8B 8F BC 2B 00 00";
			signatures.materials_force_single_threaded_prologue = 9;
			signatures.materials_cache_used_slot                = 78;

			// the thread-local slot and the event wait.
			signatures.thread_module          = "kernel32.dll";
			signatures.tls_get_value_export   = "TlsGetValue";
			signatures.tls_set_value_export   = "TlsSetValue";
			signatures.wait_for_object_export = "WaitForSingleObject";

			// clang-format on
			return signatures;
		}
	}

	// Portal 2 on Windows.
	const fixes_signatures_t& portal2_fixes_signatures( ) noexcept {
		static const fixes_signatures_t signatures{ portal2_windows( ) };
		return signatures;
	}
}
