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

		// no_focus_sleep: the input system's interface, and the slot of its SleepUntilInput( longest sleep
		// in ms ), which the fix replaces.
		const char* input_system_interface{ };
		std::size_t sleep_until_input_slot{ };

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

		// partner_view_fps: GetSplitScreenViewPlayer, whose operands are the local slots' mask and the
		// table of remote players.
		const char*    split_view_player{ };
		std::ptrdiff_t xref_split_view_local_mask{ };
		std::ptrdiff_t xref_split_view_remote_players{ };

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

		// hold_fov (docs/re/fov.md): the client's split-screen layout update, which writes the split-screen
		// config's FOV (90 outside split screen) into cl_fov whenever the local player is created or
		// removed. MSVC inlines it twice, _add and _remove. GCC keeps one function: _add, with _remove
		// null.
		const char*    fov_layout_add{ };
		const char*    fov_layout_remove{ };
		std::ptrdiff_t fov_search_length{ };  // how far into each copy to look for the rest

		// the ConVarRef built on first use, with its name and itself as operands. of several matches, the one
		// named "cl_fov" counts.
		const char*    fov_cvar_ref{ };
		std::ptrdiff_t xref_fov_cvar_name{ };
		std::ptrdiff_t xref_fov_cvar_ref{ };

		// the SetValue( float ) through that ConVarRef: its call goes from fov_write_call to the signature's end.
		// fov_write_skip replaces the call, is as long, and leaves the stack as the call would.
		const char*    fov_write{ };
		std::ptrdiff_t xref_fov_write_ref{ };
		std::ptrdiff_t fov_write_call{ };
		const char*    fov_write_skip{ };

		// hold_viewmodel_fov (docs/re/fov.md): the same update's write of the view model's FOV (50 outside
		// split screen) into cl_viewmodelfov, found the same way in the same copies.
		const char*    viewmodel_fov_cvar_ref{ };
		std::ptrdiff_t xref_viewmodel_fov_cvar_name{ };
		std::ptrdiff_t xref_viewmodel_fov_cvar_ref{ };
		const char*    viewmodel_fov_write{ };
		std::ptrdiff_t xref_viewmodel_fov_write_ref{ };
		std::ptrdiff_t viewmodel_fov_write_call{ };
		const char*    viewmodel_fov_write_skip{ };

		// hide_coop_score (docs/re/coop_hud.md): the coop score panel's draw test,
		// CHudMultiplayerBasicInfo::ShouldDraw. it has one vtable slot, its CHudElement base's, which the
		// fix replaces.
		const char* coop_score_should_draw{ };

		// stock_cm_timer (docs/re/cm_hud.md): the challenge mode timer panel's draw test,
		// CHUDChallengeStats::ShouldDraw. it has one vtable slot, in the primary vtable (CHudElement's).
		const char* cm_stats_should_draw{ };

		// hide_sar_chat (docs/re/coop_hud.md): CHudChat's handler of the SayText2 user message, a player's
		// chat line. it has one vtable slot, which the fix replaces.
		const char* chat_say_text2{ };

		// ugc_download_guard (docs/re/steam_ugc.md): the workshop manager's update of each frame, which
		// runs every download and every query for details. and, for when that isn't found, a file request's
		// handler of a finished download. both are detoured at their prologue.
		const char* ugc_workshop_update{ };
		std::size_t ugc_workshop_update_prologue{ };
		const char* ugc_download_finished{ };
		std::size_t ugc_download_finished_prologue{ };

		// the console's help text in full (docs/re/console.md): the format "%-80s - %.80s\n" that prints a
		// description, in the engine and in vstdlib. help_format_full ("%s\n") replaces it from
		// help_format_text on.
		const char* help_format{ };
		std::size_t help_format_text{ };
		const char* help_format_full{ };

		// no_weapon_sway (docs/re/viewmodel.md): C_BaseViewModel::CalcViewModelLag, which moves the view
		// model behind the view as it turns. view_model_lag_return goes over its first bytes: a return that
		// pops what the caller pushed (12 bytes for MSVC's thiscall, none for GCC's cdecl).
		const char* view_model_lag{ };
		const char* view_model_lag_return{ };

		// no_viewmodel_shadow: CClientShadowMgr::AddShadowToReceiver( handle, renderable, receiver type ),
		// detoured while the row is on.
		const char* shadow_add_to_receiver{ };
		std::size_t shadow_add_to_receiver_prologue{ };

		// fix_viewmodel: the server's CBasePlayer::CreateViewModel( index ), which makes that view model
		// unless the player has it. its operands are the offset of the player's view model handles and the
		// server's entity list. a new view model has no model until the held weapon's SetViewModel gives it
		// one.
		const char*    player_create_view_model{ };
		std::ptrdiff_t xref_player_view_models{ };
		std::ptrdiff_t xref_server_entity_list{ };

		// send_heavy_entities (docs/re/server_fixes.md): the server's
		// CServerNetworkProperty::IsInPVS, detoured at its prologue.
		const char* network_property_in_pvs{ };
		std::size_t network_property_in_pvs_prologue{ };

		// prevent_ehm and custom_ehm (docs/re/server_fixes.md): the
		// server's CGlobalEntityList::OnRemoveEntity, in exactly one vtable
		// slot, which the fix replaces.
		const char* entity_list_on_remove{ };

		// keep_steam_logon (docs/re/server_fixes.md): the CSteam3Server helper that drops a client Steam
		// denied or kicked, detoured at its prologue.
		const char* steam_server_deny{ };
		std::size_t steam_server_deny_prologue{ };

		// the code that sets up CSteam3Client's ClientGameServerDeny_t callback, with that callback's vtable as an
		// operand, and the slot of its Run( param ).
		const char*    steam_client_deny_callback{ };
		std::ptrdiff_t xref_steam_client_deny_vtable{ };
		std::size_t    steam_callback_run_slot{ };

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

		// ss_fullscreen_active (docs/re/splitscreen.md): the client's split-screen layout,
		// ComputeSplitscreenRendererViewports( count, x, y, width, height ), detoured at its prologue. its
		// first store is of the whole screen's x, whose address comes right after the two slots' viewports.
		const char*    splitscreen_layout{ };
		std::size_t    splitscreen_layout_prologue{ };
		std::ptrdiff_t xref_splitscreen_full_rect{ };

		// crosshair_pixels (docs/re/crosshair.md): the quickinfo panel's ApplySchemeSettings, which has one
		// vtable slot, and its stores of the crosshair's sizes, whose operands are the fields' offsets.
		const char*    crosshair_apply_scheme{ };
		std::ptrdiff_t xref_crosshair_dot_gap{ };  // from the centre to each dot
		std::ptrdiff_t xref_crosshair_bracket_x{ };
		std::ptrdiff_t xref_crosshair_bracket_y{ };
		std::ptrdiff_t xref_crosshair_bracket_scale{ };

		// custom_crosshair (docs/re/crosshair.md): the quickinfo panel's helper that draws the stock
		// crosshair's dots, detoured at its prologue.
		const char* crosshair_dots{ };
		std::size_t crosshair_dots_prologue{ };

		// the server plugin block (docs/re/server_plugins.md): the call in CServerPlugin::LoadPlugins that
		// loads the plugin an addons/*.vdf names, and what it calls, CServerPlugin::LoadPlugin.
		const char*    server_plugin_load_call{ };
		std::ptrdiff_t xref_server_plugin_load_call{ };
		const char*    server_plugin_load{ };

		// no_minor_angle_decay and no_small_angle_decay (docs/re/angle_decay.md): the client's
		// C_Paint_Input::ApplyMouse, detoured at its prologue. two calls in it find the player's up vector:
		// one for the local player, one for the player's portal-local data, which holds the vector at
		// portal_local_up.
		const char*    apply_mouse{ };
		std::size_t    apply_mouse_prologue{ };
		std::ptrdiff_t apply_mouse_local_player_call{ };
		std::ptrdiff_t apply_mouse_portal_local_call{ };
		std::ptrdiff_t portal_local_up{ };

		// the arc cosine call for the pitch, in ApplyMouse. none on Linux, whose game computes it in float itself.
		const char*    apply_mouse_acos{ };
		std::ptrdiff_t xref_apply_mouse_acos{ };

		// the small fix holds the pitch only past this: SAR's rule on Windows, 0 on Linux.
		float small_angle_decay_min_pitch{ };

		// p2sr_angle_decay_test's input object: the client's IInput global, as the functions of CHLClient
		// that pass input on read it, and ApplyMouse's slot in its vtable.
		const char*    client_input{ };
		std::ptrdiff_t xref_client_input{ };
		std::size_t    apply_mouse_slot{ };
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
