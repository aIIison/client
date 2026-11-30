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

			// shadow depth reuse (#215): CViewRender::Render (its prologue; the
			// only vtable that holds it is CViewRender's), whose slots 5, 6 and
			// 29 are Render, RenderView and UpdateShadowDepthTexture as on
			// Windows; the per-view function that stores gpGlobals->framecount
			// - 1 before SetupCurrentView. CViewSetup is ints, floats and bools
			// only, so GCC lays it out as MSVC does: the same offsets.
			signatures.view_render             = "55 89 E5 57 56 53 81 EC 9C 01 00 00 A1 ? ? ? ? 89 85 5C FE FF FF 85 C0 0F 85 ? ? ? ? C7 85 9C FE FF FF 00 00 00 00 8B 45 08";
			signatures.vmt_view_render         = 5;
			signatures.vmt_render_view         = 6;
			signatures.vmt_update_shadow_depth = 29;
			signatures.globals_frame           = "A1 ? ? ? ? 83 EC 0C 8B 40 04 83 E8 01 A3 ? ? ? ? A1 ? ? ? ? 8B 10 50 FF 52 38";
			signatures.xref_globals_pointer    = 1;
			signatures.globals_framecount      = 4;
			signatures.view_x                  = 0x00;
			signatures.view_y                  = 0x08;
			signatures.view_width              = 0x10;
			signatures.view_height             = 0x18;
			signatures.view_unscaled_x         = 0x04;
			signatures.view_unscaled_y         = 0x0c;
			signatures.view_unscaled_width     = 0x14;
			signatures.view_unscaled_height    = 0x1c;
			signatures.view_ortho              = 0x20;
			signatures.view_ortho_rect         = 0x24;
			signatures.view_ortho_rect_end     = 0x34;
			signatures.view_flags              = 0x34;
			signatures.view_fov                = 0x68;
			signatures.view_origin             = 0x70;
			signatures.view_angles             = 0x7c;
			signatures.view_near_z             = 0x88;
			signatures.view_far_z              = 0x8c;
			signatures.view_aspect_ratio       = 0x98;
			signatures.view_projection_end     = 0xbc;
			signatures.view_draw_flags         = 0x100;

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
			// shadow_cache and shadow_cull (#213), flashlight_flush (#214,
			// inlined into its three callers), frame_queue_depth (#216);
			// shadow_depth_reuse and shadow_depth_fps have their values but
			// install only with shadow_cache. partner_view_fps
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
