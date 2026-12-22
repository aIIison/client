#pragma once

#include "game_profile.h"

#include <cstddef>

namespace p2sr::game {

	// everything fixes/ scans for: the performance fixes ported from p2boost
	// (task 2.7). the values for the running OS are in
	// fixes/signatures_windows.cpp and fixes/signatures_linux.cpp; a null
	// signature means unavailable on that OS, and whatever needs it stays
	// off. every value has a note in docs/re/fixes.md. the names and values
	// are p2boost's game_profile.h fields, carried over unchanged.
	struct fixes_signatures_t {
		// frame limiter: the CEngine::Frame tail that clears the limiter's
		// accumulated interval; the call site is xref_frame_complete into it,
		// and the clear is frame_complete_length bytes (the signature holds
		// them all). the CEngine holding that interval is in the register at
		// frame_host_register (an offset into os::registers_t: esi on Windows,
		// ebx on Linux), and frame_target_local is the target interval's local
		// below ebp.
		const char*    frame_complete{ };
		std::ptrdiff_t xref_frame_complete{ };
		std::ptrdiff_t frame_complete_length{ };
		std::ptrdiff_t frame_host_register{ };
		std::ptrdiff_t frame_target_local{ };
		// the direct call in CEngine::Frame that hands that accumulated
		// interval to the host frame as its frame time (#580); the call is
		// xref_frame_host_call into the signature. the limiter needs it to
		// take the carried overshoot back out of the frame time.
		const char*    frame_host_call{ };
		std::ptrdiff_t xref_frame_host_call{ };
		// the precise wait and Low latency's pacing (#1168): the direct call
		// in CEngine::Frame to its fps_max check (a thiscall taking the
		// accumulated interval and the address of the target local, which it
		// fills; it returns whether a frame runs), xref_frame_ready_call into
		// the signature; the CEngine field (a double in tier0's
		// Plat_FloatTime clock) that holds when CEngine::Frame last added the
		// real time to that interval: this call's time; the field it also
		// stores that time in (frame_current_time); and tier0's clock. null or
		// 0 where they aren't known; both then stay off.
		const char*    frame_ready_call{ };
		std::ptrdiff_t xref_frame_ready_call{ };
		std::ptrdiff_t frame_start_time{ };
		std::ptrdiff_t frame_current_time{ };
		const char*    float_time_export{ };

		// projected shadow cache: the xref that loads CClientShadowMgr, its
		// UpdateProjectedTexture and DestroyShadow vtable slots, and the
		// direct call inside UpdateProjectedTexture that removes the handle
		// from the dirty trees.
		const char*    shadow_manager{ };
		std::ptrdiff_t xref_shadow_manager_object{ };
		std::ptrdiff_t vmt_update_projected{ };
		std::ptrdiff_t vmt_destroy_shadow{ };
		std::ptrdiff_t shadow_remove_dirty_call{ };

		// the private r_flashlightmodels ConVar UpdateProjectedTexture reads.
		const char*    flashlight_models{ };
		std::ptrdiff_t xref_flashlight_models_global{ };

		// ComputeShadowDepthTextures' call to the active depth-list builder,
		// the builder itself, and the engine IShadowMgr global it uses.
		const char*    active_shadow_depth_call{ };
		std::ptrdiff_t xref_active_shadow_depth_call{ };
		const char*    active_shadow_depth_list{ };
		const char*    active_shadow_manager{ };
		std::ptrdiff_t xref_active_shadow_manager_global{ };

		// ComputeShadowDepthTextures' slot search (cmp against the depth-slot
		// count); the operand is that count's offset in the shadow manager.
		const char*    depth_slot_capacity{ };
		std::ptrdiff_t xref_depth_slot_capacity{ };

		// flashlight buckets: CShadowMgr::ClearAllFlashlightMaterialBuckets in
		// full and the two RemoveAll calls in it.
		const char*    flashlight_bucket_flush{ };
		std::ptrdiff_t xref_flashlight_elements_remove_all{ };
		std::ptrdiff_t xref_flashlight_sort_ids_remove_all{ };

		// where the clear is inlined (Linux): flashlight_bucket_flush is then an
		// inlined copy of the loop rather than the function, and
		// flashlight_bucket_flush_second the other one. Each site is rewritten
		// to push the shadow manager (the one-byte push opcode of the register
		// it is in), call the fix's clear and jump to the function's epilogue,
		// *_epilogue bytes from the site. Null on Windows, where the function
		// is patched at its entry.
		const char*    flashlight_bucket_flush_second{ };
		std::ptrdiff_t flashlight_bucket_flush_epilogue{ };
		std::ptrdiff_t flashlight_bucket_flush_second_epilogue{ };
		std::ptrdiff_t flashlight_bucket_flush_push{ };

		// xinput throttle: inputsystem PollXDevices' indirect XInputGetState
		// call; the operand is the stored function pointer's address.
		const char*    xinput_get_state_call{ };
		std::ptrdiff_t xref_xinput_get_state_pointer{ };

		// no_focus_sleep (#563): the input system's interface and
		// CInputSystem::SleepUntilInput( max sleep ms )'s slot in its vtable,
		// which the fix replaces.
		const char* input_system_interface{ };
		std::size_t sleep_until_input_slot{ };

		// occlusion skip: RecomputeOccluderEdgeList loading host_state's
		// worldbrush (and its numoccluders offset), and the client's only
		// call to ExtractOccludedRenderables with the callee's signature.
		const char*    world_occluder_count{ };
		std::ptrdiff_t xref_world_brush_pointer{ };
		const char*    occluded_renderables_call{ };
		std::ptrdiff_t xref_occluded_renderables_call{ };
		const char*    occluded_renderables{ };

		// vgui screen shadow skip: C_VGuiScreen::DrawModel (one vtable entry)
		// and the g_CurrentViewID store in SetupCurrentView.
		const char*    vgui_screen_draw_model{ };
		const char*    current_view_id_store{ };
		std::ptrdiff_t xref_current_view_id{ };

		// CViewRender::Render; its address is vtable slot vmt_view_render, and
		// RenderView and UpdateShadowDepthTexture are slots relative to it.
		const char*    view_render{ };
		std::ptrdiff_t vmt_view_render{ };
		std::ptrdiff_t vmt_render_view{ };
		std::ptrdiff_t vmt_update_shadow_depth{ };

		// CViewRender's per-view prologue reading gpGlobals->framecount.
		const char*    globals_frame{ };
		std::ptrdiff_t xref_globals_pointer{ };

		// partner view: GetSplitScreenViewPlayer with its local-slot mask and
		// remote-player table operands.
		const char*    split_view_player{ };
		std::ptrdiff_t xref_split_view_local_mask{ };
		std::ptrdiff_t xref_split_view_remote_players{ };

		// queued frames: CMaterialSystem's EndFrame and BeginFrame, the queued
		// render context's constructor (null where the build inlines it, and
		// the layout names CreateRenderContext's slot instead), the function
		// holding the render-data stack index and stacks (LockRenderData on
		// Windows, the render-data allocator on Linux), and CMemoryStack's
		// Init and Term.
		const char* materials_end_frame{ };
		const char* materials_begin_frame{ };
		const char* materials_queued_context_ctor{ };
		const char* materials_lock_render_data{ };
		const char* materials_memory_stack_init{ };
		const char* materials_memory_stack_term{ };

		// CMaterialSystem::ForceSingleThreaded, which a save, a load or a
		// config change calls outside EndFrame; queued frames detours it to
		// drain the ring first. the prologue is the byte count the detour moves.
		const char* materials_force_single_threaded{ };
		std::size_t materials_force_single_threaded_prologue{ };
		// IMaterialSystem::CacheUsedMaterials' vtable slot; the material cache
		// flush runs ForceSingleThreaded before it (#1462). 0: not ported.
		std::size_t materials_cache_used_slot{ };

		// the engine keeps the material system's current render context in a
		// thread-local slot it allocated from the OS; queued frames switches it
		// the way EndFrame does, and waits on a job's completion event. these
		// name the OS module and its exports for that, so the fix calls the
		// same functions the engine does without OS code in fixes/.
		// Windows: kernel32's TlsGetValue, TlsSetValue and WaitForSingleObject.
		// Linux: the dynamic linker's __tls_get_addr (tls_address_export),
		// which gives the slot's address on this thread, and tier0's
		// CThreadSyncObject::Wait (event_wait_export) and g_pMemAlloc
		// (mem_alloc_export), which frees the private context
		// CreateRenderContext allocated.
		const char* thread_module{ };
		const char* tls_get_value_export{ };
		const char* tls_set_value_export{ };
		const char* wait_for_object_export{ };
		const char* tls_address_export{ };
		const char* event_wait_export{ };
		const char* mem_alloc_export{ };

		// hold_fov (#210, docs/re/fov.md): the client's split-screen layout
		// update writes the split-screen config's FOV (90 outside split
		// screen) into cl_fov each time the local player is created or
		// removed. MSVC inlines it twice: fov_layout_add (also VGui startup,
		// screen size changes and OnSplitScreenStateChanged) and
		// fov_layout_remove; GCC keeps one function, fov_layout_add, and
		// fov_layout_remove is null. in each copy, within fov_search_length
		// bytes of its start, fov_cvar_ref is a lazy ConVarRef construction
		// (name and ref operands at the xrefs; the one named "cl_fov" counts)
		// and fov_write the SetValue( float ) call through that ref (operand
		// at xref_fov_write_ref, the call from fov_write_call to the
		// signature's end). fov_write_skip replaces that call: the same number
		// of bytes, leaving the stack as the call would.
		const char*    fov_layout_add{ };
		const char*    fov_layout_remove{ };
		std::ptrdiff_t fov_search_length{ };
		const char*    fov_cvar_ref{ };
		std::ptrdiff_t xref_fov_cvar_name{ };
		std::ptrdiff_t xref_fov_cvar_ref{ };
		const char*    fov_write{ };
		std::ptrdiff_t xref_fov_write_ref{ };
		std::ptrdiff_t fov_write_call{ };
		const char*    fov_write_skip{ };

		// hold_viewmodel_fov (#248, docs/re/fov.md): the same update's write
		// of the viewmodel FOV (50 outside split screen) into
		// cl_viewmodelfov, found the same way in the same copies and the same
		// fov_search_length: the construction named "cl_viewmodelfov" and the
		// SetValue( float ) through its ref.
		const char*    viewmodel_fov_cvar_ref{ };
		std::ptrdiff_t xref_viewmodel_fov_cvar_name{ };
		std::ptrdiff_t xref_viewmodel_fov_cvar_ref{ };
		const char*    viewmodel_fov_write{ };
		std::ptrdiff_t xref_viewmodel_fov_write_ref{ };
		std::ptrdiff_t viewmodel_fov_write_call{ };
		const char*    viewmodel_fov_write_skip{ };

		// hide_coop_score (#335, docs/re/coop_hud.md): the coop score
		// panel's draw test, CHudMultiplayerBasicInfo::ShouldDraw. it is in
		// exactly one vtable slot (its CHudElement base's), which the fix
		// replaces.
		const char* coop_score_should_draw{ };

		// stock_cm_timer (#492, docs/re/cm_hud.md): the challenge mode timer
		// panel's draw test, CHUDChallengeStats::ShouldDraw. it is in exactly
		// one vtable slot (its primary vtable, CHudElement's), which the row
		// replaces.
		const char* cm_stats_should_draw{ };

		// hide_sar_chat (#335, docs/re/coop_hud.md): CHudChat's handler of
		// the SayText2 user message, a player's chat line. it is in exactly
		// one vtable slot (CHudChat's), which the fix replaces.
		const char* chat_say_text2{ };

		// ugc_download_guard (#193, #382, docs/re/steam_ugc.md): the stock
		// game's workshop sync, detoured at a prologue. the workshop
		// manager's per-frame update, which runs its file request manager
		// (every download) and its query queue (every details query); and a
		// file request's handler of a finished download, the fallback when
		// the update isn't found.
		const char* ugc_workshop_update{ };
		std::size_t ugc_workshop_update_prologue{ };
		const char* ugc_download_finished{ };
		std::size_t ugc_download_finished_prologue{ };

		// help text in full (#1630, docs/re/console.md): the whole format
		// "%-80s - %.80s\n" a description is printed with, in the engine and
		// in vstdlib. help_format_full ("%s\n") replaces its last part, from
		// help_format_text on.
		const char* help_format{ };
		std::size_t help_format_text{ };
		const char* help_format_full{ };

		// no_weapon_sway (#546, docs/re/viewmodel.md): the client's
		// C_BaseViewModel::CalcViewModelLag, which moves the view model
		// behind the view as it turns. view_model_lag_return replaces the
		// function's first bytes while the row is on: a return that pops
		// what the caller pushed (ret 0xc on MSVC's thiscall, ret on GCC's
		// cdecl).
		const char* view_model_lag{ };
		const char* view_model_lag_return{ };

		// no_viewmodel_shadow (#546): CClientShadowMgr::AddShadowToReceiver
		// ( handle, renderable, receiver type ), detoured at its prologue
		// while the row is on.
		const char* shadow_add_to_receiver{ };
		std::size_t shadow_add_to_receiver_prologue{ };

		// fix_viewmodel (#546): the server's CBasePlayer::CreateViewModel(
		// index ), which makes the player's view model in that slot unless
		// the player already has one; the operand at
		// xref_player_view_models is the offset of the player's view model
		// handles, the one at xref_server_entity_list the server's entity
		// list it looks them up in. A new view model has no model until the
		// held weapon's CBaseCombatWeapon::SetViewModel gives it one.
		const char*    player_create_view_model{ };
		std::ptrdiff_t xref_player_view_models{ };
		std::ptrdiff_t xref_server_entity_list{ };

		// send_heavy_entities (#547, docs/re/server_fixes.md): the server's
		// CServerNetworkProperty::IsInPVS, detoured at its prologue.
		const char* network_property_in_pvs{ };
		std::size_t network_property_in_pvs_prologue{ };

		// prevent_ehm and custom_ehm (#547, docs/re/server_fixes.md): the
		// server's CGlobalEntityList::OnRemoveEntity, in exactly one vtable
		// slot, which the fix replaces.
		const char* entity_list_on_remove{ };

		// keep_steam_logon (#547, docs/re/server_fixes.md): the engine's
		// CSteam3Server helper that drops a client Steam denied or kicked
		// (detoured at its prologue), and the code that sets up
		// CSteam3Client's ClientGameServerDeny_t callback, whose vtable
		// operand is at xref_steam_client_deny_vtable; its Run( param ) slot
		// is steam_callback_run_slot.
		const char*    steam_server_deny{ };
		std::size_t    steam_server_deny_prologue{ };
		const char*    steam_client_deny_callback{ };
		std::ptrdiff_t xref_steam_client_deny_vtable{ };
		std::size_t    steam_callback_run_slot{ };

		// frametime_uncap (#579, docs/re/frametime.md): the engine's
		// Host_AccumulateTime, where it keeps the unclamped frame time and
		// then holds the frame time between 1 ms and 100 ms. the floor's load
		// is frametime_floor_load bytes into the match, and the floor's
		// operand (the address of the double 0.001: the load's on Windows,
		// the comparison's on Linux) is at xref_frametime_floor.
		// frametime_floor_skip goes over that load: a short jump past the
		// floor to the frame time's store, so the clamp keeps its ceiling
		// only.
		const char*    frametime_floor{ };
		std::size_t    frametime_floor_load{ };
		std::ptrdiff_t xref_frametime_floor{ };
		const char*    frametime_floor_skip{ };

		// coop_spawn_fix (#624, docs/re/coop_spawn.md). the server's
		// CPortal_Player constructor, whose vtable operand is at
		// xref_portal_player_vtable, and that vtable's PhysicsSimulate and
		// PlayerRunCommand slots.
		const char*    portal_player_constructor{ };
		std::ptrdiff_t xref_portal_player_vtable{ };
		std::size_t    player_physics_simulate_slot{ };
		std::size_t    player_run_command_slot{ };
		// the client's CPrediction (VClientPrediction001) slot
		// PreEntityPacketReceived, and the engine's CL_PreprocessEntities
		// call site: GetBaseLocalClient's call at its start, and the client
		// state's command_ack, last_command_ack and m_nServerTick offsets as
		// the operands at the xref_ offsets into the match.
		std::size_t    prediction_packet_slot{ };
		const char*    client_state_acks{ };
		std::ptrdiff_t xref_client_state_command_ack{ };
		std::ptrdiff_t xref_client_state_last_command_ack{ };
		std::ptrdiff_t xref_client_state_server_tick{ };

		// ss_fullscreen_active (#772, docs/re/splitscreen.md): the client's
		// split-screen layout, ComputeSplitscreenRendererViewports( count,
		// x, y, width, height ), from its start: the bytes the detour moves
		// (whole instructions, nothing relative), and its first store, of
		// the whole screen's x, whose address operand follows the two slots'
		// viewports.
		const char*    splitscreen_layout{ };
		std::size_t    splitscreen_layout_prologue{ };
		std::ptrdiff_t xref_splitscreen_full_rect{ };

		// crosshair_pixels (#773, docs/re/crosshair.md): the quickinfo panel's
		// ApplySchemeSettings (one vtable slot), and the stores of its
		// crosshair sizes, whose displacements are the fields' offsets: the
		// dots' distance from the centre, the brackets' x and y offsets and
		// the brackets' draw scale.
		const char*    crosshair_apply_scheme{ };
		std::ptrdiff_t xref_crosshair_dot_gap{ };
		std::ptrdiff_t xref_crosshair_bracket_x{ };
		std::ptrdiff_t xref_crosshair_bracket_y{ };
		std::ptrdiff_t xref_crosshair_bracket_scale{ };

		// custom_crosshair (#774, docs/re/crosshair.md): the quickinfo
		// panel's helper that draws the stock crosshair's dots, from its
		// start, and the bytes the detour moves.
		const char* crosshair_dots{ };
		std::size_t crosshair_dots_prologue{ };

		// the server plugin block (#933, docs/re/server_plugins.md): in the
		// engine's CServerPlugin::LoadPlugins, the call that loads the
		// plugin one addons/*.vdf names, xref_server_plugin_load_call into
		// the match, and that callee, CServerPlugin::LoadPlugin, from its
		// start.
		const char*    server_plugin_load_call{ };
		std::ptrdiff_t xref_server_plugin_load_call{ };
		const char*    server_plugin_load{ };

		// no_minor_angle_decay and no_small_angle_decay (#1285,
		// docs/re/angle_decay.md): the client's C_Paint_Input::ApplyMouse
		// from its entry, detoured with apply_mouse_prologue bytes moved,
		// through its two calls that find the player's up vector (the local
		// player at apply_mouse_local_player_call, its portal-local data at
		// apply_mouse_portal_local_call, the vector portal_local_up into
		// it); and in it, the pitch's arc cosine call, xref_apply_mouse_acos
		// into apply_mouse_acos (none on Linux, whose game calls acosf in
		// float itself). small_angle_decay_min_pitch: the pitch the small fix
		// holds only past (SAR's Windows rule, 0 on Linux).
		const char*    apply_mouse{ };
		std::size_t    apply_mouse_prologue{ };
		std::ptrdiff_t apply_mouse_local_player_call{ };
		std::ptrdiff_t apply_mouse_portal_local_call{ };
		std::ptrdiff_t portal_local_up{ };
		const char*    apply_mouse_acos{ };
		std::ptrdiff_t xref_apply_mouse_acos{ };
		float          small_angle_decay_min_pitch{ };
		// p2sr_angle_decay_test's input object (C_Paint_Input): the client's
		// IInput* global, read by CHLClient's input forwarders, xref_client_input
		// into client_input; ApplyMouse is its vtable's apply_mouse_slot.
		const char*    client_input{ };
		std::ptrdiff_t xref_client_input{ };
		std::size_t    apply_mouse_slot{ };
	};

	// the client: the name of the prediction interface coop_spawn_fix hooks.
	inline constexpr const char* client_prediction_interface{ "VClientPrediction001" };

	// the frame time floor Host_AccumulateTime clamps to: 1 ms, 1000 fps.
	inline constexpr double frametime_floor_seconds{ 0.001 };

	// ShadowReceiver_t SHADOW_RECEIVER_STUDIO_MODEL (the public SDK's
	// clientshadowmgr.cpp): the receiver type of every studio model, the
	// portal gun's view model among them.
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
