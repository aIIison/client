#include "fixes_signatures.h"

namespace p2sr::game {

	namespace {

		// Portal 2 on Linux (bin/linux32/engine.so, portal2/bin/linux32/
		// client.so; hashes in docs/re/fixes.md). Every value was found by
		// matching the Windows function in the stripped Linux binary, and each
		// has a note in docs/re/fixes.md ("Linux"). A field left null is a
		// fix not ported to Linux: it stays off, and the note says why.
		fixes_signatures_t portal2_linux( ) noexcept {
			fixes_signatures_t signatures{ };

			// projected shadow cache (#213), client.so: a call that passes the
			// CClientShadowMgr singleton (0x193b9c0), whose vtable (0x121b548)
			// has GCC's destructor pair, so UpdateProjectedTexture is slot 25
			// and DestroyShadow 18 (Windows 24 and 17); UpdateProjectedTexture's
			// second direct call removes the handle from the dirty trees; the
			// r_flashlightmodels read (m_pParent at 0x193c05c, the value at +0x30);
			// ComputeShadowDepthTextures' call to the active depth-list builder,
			// the builder, its load of the engine IShadowMgr global after the
			// 0x114-stride entry, and its depth-slot count. ClientShadow_t has the
			// Windows layout (276 bytes, entries at +0x2c).
			signatures.shadow_manager                    = "89 F8 0F B6 F8 89 F0 0F B6 F0 57 56 68 ? ? ? ? E8 ? ? ? ? 83 C4 10 5B 5E";
			signatures.xref_shadow_manager_object        = 13;
			signatures.vmt_update_projected              = 25;
			signatures.vmt_destroy_shadow                = 18;
			signatures.shadow_remove_dirty_call          = 0x4e;
			signatures.flashlight_models                 = "A1 ? ? ? ? 8B 0D ? ? ? ? 8B 40 30 89 85 ? ? ? ? 8B 83 A0 00 00 00 83 F8 FF";
			signatures.xref_flashlight_models_global     = 1;
			signatures.shadow_flashlight_models          = 0x30;
			signatures.active_shadow_depth_call          = "8D 85 ? ? ? ? 50 68 00 04 00 00 57 53 E8 ? ? ? ? 8B 95 ? ? ? ? 83 C4 20";
			signatures.xref_active_shadow_depth_call     = 14;
			signatures.active_shadow_depth_list          = "55 57 56 53 81 EC 98 11 00 00 8B 84 24 BC 11 00 00 8B 9C 24 B8 11 00 00 C7 00 00 00 00 00";
			signatures.active_shadow_manager             = "69 C0 14 01 00 00 03 43 2C 89 C1 89 85 ? ? ? ? A1 ? ? ? ? 0F B7 49 04";
			signatures.xref_active_shadow_manager_global = 18;
			signatures.depth_slot_capacity               = "8B 83 ? ? 00 00 83 C4 10 B9 00 00 00 00 80 BE 94 00 00 00 00 0F 44 8D ? ? ? ? 39 C1 7D ? 8B 93 ? ? 00 00";
			signatures.xref_depth_slot_capacity          = 2;
			signatures.shadow_entries                    = 0x2c;
			signatures.shadow_engine_handle              = 0x04;
			signatures.shadow_world_to_shadow            = 0x0c;
			signatures.shadow_high_priority              = 0x94;
			signatures.shadow_target_entity              = 0xa0;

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

			// not ported (docs/re/fixes.md, "Linux"): frame_limiter (#212),
			// flashlight_flush (#214,
			// inlined into its three callers), shadow_depth_reuse and
			// shadow_depth_fps (#215), frame_queue_depth (#216). partner_view_fps
			// and vgui_screen_fps are unavailable on every OS for now;
			// xinput_throttle doesn't apply (no XInput).
			return signatures;
		}

	}

	// Portal 2 on Linux.
	const fixes_signatures_t& portal2_fixes_signatures( ) noexcept {
		static const fixes_signatures_t signatures{ portal2_linux( ) };
		return signatures;
	}

}
