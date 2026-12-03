#pragma once

#include "game_profile.h"
#include "material_system.h"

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
		// them all). frame_accumulator is that float's offset in the host
		// state, which is in the register at frame_host_register (an offset
		// into os::registers_t: esi on Windows, ebx on Linux), and
		// frame_target_local the target interval's local below ebp.
		const char*    frame_complete{ };
		std::ptrdiff_t xref_frame_complete{ };
		std::ptrdiff_t frame_complete_length{ };
		std::ptrdiff_t frame_host_register{ };
		std::ptrdiff_t frame_accumulator{ };
		std::ptrdiff_t frame_target_local{ };
		// the direct call in CEngine::Frame that hands that accumulated
		// interval to the host frame as its frame time (#580); the call is
		// xref_frame_host_call into the signature. the limiter needs it to
		// take the carried overshoot back out of the frame time.
		const char*    frame_host_call{ };
		std::ptrdiff_t xref_frame_host_call{ };

		// projected shadow cache: the xref that loads CClientShadowMgr, its
		// UpdateProjectedTexture and DestroyShadow vtable slots, and the
		// direct call inside UpdateProjectedTexture that removes the handle
		// from the dirty trees.
		const char*    shadow_manager{ };
		std::ptrdiff_t xref_shadow_manager_object{ };
		std::ptrdiff_t vmt_update_projected{ };
		std::ptrdiff_t vmt_destroy_shadow{ };
		std::ptrdiff_t shadow_remove_dirty_call{ };

		// the private r_flashlightmodels ConVar UpdateProjectedTexture reads,
		// and the value's offset in it.
		const char*    flashlight_models{ };
		std::ptrdiff_t xref_flashlight_models_global{ };
		std::ptrdiff_t shadow_flashlight_models{ };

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

		// CClientShadowMgr's shadow array and the ClientShadow_t fields read.
		std::ptrdiff_t shadow_entries{ };
		std::ptrdiff_t shadow_target_entity{ };

		// flashlight buckets: CShadowMgr::ClearAllFlashlightMaterialBuckets in
		// full, the two RemoveAll calls in it, and the engine CShadowMgr and
		// FlashlightInfo_t fields it walks.
		const char*    flashlight_bucket_flush{ };
		std::ptrdiff_t xref_flashlight_elements_remove_all{ };
		std::ptrdiff_t xref_flashlight_sort_ids_remove_all{ };
		std::ptrdiff_t shadow_flashlight_states{ };
		std::ptrdiff_t shadow_flashlight_head{ };
		std::ptrdiff_t shadow_single_pass_flashlight{ };
		std::ptrdiff_t flashlight_state_size{ };
		std::ptrdiff_t flashlight_state_next{ };
		std::ptrdiff_t flashlight_material_buckets{ };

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
		// which the fix replaces. null and 0 on Linux until #565.
		const char* input_system_interface{ };
		std::size_t sleep_until_input_slot{ };

		// occlusion skip: RecomputeOccluderEdgeList loading host_state's
		// worldbrush (and its numoccluders offset), and the client's only
		// call to ExtractOccludedRenderables with the callee's signature.
		const char*    world_occluder_count{ };
		std::ptrdiff_t xref_world_brush_pointer{ };
		std::ptrdiff_t world_occluder_count_offset{ };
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
		std::ptrdiff_t globals_framecount{ };

		// CViewSetup fields: the camera, the rect and its m_nUnscaled* twins,
		// and what ComputeShadowDepthTextures writes for a light.
		std::ptrdiff_t view_x{ };
		std::ptrdiff_t view_y{ };
		std::ptrdiff_t view_width{ };
		std::ptrdiff_t view_height{ };
		std::ptrdiff_t view_unscaled_x{ };
		std::ptrdiff_t view_unscaled_y{ };
		std::ptrdiff_t view_unscaled_width{ };
		std::ptrdiff_t view_unscaled_height{ };
		std::ptrdiff_t view_ortho{ };
		std::ptrdiff_t view_ortho_rect{ };
		std::ptrdiff_t view_ortho_rect_end{ };
		std::ptrdiff_t view_flags{ };
		std::ptrdiff_t view_fov{ };
		std::ptrdiff_t view_origin{ };
		std::ptrdiff_t view_angles{ };
		std::ptrdiff_t view_near_z{ };
		std::ptrdiff_t view_far_z{ };
		std::ptrdiff_t view_aspect_ratio{ };
		std::ptrdiff_t view_projection_end{ };
		std::ptrdiff_t view_draw_flags{ };

		// partner view: CViewRender's one CViewSetup per split-screen slot, and
		// GetSplitScreenViewPlayer with its local-slot mask and remote-player
		// table operands.
		std::ptrdiff_t view_render_slots{ };
		std::ptrdiff_t view_render_slot_stride{ };
		const char*    split_view_player{ };
		std::ptrdiff_t xref_split_view_local_mask{ };
		std::ptrdiff_t xref_split_view_remote_players{ };

		// queued frames: CMaterialSystem's EndFrame and BeginFrame, the queued
		// render context's constructor (null where the build inlines it, and
		// the layout names CreateRenderContext's slot instead), the function
		// holding the render-data stack index and stacks (LockRenderData on
		// Windows, the render-data allocator on Linux), and CMemoryStack's
		// Init and Term. materials_layout is the build's layout, from
		// fixes/material_system.h.
		const material_system::layout_t* materials_layout{ };
		const char*                      materials_end_frame{ };
		const char*                      materials_begin_frame{ };
		const char*                      materials_queued_context_ctor{ };
		const char*                      materials_lock_render_data{ };
		const char*                      materials_memory_stack_init{ };
		const char*                      materials_memory_stack_term{ };

		// CMaterialSystem::ForceSingleThreaded, which a save, a load or a
		// config change calls outside EndFrame; queued frames detours it to
		// drain the ring first. the prologue is the byte count the detour moves.
		const char* materials_force_single_threaded{ };
		std::size_t materials_force_single_threaded_prologue{ };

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
		// replaces. null on Linux until #514.
		const char* cm_stats_should_draw{ };

		// hide_sar_chat (#335, docs/re/coop_hud.md): CHudChat's handler of
		// the SayText2 user message, a player's chat line. it is in exactly
		// one vtable slot (CHudChat's), which the fix replaces. the
		// handler's bf_read keeps its reading state in four fields: the
		// buffered word (its unread bits at the bottom), how many bits of it
		// are left, the next word to load, and the end of the words.
		const char*    chat_say_text2{ };
		std::ptrdiff_t bit_read_word{ };
		std::ptrdiff_t bit_read_available{ };
		std::ptrdiff_t bit_read_next{ };
		std::ptrdiff_t bit_read_end{ };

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

		// no_weapon_sway (#546, docs/re/viewmodel.md): the client's
		// C_BaseViewModel::CalcViewModelLag, which moves the view model
		// behind the view as it turns. view_model_lag_return replaces the
		// function's first bytes while the row is on: a return that pops
		// what the caller pushed (ret 0xc on MSVC's thiscall). null on Linux
		// until #552.
		const char* view_model_lag{ };
		const char* view_model_lag_return{ };

		// no_viewmodel_shadow (#546): CClientShadowMgr::AddShadowToReceiver
		// ( handle, renderable, receiver type ), detoured at its prologue
		// while the row is on, and IClientRenderable::GetModel's slot. null
		// on Linux until #552.
		const char* shadow_add_to_receiver{ };
		std::size_t shadow_add_to_receiver_prologue{ };
		std::size_t renderable_get_model_slot{ };

		// fix_viewmodel (#546): the server's CBasePlayer::CreateViewModel(
		// index ), which makes the player's view model in that slot unless
		// the player already has one; the operand at
		// xref_player_view_models is the offset of the player's view model
		// handles, the one at xref_server_entity_list the server's entity
		// list it looks them up in. A new view model has no model until the
		// held weapon's CBaseCombatWeapon::SetViewModel (virtual
		// weapon_set_view_model_slot) gives it one; the weapon's handle is
		// m_hActiveWeapon, player_active_weapon into the player. null and 0
		// on Linux until #552.
		const char*    player_create_view_model{ };
		std::ptrdiff_t xref_player_view_models{ };
		std::ptrdiff_t xref_server_entity_list{ };
		std::ptrdiff_t player_active_weapon{ };
		std::size_t    weapon_set_view_model_slot{ };

		// send_heavy_entities (#547, docs/re/server_fixes.md): the server's
		// CServerNetworkProperty::IsInPVS, detoured at its prologue, and the
		// offset in that property of its edict (m_pPev). null on Linux until
		// #556.
		const char*    network_property_in_pvs{ };
		std::size_t    network_property_in_pvs_prologue{ };
		std::ptrdiff_t network_property_edict{ };

		// prevent_ehm and custom_ehm (#547, docs/re/server_fixes.md): the
		// server's CGlobalEntityList::OnRemoveEntity, in exactly one vtable
		// slot, which the fix replaces; the list's CEntInfo array (its offset
		// in the list), the size of one entry and the serial number's offset
		// in it. null on Linux until #556.
		const char*    entity_list_on_remove{ };
		std::ptrdiff_t entity_list_infos{ };
		std::ptrdiff_t entity_info_size{ };
		std::ptrdiff_t entity_info_serial{ };

		// keep_steam_logon (#547, docs/re/server_fixes.md): the engine's
		// CSteam3Server helper that drops a client Steam denied or kicked
		// (detoured at its prologue), and the code that sets up
		// CSteam3Client's ClientGameServerDeny_t callback, whose vtable
		// operand is at xref_steam_client_deny_vtable; its Run( param ) slot
		// is steam_callback_run_slot. null on Linux until #556.
		const char*    steam_server_deny{ };
		std::size_t    steam_server_deny_prologue{ };
		const char*    steam_client_deny_callback{ };
		std::ptrdiff_t xref_steam_client_deny_vtable{ };
		std::size_t    steam_callback_run_slot{ };

		// frametime_uncap (#579, docs/re/frametime.md): the engine's
		// Host_AccumulateTime, where it keeps the unclamped frame time and
		// then holds the frame time between 1 ms and 100 ms. the floor's load
		// is frametime_floor_load bytes into the match, and its operand (the
		// address of the double 0.001) is at xref_frametime_floor.
		// frametime_floor_skip goes over that load: a short jump past the
		// floor to the frame time's store, so the clamp keeps its ceiling
		// only. null on Linux until #581.
		const char*    frametime_floor{ };
		std::size_t    frametime_floor_load{ };
		std::ptrdiff_t xref_frametime_floor{ };
		const char*    frametime_floor_skip{ };

		// coop_spawn_fix (#624, docs/re/coop_spawn.md). the server's
		// CPortal_Player constructor, whose vtable operand is at
		// xref_portal_player_vtable; that vtable's PhysicsSimulate,
		// PlayerRunCommand and Think slots, and the player's fields:
		// m_nNextThinkTick, m_nTickBase, m_bGamePaused right after it, and
		// m_CommandContext (a CUtlVector of command contexts, each
		// command_context_size bytes with its commands' m_Size, numcmds and
		// dropped packets at the offsets named). null on Linux until #630.
		const char*    portal_player_constructor{ };
		std::ptrdiff_t xref_portal_player_vtable{ };
		std::size_t    player_physics_simulate_slot{ };
		std::size_t    player_run_command_slot{ };
		std::size_t    entity_think_slot{ };
		std::ptrdiff_t entity_next_think{ };
		std::ptrdiff_t player_tick_base{ };
		std::ptrdiff_t player_game_paused{ };
		std::ptrdiff_t player_command_contexts{ };
		std::ptrdiff_t command_context_size{ };
		std::ptrdiff_t command_context_commands{ };
		std::ptrdiff_t command_context_count{ };
		std::ptrdiff_t command_context_dropped{ };
		// the engine's IVEngineServer slots GetPlayerNetInfo, IsPaused and
		// ServerPause; the net channel's GetAvgLatency and GetMsgHandler
		// slots, and m_nForceWaitForTick in the client the handler is.
		std::size_t    engine_server_net_info_slot{ };
		std::size_t    engine_server_paused_slot{ };
		std::size_t    engine_server_pause_slot{ };
		std::size_t    net_channel_latency_slot{ };
		std::size_t    net_channel_handler_slot{ };
		std::ptrdiff_t client_force_wait_tick{ };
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

	// CClientShadow entry size. compile-time because the shadow cache stores
	// one whole entry; verified through the 69 FF 14 01 00 00 imul inside
	// active_shadow_manager on Windows (docs/re/fixes.md).
	inline constexpr std::ptrdiff_t shadow_entry_size{ 0x114 };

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
