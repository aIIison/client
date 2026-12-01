#include "fixes_signatures.h"

#include "abi.h"

#include <cstddef>

namespace p2sr::game {

	namespace {

		// Portal 2 on Linux (bin/linux32/engine.so, portal2/bin/linux32/
		// client.so; hashes in docs/re/fixes.md). Every value was found by
		// matching the Windows function in the stripped Linux binary, and each
		// has a note in docs/re/fixes.md ("Linux"). A field left null is a
		// fix not ported to Linux: it stays off, and the note says why.
		fixes_signatures_t portal2_linux( ) noexcept {
			fixes_signatures_t signatures{ };

			// frame limiter (#212): CEngine::Frame's clear of the accumulated
			// interval at the end of its run branch, mov dword [ebx+18h], 0,
			// then its epilogue. CEngine is in ebx here; the target interval
			// is the out-parameter local at [ebp-1Ch] the limiter check fills.
			signatures.frame_complete        = "C7 43 18 00 00 00 00 8D 65 F4 5B 5E 5F 5D C3";
			signatures.xref_frame_complete   = 0;
			signatures.frame_complete_length = 7;
			signatures.frame_host_register   = offsetof( os::registers_t, m_ebx );
			signatures.frame_accumulator     = 0x18;
			signatures.frame_target_local    = 0x1c;

			// flashlight buckets (#214): ClearAllFlashlightMaterialBuckets is
			// inlined at the end of two CShadowMgr functions (engine.so
			// 0x5317c0 and 0x531660), with the shadow manager in ebx. The first
			// signature (0x5317fb, after the 0x5317c0 function's own reset)
			// holds the two RemoveAll calls; each site runs to its function's
			// epilogue. The CShadowMgr and FlashlightInfo_t offsets match Windows.
			signatures.flashlight_bucket_flush                 = "75 58 0F B7 93 9C 41 01 00 66 83 FA FF 74 4B 8B 83 90 41 01 00 0F B7 D2 83 EC 0C 8D 34 52 C1 E6 08 01 F0 "
			                                                     "83 80 8C 02 00 00 01 8D B8 40 02 00 00 05 70 02 00 00 50 E8 ? ? ? ? 89 3C 24 E8 ? ? ? ?";
			signatures.xref_flashlight_elements_remove_all     = 55;
			signatures.xref_flashlight_sort_ids_remove_all     = 63;
			signatures.flashlight_bucket_flush_epilogue        = 0x5a;
			signatures.flashlight_bucket_flush_second          = "80 BB B8 41 01 00 00 75 55 0F B7 93 9C 41 01 00 66 83 FA FF 74 48 8D 76 00 0F B7 D2 83 EC 0C 8D 34 52 C1 E6 08 "
			                                                     "01 F0 83 80 8C 02 00 00 01 8D B8 40 02 00 00 05 70 02 00 00 50 E8 ? ? ? ? 89 3C 24 E8 ? ? ? ?";
			signatures.flashlight_bucket_flush_second_epilogue = 0x5e;
			signatures.flashlight_bucket_flush_push            = 0x53;  // push ebx
			signatures.shadow_flashlight_states                = 0x14190;
			signatures.shadow_flashlight_head                  = 0x1419c;
			signatures.shadow_single_pass_flashlight           = 0x141b8;
			signatures.flashlight_state_size                   = 0x300;
			signatures.flashlight_state_next                   = 0x2f2;
			signatures.flashlight_material_buckets             = 0x240;

			// occlusion skip: RecomputeOccluderEdgeList's load of
			// host_state.worldbrush (the -buildmodelforworld function), the
			// client's one call to ExtractOccludedRenderables (cdecl, this
			// first), and that function (the static r_occlusion ConVarRef).
			signatures.world_occluder_count           = "A1 ? ? ? ? C7 87 CC 00 00 00 00 00 00 00 C7 87 FC 00 00 00 00 00 00 00 C7 87 E0 00 00 00 00 00 00 00 C7 87 70 01 00 00 00 00 00 00 "
			                                            "C7 87 84 01 00 00 00 00 00 00 C7 87 84 02 00 00 00 00 00 00 C7 87 98 02 00 00 00 00 00 00 C7 87 AC 02 00 00 00 00 00 00 "
			                                            "8B 58 24 8B 50 2C 89 5D ? 8B 58 3C 8B 40 28";
			signatures.xref_world_brush_pointer       = 1;
			signatures.world_occluder_count_offset    = 0x28;
			signatures.occluded_renderables_call      = "8B BD ? ? ? ? 57 56 50 53 E8 ? ? ? ? 83 C4 0C FF B5 ? ? ? ? FF 75 ? 57 56 50";
			signatures.xref_occluded_renderables_call = 10;
			signatures.occluded_renderables           = "55 89 E5 57 56 53 83 EC 1C 0F B6 05 ? ? ? ? 84 C0 0F 84 ? ? ? ? A1 ? ? ? ? 8B 7D 0C 8B 40 30 85 C0 0F 84";

			// vgui screen shadow skip: the non-virtual thunk (this - 4) that is
			// C_VGuiScreen's IClientRenderable::DrawModel slot, with the start
			// of the function after it to make it unique; and the
			// CurrentViewID( ) getter's load of g_CurrentViewID, after the
			// byte getter before it (the same order as on Windows).
			signatures.vgui_screen_draw_model = "83 6C 24 04 04 E9 ? ? ? ? 8D B6 00 00 00 00 8B 44 24 04 8B 0D ? ? ? ? 8B 80 FC 0A 00 00";
			signatures.current_view_id_store  = "0F B6 05 ? ? ? ? C3 8D B4 26 00 00 00 00 90 A1 ? ? ? ? C3";
			signatures.xref_current_view_id   = 17;

			// not ported (docs/re/fixes.md, "Linux"): shadow_cache and
			// shadow_cull (#213), shadow_depth_reuse and
			// shadow_depth_fps (#215), frame_queue_depth (#216). partner_view_fps
			// and vgui_screen_fps are unavailable on every OS for now;
			// xinput_throttle doesn't apply (no XInput); hold_fov's fov_* fields:
			// #232.
			return signatures;
		}

	}

	// Portal 2 on Linux.
	const fixes_signatures_t& portal2_fixes_signatures( ) noexcept {
		static const fixes_signatures_t signatures{ portal2_linux( ) };
		return signatures;
	}

}
