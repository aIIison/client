#include "platform_signatures.h"

namespace p2sr::game {

	namespace {
		// Portal 2 on Windows. the module names are the renderer chain in
		// docs/re/renderer.md; the patterns are in their own notes.
		platform_signatures_t portal2_windows( ) noexcept {
			platform_signatures_t signatures{ };
			// clang-format off: a byte pattern stays one line.
			signatures.other_shader_api_module = "shaderapidx9.dll";
			// CommitSetViewports, 0x100127b7: cmp [esi+8],0 ; je ; cmp [esi+0xc],0 ; je ; then SetViewport (slot 47).
			signatures.viewport_commit_skip = "83 7E 08 00 74 ?? 83 7E 0C 00 74 ?? A1 ?? ?? ?? ?? 8B 08 8B 91 BC 00 00 00";
			// inputsystem.dll's CInputSystem (raw_mouse): mov eax, [ecx+0x990] ; ret.
			signatures.attached_window_code = "8B 81 90 09 00 00 C3";
			// mov eax, [ebp+8] ; push eax ; mov [ecx+0x3e60], eax ; call [SetCursor].
			signatures.set_cursor_icon_code = "55 8B EC 8B 45 08 50 89 81 60 3E 00 00 FF 15";
			// mov esi, [ebp+8] ; push edi ; mov edi, ecx ; cmp [edi+0x3dc4], esi.
			signatures.set_mouse_capture_code = "55 8B EC 56 8B 75 08 57 8B F9 39 B7 C4 3D 00 00";
			// mov eax, [ecx+0x3dbc] ; mov edx, [ebp+8] ; mov [edx], eax ; mov eax, [ecx+0x3dc0].
			signatures.raw_mouse_accumulators_code = "55 8B EC 8B 81 BC 3D 00 00 8B 55 08 89 02 8B 81 C0 3D 00 00";
			// client.dll 0x10159adb and 0x1015a0e7: mov ecx, [input system] ; mov edx, [ecx] ; mov edx, [edx+0xc8] ;
			// push &y ; push &x ; call edx ; then the function returns. the second has eax and edx the other way round.
			signatures.mouse_taken_read   = "8B 0D ?? ?? ?? ?? 8B 11 8B 92 C8 00 00 00 8D 45 FC 50 8D 45 F8 50 FF D2 5E 5F 8B E5 5D C3";
			signatures.mouse_cleared_read = "8B 0D ?? ?? ?? ?? 8B 01 8B 80 C8 00 00 00 8D 55 FC 52 8D 55 F8 52 FF D0 5E 5F 8B E5 5D C3";
			// clang-format on
			return signatures;
		}
	}

	const platform_signatures_t& portal2_platform_signatures( ) noexcept {
		static const platform_signatures_t signatures{ portal2_windows( ) };
		return signatures;
	}

}
