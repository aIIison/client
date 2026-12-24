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

			// the frame limiter: where CEngine::Frame clears the interval, with the CEngine in esi.
			signatures.frame_complete        = "84 DB 5B 74 0C 8B 0D ? ? ? ? FF 15 ? ? ? ? 0F 57 C0 F3 0F 11 46 18 5E 8B E5 5D C3";
			signatures.xref_frame_complete   = 17;
			signatures.frame_complete_length = 8;  // xorps xmm0, xmm0; movss [esi+18h], xmm0
			signatures.frame_host_register   = offsetof( os::registers_t, m_esi );
			signatures.frame_target_local    = 8;

			// the interval goes to the host frame: fld [esi+18h]; push ecx; fstp [esp]; call.
			signatures.frame_host_call      = "8B 46 08 48 83 F8 02 77 0F D9 46 18 51 D9 1C 24 E8 ? ? ? ? 83 C4 04 8B 46 0C 3B 46 08";
			signatures.xref_frame_host_call = 16;

			// the fps_max check (docs/re/latency.md): fld [ebp-8]; lea eax, [ebp-8]; push eax; push ecx;
			// mov ecx, esi; fstp [esp]; call; test al, al; jnz. CEngine::Frame keeps the time of this call
			// in two doubles, at +20h and +10h of the CEngine.
			signatures.frame_ready_call      = "D9 45 F8 8D 45 F8 50 51 8B CE D9 1C 24 E8 ? ? ? ? 84 C0 75 ? 8B 0D";
			signatures.xref_frame_ready_call = 13;
			signatures.frame_start_time      = 0x20;
			signatures.frame_current_time    = 0x10;
			signatures.float_time_export     = "Plat_FloatTime";

			// the projected shadow cache.
			signatures.shadow_manager             = "50 57 53 B9 ? ? ? ? E8 ? ? ? ? 5F 5B 5E 5D C3";
			signatures.xref_shadow_manager_object = 4;
			signatures.vmt_update_projected       = 24;
			signatures.vmt_destroy_shadow         = 17;
			signatures.shadow_remove_dirty_call   = 0x75;

			signatures.flashlight_models             = "6A 00 68 ? ? ? ? FF 15 ? ? ? ? 8B 0D ? ? ? ? 83 79 30 00 8D 86 A0 00 00 00";
			signatures.xref_flashlight_models_global = 15;

			signatures.active_shadow_depth_call          = "8D 4D EC 51 8D 95 88 F6 FF FF 52 68 00 04 00 00 50 8B CE C7 45 EC 00 00 00 00 E8 ? ? ? ? 8B 15";
			signatures.xref_active_shadow_depth_call     = 26;
			signatures.active_shadow_depth_list          = "53 8B DC 83 EC 08 83 E4 F0 83 C4 04 55 8B 6B 04 89 6C 24 04 8B EC B8 88 11 00 00";
			signatures.active_shadow_manager             = "0F B7 3A 8B 0D ? ? ? ? 69 FF 14 01 00 00 03 7E 2C";
			signatures.xref_active_shadow_manager_global = 5;

			signatures.depth_slot_capacity      = "23 75 D8 8B 81 ? ? 00 00 3B F0 7D 21 8B 91 ? ? 00 00 80 3C 32 00 75 10 8B 91 ? ? 00 00";
			signatures.xref_depth_slot_capacity = 5;

			// the flashlight buckets, a whole function.
			signatures.flashlight_bucket_flush             = "53 8B D9 80 BB B8 41 01 00 00 75 59 0F B7 83 9C 41 01 00 B9 FF FF 00 00 66 3B C1 74 48 8B 8B 90 41 01 00 56 57 0F B7 C0 8D 34 40 C1 E6 08 FF 84 31 8C 02 00 00 8D BC 31 40 02 00 00 8D 4F 30 E8 ? ? ? ? 8B CF E8 ? ? ? ? 8B 8B 90 41 01 00 0F B7 84 31 F2 02 00 00 BA FF FF 00 00 66 3B C2 75 C2 5F 5E 5B C3";
			signatures.xref_flashlight_elements_remove_all = 64;
			signatures.xref_flashlight_sort_ids_remove_all = 71;

			// xinput_throttle.
			signatures.xinput_get_state_call         = "8B 47 2C 03 C0 8D 4C C7 0C 51 53 FF 15 ? ? ? ? 85 C0 0F 84";
			signatures.xref_xinput_get_state_pointer = 13;

			// occlusion_skip.
			signatures.world_occluder_count           = "A1 ? ? ? ? 8B 50 24 8B 58 2C 89 55 D8 8B 50 3C 8B 40 28 48";
			signatures.xref_world_brush_pointer       = 1;
			signatures.occluded_renderables_call      = "8B 55 FC 52 56 50 8B CF E8 ? ? ? ? 8B 8D ? ? ? ? 8B 95";
			signatures.xref_occluded_renderables_call = 8;
			signatures.occluded_renderables           = "55 8B EC 83 EC 08 F6 05 ? ? ? ? 01 75 16 83 0D ? ? ? ? 01 68 ? ? ? ? B9 ? ? ? ? E8 ? ? ? ? 8B 0D ? ? ? ? 33 C0 39 41 30 75 09 8B 45 08 8B E5 5D C2 0C 00";

			// vgui_shadow_skip.
			signatures.vgui_screen_draw_model = "55 8B EC 51 53 56 8B F1 8D 8E ? ? 00 00 E8 ? ? ? ? 8B D8 85 DB 75 0A 5E 33 C0 5B 8B E5 5D C2 08 00 8A 8E ? ? 00 00 8B 03 8B 40 6C";
			signatures.current_view_id_store  = "8B 40 68 8D 55 0C 52 89 3D ? ? ? ? FF D0 8B 0D ? ? ? ?";
			signatures.xref_current_view_id   = 9;

			// CViewRender: its Render, and where it reads the frame count.
			signatures.view_render             = "55 8B EC 81 EC 70 01 00 00 53 56 57 8B F9 8B 0D ? ? ? ? 89 7D F4 FF 15 ? ? ? ? 33 F6 88 45 FB 84 C0 74 1A 8B 0D ? ? ? ? 6A 04 56 68 ? ? ? ? 56 68";
			signatures.vmt_view_render         = 5;
			signatures.vmt_render_view         = 6;
			signatures.vmt_update_shadow_depth = 29;
			signatures.globals_frame           = "55 8B EC 51 A1 ? ? ? ? 53 56 57 8B F9 8B 48 04 49 89 0D ? ? ? ? 8B 0D ? ? ? ? 8B 11";
			signatures.xref_globals_pointer = 5;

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

			// prevent_ehm and custom_ehm (docs/re/server_fixes.md): OnRemoveEntity up to its two counters at +0x3001c
			// and +0x30018, which go down by one. RemoveEntityAtSlot reads the CEntInfo at list + 4 + slot * 24,
			// passes ( serial << 16 ) | slot as the handle, then stores ( serial + 1 ) & 0x7fff at +4.
			signatures.entity_list_on_remove = "55 8B EC 56 8B F1 8B 4D 08 8B 01 8B 50 14 FF D2 83 78 1C 00 74 ? 83 C8 FF 01 86 ? ? ? ? 01 86";

			// frametime_uncap (docs/re/frametime.md): Host_AccumulateTime at 1x timescale, from its store
			// of the unclamped frame time on: the ceiling (0.1), the floor (0.001, whose fld is at 18),
			// then fst host_frametime at 36. that 6-byte fld becomes jmp short +0x10, from 20 to the fst,
			// so what the ceiling left on the x87 stack is stored.
			signatures.frametime_floor      = "F3 0F 11 05 ? ? ? ? DB F1 76 04 DD D8 EB 02 DD D9 DD 05 ? ? ? ? D9 C9 DB F1 76 04 DD D9 EB 02 DD D8 D9 15 ? ? ? ? D9 1D ? ? ? ? E8";
			signatures.frametime_floor_load = 18;
			signatures.xref_frametime_floor = 20;
			signatures.frametime_floor_skip = "EB 10";

			// coop_spawn_fix (docs/re/coop_spawn.md): CPortal_Player's constructor through the store of its
			// vtable and of the next field.
			signatures.portal_player_constructor    = "55 8B EC 51 53 56 57 8B F1 E8 ? ? ? ? C7 86 ? ? ? ? ? ? ? ? C7 06 ? ? ? ? C7 86";
			signatures.xref_portal_player_vtable    = 0x1a;
			signatures.player_physics_simulate_slot = 108;
			signatures.player_run_command_slot      = 453;

			// CL_PreprocessEntities from its first call of GetBaseLocalClient up to the call into the prediction. the
			// two bytes that only say which register holds the prediction are open: they differ between builds.
			// PreEntityPacketReceived's slot in the client's prediction.
			signatures.prediction_packet_slot             = 4;
			signatures.client_state_acks                  = "E8 ? ? ? ? 8D B0 ? ? ? ? E8 ? ? ? ? 8B 36 2B B0 ? ? ? ? E8 ? ? ? ? 8B B8 ? ? ? ? E8 ? ? ? ? 2B B8 ? ? ? ? 8B ? ? ? ? ? 8B ? 57 E8";
			signatures.xref_client_state_command_ack      = 7;
			signatures.xref_client_state_last_command_ack = 20;
			signatures.xref_client_state_server_tick      = 31;

			// the server plugin block (docs/re/server_plugins.md): in CServerPlugin::LoadPlugins, the read
			// of the vdf's "file" (KeyValues::GetString) and the call it goes to. that is LoadPlugin( file
			// ), a thiscall, matched from its start until it made its CPlugin.
			signatures.server_plugin_load_call      = "6A 00 68 ? ? ? ? 8B CE E8 ? ? ? ? 85 C0 74 1A 68 ? ? ? ? 68 ? ? ? ? 8B CE E8 ? ? ? ? 8B 4D FC 50 E8";
			signatures.xref_server_plugin_load_call = 39;
			signatures.server_plugin_load           = "55 8B EC 53 56 57 68 90 00 00 00 8B F1 E8 ? ? ? ? 33 FF 83 C4 04 3B C7 74 1A 89 B8 84 00 00 00 89 B8 8C 00 00 00 C6 80 80 00 00 00 00 C6 00";

			// the test's input object, from three functions of CHLClient that pass on to IInput's slots 26,
			// 27 and 28: mov ecx, [input]; mov eax, [ecx]; mov edx, [eax + slot * 4]; jmp edx.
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
