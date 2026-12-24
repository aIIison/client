#pragma once

#include "game_profile.h"

#include <cstddef>

namespace p2sr::game {

	// everything fixes/ scans for. the running OS' values are in signatures_windows.cpp and
	// signatures_linux.cpp, each with a note in docs/re/fixes.md or the file named below. a null signature
	// or a zero slot is unknown on that OS, and what needs it stays off.
	struct fixes_signatures_t {
		// the frame limiter: the end of CEngine::Frame, which clears the interval the limiter added up. the
		// clear is xref_frame_complete into the signature and frame_complete_length bytes long, all of them
		// in the signature.
		const char*    frame_complete{ };
		std::ptrdiff_t xref_frame_complete{ };
		std::ptrdiff_t frame_complete_length{ };

		// the register that holds the CEngine there, as an offset into os::registers_t, and how far below ebp the
		// target interval is.
		std::ptrdiff_t frame_host_register{ };
		std::ptrdiff_t frame_target_local{ };

		// CEngine::Frame's direct call that hands the added-up interval to the host frame as its frame
		// time. the limiter takes the overshoot it carried over back out of it there.
		const char*    frame_host_call{ };
		std::ptrdiff_t xref_frame_host_call{ };

		// the precise wait and Low latency's pacing: CEngine::Frame's direct call of its fps_max check, a
		// thiscall given the interval and the address of the target local. it fills that in, and returns
		// whether a frame runs.
		const char*    frame_ready_call{ };
		std::ptrdiff_t xref_frame_ready_call{ };

		// when CEngine::Frame last added the real time to that interval, which is the time of this call: two
		// CEngine fields hold it, as doubles on the clock of tier0's Plat_FloatTime.
		std::ptrdiff_t frame_start_time{ };
		std::ptrdiff_t frame_current_time{ };
		const char*    float_time_export{ };

		// the projected shadow cache: code that loads the CClientShadowMgr, two slots of its vtable, and
		// the direct call in UpdateProjectedTexture that takes the handle out of the dirty trees.
		const char*    shadow_manager{ };
		std::ptrdiff_t xref_shadow_manager_object{ };
		std::ptrdiff_t vmt_update_projected{ };
		std::ptrdiff_t vmt_destroy_shadow{ };
		std::ptrdiff_t shadow_remove_dirty_call{ };

		// the private r_flashlightmodels ConVar UpdateProjectedTexture reads.
		const char*    flashlight_models{ };
		std::ptrdiff_t xref_flashlight_models_global{ };

		// ComputeShadowDepthTextures' call of the function that builds the active depth list, that
		// function, and the engine's IShadowMgr global it uses.
		const char*    active_shadow_depth_call{ };
		std::ptrdiff_t xref_active_shadow_depth_call{ };
		const char*    active_shadow_depth_list{ };
		const char*    active_shadow_manager{ };
		std::ptrdiff_t xref_active_shadow_manager_global{ };

		// ComputeShadowDepthTextures' search for a free depth slot. the operand is the slot count's offset
		// in the shadow manager.
		const char*    depth_slot_capacity{ };
		std::ptrdiff_t xref_depth_slot_capacity{ };

		// the flashlight buckets: the whole of CShadowMgr::ClearAllFlashlightMaterialBuckets, and its two
		// RemoveAll calls.
		const char*    flashlight_bucket_flush{ };
		std::ptrdiff_t xref_flashlight_elements_remove_all{ };
		std::ptrdiff_t xref_flashlight_sort_ids_remove_all{ };

		// Linux has that function inlined in two places, so flashlight_bucket_flush is one copy of its loop
		// and flashlight_bucket_flush_second the other. each copy is rewritten to push the shadow manager,
		// call the fix's clear and jump to its function's epilogue. all null on Windows.
		const char*    flashlight_bucket_flush_second{ };
		std::ptrdiff_t flashlight_bucket_flush_epilogue{ };  // how far each copy's epilogue is from it
		std::ptrdiff_t flashlight_bucket_flush_second_epilogue{ };
		std::ptrdiff_t flashlight_bucket_flush_push{ };  // the one-byte push of the manager's register

		// xinput_throttle: the input system's indirect XInputGetState call in PollXDevices. the operand is
		// where the function's pointer is stored.
		const char*    xinput_get_state_call{ };
		std::ptrdiff_t xref_xinput_get_state_pointer{ };

		// occlusion_skip: RecomputeOccluderEdgeList loading host_state's worldbrush, and with it the offset
		// of its numoccluders. then the client's only call of ExtractOccludedRenderables, and that
		// function.
		const char*    world_occluder_count{ };
		std::ptrdiff_t xref_world_brush_pointer{ };
		const char*    occluded_renderables_call{ };
		std::ptrdiff_t xref_occluded_renderables_call{ };
		const char*    occluded_renderables{ };

		// vgui_shadow_skip: C_VGuiScreen::DrawModel, which has one vtable entry, and SetupCurrentView's
		// store of g_CurrentViewID.
		const char*    vgui_screen_draw_model{ };
		const char*    current_view_id_store{ };
		std::ptrdiff_t xref_current_view_id{ };

		// CViewRender::Render, which finds the vtable: it is slot vmt_view_render of it. RenderView and
		// UpdateShadowDepthTexture are other slots of the same one.
		const char*    view_render{ };
		std::ptrdiff_t vmt_view_render{ };
		std::ptrdiff_t vmt_render_view{ };
		std::ptrdiff_t vmt_update_shadow_depth{ };

		// where CViewRender reads gpGlobals->framecount before each view.
		const char*    globals_frame{ };
		std::ptrdiff_t xref_globals_pointer{ };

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

		// prevent_ehm and custom_ehm (docs/re/server_fixes.md): the
		// server's CGlobalEntityList::OnRemoveEntity, in exactly one vtable
		// slot, which the fix replaces.
		const char* entity_list_on_remove{ };

		// frametime_uncap (docs/re/frametime.md): Host_AccumulateTime, where it holds the frame time
		// between 1 ms and 100 ms. frametime_floor_skip goes over the code that loads the 1 ms: a short
		// jump to where the frame time is stored, so only the ceiling stays.
		const char*    frametime_floor{ };
		std::size_t    frametime_floor_load{ };
		std::ptrdiff_t xref_frametime_floor{ };  // the double 0.001: the load's operand, or on Linux the comparison's
		const char*    frametime_floor_skip{ };

		// coop_spawn_fix (docs/re/coop_spawn.md): the server's CPortal_Player constructor, with the class's
		// vtable as an operand, and two slots of that vtable.
		const char*    portal_player_constructor{ };
		std::ptrdiff_t xref_portal_player_vtable{ };
		std::size_t    player_physics_simulate_slot{ };
		std::size_t    player_run_command_slot{ };

		// the slot of PreEntityPacketReceived in the client's prediction. then the engine's
		// CL_PreprocessEntities, from a call of GetBaseLocalClient on, whose operands are the offsets of
		// three fields of the client state.
		std::size_t    prediction_packet_slot{ };
		const char*    client_state_acks{ };
		std::ptrdiff_t xref_client_state_command_ack{ };
		std::ptrdiff_t xref_client_state_last_command_ack{ };
		std::ptrdiff_t xref_client_state_server_tick{ };

		// the server plugin block (docs/re/server_plugins.md): the call in CServerPlugin::LoadPlugins that
		// loads the plugin an addons/*.vdf names, and what it calls, CServerPlugin::LoadPlugin.
		const char*    server_plugin_load_call{ };
		std::ptrdiff_t xref_server_plugin_load_call{ };
		const char*    server_plugin_load{ };
	};

	// the client: the name of the prediction interface coop_spawn_fix hooks.
	inline constexpr const char* client_prediction_interface{ "VClientPrediction001" };

	// the frame time floor Host_AccumulateTime clamps to: 1 ms, 1000 fps.
	inline constexpr double frametime_floor_seconds{ 0.001 };

	// the shadow receiver type of every studio model, the portal gun's view model among them
	// (SHADOW_RECEIVER_STUDIO_MODEL in the public SDK's clientshadowmgr.cpp).
	inline constexpr int shadow_receiver_studio_model{ 2 };

	// the portal gun's view model, as the engine names the model.
	inline constexpr const char* portal_gun_view_model{ "models/weapons/v_portalgun.mdl" };

	// view_id_t VIEW_SHADOW_DEPTH_TEXTURE, set by CShadowDepthView::Draw.
	inline constexpr int view_shadow_depth_texture{ 7 };

	// Portal 2's values for the running OS.
	const fixes_signatures_t& portal2_fixes_signatures( ) noexcept;

	// the active game's fixes signatures; null before game::detect succeeds.
	inline const fixes_signatures_t* fixes( ) noexcept {
		const profile_t* profile = active( );
		return profile ? profile->fixes : nullptr;
	}
}
