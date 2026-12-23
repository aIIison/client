#include "fixes_signatures.h"

#include "abi.h"

#include <cstddef>

namespace p2sr::game {

	namespace {

		// Portal 2 on Linux: bin/linux32/engine.so, portal2/bin/linux32/client.so and others, whose hashes
		// are in docs/re/fixes.md. every value was found by matching the Windows function in the stripped
		// Linux binary, and has a note there ("Linux") or in the file named below. a null field is a fix
		// that isn't ported: it stays off, and the note says why.
		fixes_signatures_t portal2_linux( ) noexcept {
			fixes_signatures_t signatures{ };

			// clang-format off: a byte pattern stays one line.

			// the frame limiter: where CEngine::Frame clears the interval at the end of its run branch,
			// before its epilogue: mov dword [ebx+18h], 0. the CEngine is in ebx, and the target interval
			// is the local at [ebp-1Ch] that the fps_max check fills in.
			signatures.frame_complete        = "C7 43 18 00 00 00 00 8D 65 F4 5B 5E 5F 5D C3";
			signatures.xref_frame_complete   = 0;
			signatures.frame_complete_length = 7;
			signatures.frame_host_register   = offsetof( os::registers_t, m_ebx );
			signatures.frame_target_local    = 0x1c;

			// the interval goes to the host frame: push dword [ebx+18h]; call. a cdecl void( float ), as on
			// Windows.
			signatures.frame_host_call      = "83 EC 0C FF 73 18 E8 ? ? ? ? 8B 53 08 83 C4 10 E9";
			signatures.xref_frame_host_call = 6;

			// the fps_max check (docs/re/latency.md), a call of ( CEngine*, float interval, float* target
			// ), all on the stack. CEngine::Frame stores Plat_FloatTime's time at +10h and +1Ch of the
			// CEngine: GCC aligns a double to 4 bytes, so the second is at 0x1c where MSVC has it at 0x20.
			signatures.frame_ready_call      = "8D 45 E4 83 EC 04 50 83 EC 04 F3 0F 11 04 24 53 E8 ? ? ? ? 83 C4 10";
			signatures.xref_frame_ready_call = 16;
			signatures.frame_start_time      = 0x1c;
			signatures.frame_current_time    = 0x10;
			signatures.float_time_export     = "Plat_FloatTime";

			// the flashlight buckets: ClearAllFlashlightMaterialBuckets is inlined at the end of two
			// CShadowMgr functions (engine.so 0x5317c0 and 0x531660), with the shadow manager in ebx. the
			// first signature is at 0x5317fb, after that function's own reset, and holds the two RemoveAll
			// calls. the offsets in CShadowMgr and FlashlightInfo_t are the same as on Windows.
			signatures.flashlight_bucket_flush                 = "75 58 0F B7 93 9C 41 01 00 66 83 FA FF 74 4B 8B 83 90 41 01 00 0F B7 D2 83 EC 0C 8D 34 52 C1 E6 08 01 F0 "
			                                                     "83 80 8C 02 00 00 01 8D B8 40 02 00 00 05 70 02 00 00 50 E8 ? ? ? ? 89 3C 24 E8 ? ? ? ?";
			signatures.xref_flashlight_elements_remove_all     = 55;
			signatures.xref_flashlight_sort_ids_remove_all     = 63;
			signatures.flashlight_bucket_flush_epilogue        = 0x5a;
			signatures.flashlight_bucket_flush_second          = "80 BB B8 41 01 00 00 75 55 0F B7 93 9C 41 01 00 66 83 FA FF 74 48 8D 76 00 0F B7 D2 83 EC 0C 8D 34 52 C1 E6 08 "
			                                                     "01 F0 83 80 8C 02 00 00 01 8D B8 40 02 00 00 05 70 02 00 00 50 E8 ? ? ? ? 89 3C 24 E8 ? ? ? ?";
			signatures.flashlight_bucket_flush_second_epilogue = 0x5e;
			signatures.flashlight_bucket_flush_push            = 0x53;  // push ebx

			// CViewRender: Render from its prologue, which only CViewRender's vtable holds, with the same
			// slots as on Windows. then the function for each view, which stores gpGlobals->framecount - 1
			// before SetupCurrentView. CViewSetup is only ints, floats and bools, so its offsets are the
			// same too.
			signatures.view_render             = "55 89 E5 57 56 53 81 EC 9C 01 00 00 A1 ? ? ? ? 89 85 5C FE FF FF 85 C0 0F 85 ? ? ? ? C7 85 9C FE FF FF 00 00 00 00 8B 45 08";
			signatures.vmt_view_render         = 5;
			signatures.vmt_render_view         = 6;
			signatures.vmt_update_shadow_depth = 29;
			signatures.globals_frame           = "A1 ? ? ? ? 83 EC 0C 8B 40 04 83 E8 01 A3 ? ? ? ? A1 ? ? ? ? 8B 10 50 FF 52 38";
			signatures.xref_globals_pointer    = 1;

			// the projected shadow cache, client.so: a call given the CClientShadowMgr (0x193b9c0). GCC's
			// pair of destructors puts the slots of its vtable (0x121b548) one past Windows'.
			// ClientShadow_t has the Windows layout: 276 bytes, entries at +0x2c.
			signatures.shadow_manager                    = "89 F8 0F B6 F8 89 F0 0F B6 F0 57 56 68 ? ? ? ? E8 ? ? ? ? 83 C4 10 5B 5E";
			signatures.xref_shadow_manager_object        = 13;
			signatures.vmt_update_projected              = 25;
			signatures.vmt_destroy_shadow                = 18;
			signatures.shadow_remove_dirty_call          = 0x4e;

			// the read of r_flashlightmodels: its m_pParent is at 0x193c05c, the value at +0x30.
			signatures.flashlight_models                 = "A1 ? ? ? ? 8B 0D ? ? ? ? 8B 40 30 89 85 ? ? ? ? 8B 83 A0 00 00 00 83 F8 FF";
			signatures.xref_flashlight_models_global     = 1;

			// ComputeShadowDepthTextures' call of the function that builds the depth list, that function, its load of
			// the engine's IShadowMgr after the 0x114 byte entry, and the depth slots' count.
			signatures.active_shadow_depth_call          = "8D 85 ? ? ? ? 50 68 00 04 00 00 57 53 E8 ? ? ? ? 8B 95 ? ? ? ? 83 C4 20";
			signatures.xref_active_shadow_depth_call     = 14;
			signatures.active_shadow_depth_list          = "55 57 56 53 81 EC 98 11 00 00 8B 84 24 BC 11 00 00 8B 9C 24 B8 11 00 00 C7 00 00 00 00 00";
			signatures.active_shadow_manager             = "69 C0 14 01 00 00 03 43 2C 89 C1 89 85 ? ? ? ? A1 ? ? ? ? 0F B7 49 04";
			signatures.xref_active_shadow_manager_global = 18;
			signatures.depth_slot_capacity               = "8B 83 ? ? 00 00 83 C4 10 B9 00 00 00 00 80 BE 94 00 00 00 00 0F 44 8D ? ? ? ? 39 C1 7D ? 8B 93 ? ? 00 00";
			signatures.xref_depth_slot_capacity          = 2;

			// occlusion_skip: RecomputeOccluderEdgeList's load of host_state.worldbrush (the function of
			// -buildmodelforworld), the client's one call of ExtractOccludedRenderables, a cdecl given this
			// first, and that function, by its static ConVarRef of r_occlusion.
			signatures.world_occluder_count           = "A1 ? ? ? ? C7 87 CC 00 00 00 00 00 00 00 C7 87 FC 00 00 00 00 00 00 00 C7 87 E0 00 00 00 00 00 00 00 C7 87 70 01 00 00 00 00 00 00 "
			                                            "C7 87 84 01 00 00 00 00 00 00 C7 87 84 02 00 00 00 00 00 00 C7 87 98 02 00 00 00 00 00 00 C7 87 AC 02 00 00 00 00 00 00 "
			                                            "8B 58 24 8B 50 2C 89 5D ? 8B 58 3C 8B 40 28";
			signatures.xref_world_brush_pointer       = 1;
			signatures.occluded_renderables_call      = "8B BD ? ? ? ? 57 56 50 53 E8 ? ? ? ? 83 C4 0C FF B5 ? ? ? ? FF 75 ? 57 56 50";
			signatures.xref_occluded_renderables_call = 10;
			signatures.occluded_renderables           = "55 89 E5 57 56 53 83 EC 1C 0F B6 05 ? ? ? ? 84 C0 0F 84 ? ? ? ? A1 ? ? ? ? 8B 7D 0C 8B 40 30 85 C0 0F 84";

			// vgui_shadow_skip: the thunk ( this - 4 ) in C_VGuiScreen's IClientRenderable::DrawModel slot,
			// with the start of the next function, which makes it unique. then CurrentViewID( )'s load of
			// g_CurrentViewID, after the byte getter before it: the same order as on Windows.
			signatures.vgui_screen_draw_model = "83 6C 24 04 04 E9 ? ? ? ? 8D B6 00 00 00 00 8B 44 24 04 8B 0D ? ? ? ? 8B 80 FC 0A 00 00";
			signatures.current_view_id_store  = "0F B6 05 ? ? ? ? C3 8D B4 26 00 00 00 00 90 A1 ? ? ? ? C3";
			signatures.xref_current_view_id   = 17;

			// frame_queue_depth, in materialsystem.so. GCC inlines the queued context's constructor, so the
			// layout names CreateRenderContext's slot instead. relocated operands are left open.
			signatures.materials_end_frame                      = "55 89 E5 57 56 53 83 EC 2C 8B 75 08 E8 ? ? ? ? 84 C0 74 1E 8B 06 8B 80 00 02 00 00 3D ? ? ? ? 0F 85 ? ? ? ? 0F B6 86 7F 2B 00 00 84 C0";
			signatures.materials_begin_frame                    = "55 89 E5 57 56 53 83 EC 1C 8B 75 08 E8 ? ? ? ? 84 C0 74 1E 8B 06 8B 80 00 02 00 00 3D ? ? ? ? 0F 85 ? ? ? ? 0F B6 86 7F 2B 00 00 84 C0";

			// the render data's allocator reads which stack is current ( mov esi, [index] ) and the stacks
			// ( lea ecx, [eax + stacks] ).
			signatures.materials_lock_render_data               = "55 57 56 53 83 EC 0C 8B 35 ? ? ? ? 8B 54 24 24 8B 6C 24 20 89 F0 C1 E0 05 8D 88 ? ? ? ? 8B B8 ? ? ? ? 8B 59 1C";
			signatures.materials_memory_stack_init              = "55 57 56 53 83 EC 14 8B 74 24 28 8B 5C 24 3C 8B 44 24 30 C6 46 11 00 89 46 18 8D 43 03 83 E0 FC 89 46 1C";
			signatures.materials_memory_stack_term              = "53 83 EC 08 8B 5C 24 10 8B 43 0C 85 C0 74 ? 3B 43 04 72 ? 8B 15 ? ? ? ? 83 EC 08 83 E0 FC 8B 0A FF 70 FC 52 FF 51 08 C7 43 0C 00 00 00 00";

			// the detour moves push edi; push esi; push ebx; sub esp, 10h: 6 bytes, none relative.
			signatures.materials_force_single_threaded          = "57 56 53 83 EC 10 8B 74 24 20 E8 ? ? ? ? 84 C0 0F 84 ? ? ? ? 8B 06 8B 40 38 3D ? ? ? ? 0F 85 ? ? ? ? 8B 86 74 2A 00 00";
			signatures.materials_force_single_threaded_prologue = 6;
			signatures.materials_cache_used_slot                = 78;

			// the render context's thread-local slot, through the dynamic linker, and tier0's event wait
			// and allocator.
			signatures.thread_module      = "ld-linux.so.2";
			signatures.tls_address_export = "__tls_get_addr";
			signatures.event_wait_export  = "_ZN17CThreadSyncObject4WaitEj";
			signatures.mem_alloc_export   = "g_pMemAlloc";

			// hold_fov (docs/re/fov.md): client.so has the layout update as one function. of the three
			// ConVarRefs it builds, the one named "cl_fov" is used. the one for cl_viewmodelfov is 0x410
			// bytes in, so the search reaches 0x500.
			signatures.fov_layout_add     = "55 89 E5 57 56 8D 75 D4 53 83 EC 58 C7 45 D4 00 00 00 00 56 C7 45 D8 00 00 00 00 C7 45 DC 00 00 00 00 C7 45 E0 00 00 00 00 C7 45 E4 00 00 00 00 E8 ? ? ? ? A1";
			signatures.fov_search_length  = 0x500;
			signatures.fov_cvar_ref       = "83 EC 08 68 ? ? ? ? 68 ? ? ? ? E8";
			signatures.xref_fov_cvar_name = 4;
			signatures.xref_fov_cvar_ref  = 9;
			signatures.fov_write          = "A1 ? ? ? ? 83 C4 18 8B 10 FF 75 BC 50 FF 52 04";
			signatures.xref_fov_write_ref = 1;
			signatures.fov_write_call     = 14;

			// a cdecl call, whose caller pops the arguments: three nops.
			signatures.fov_write_skip     = "90 90 90";

			// hold_viewmodel_fov: the cl_viewmodelfov write right after it, built the same way and a cdecl
			// call too.
			signatures.viewmodel_fov_cvar_ref       = signatures.fov_cvar_ref;
			signatures.xref_viewmodel_fov_cvar_name = signatures.xref_fov_cvar_name;
			signatures.xref_viewmodel_fov_cvar_ref  = signatures.xref_fov_cvar_ref;
			signatures.viewmodel_fov_write          = "A1 ? ? ? ? 59 5B 8B 10 FF 75 C0 50 FF 52 04";
			signatures.xref_viewmodel_fov_write_ref = 1;
			signatures.viewmodel_fov_write_call     = 13;
			signatures.viewmodel_fov_write_skip     = "90 90 90";

			// hide_coop_score (docs/re/coop_hud.md): the whole ShouldDraw in the panel's CHudElement vtable
			// (slot 12), and the first bytes after it. GCC has the same body for the panel's own vtable
			// right before, and only the next function's start (push ebx; sub esp, 0x20) tells the two
			// apart.
			signatures.coop_score_should_draw =
			    "A1 ? ? ? ? 85 C0 74 3F 83 EC 18 8B 10 50 FF 92 88 00 00 00 83 C4 10 84 C0 75 0C 31 C0 83 C4 0C C3 8D B6 00 00 00 00 A1 ? ? ? ? 83 EC 0C 8B 10 50 FF 92 "
			    "10 01 00 00 83 C4 10 83 F0 01 83 C4 0C C3 8D 74 26 00 90 31 C0 C3 8D 74 26 00 90 53 83 EC 20";

			// stock_cm_timer (docs/re/cm_hud.md): the whole function in slot 12 of the panel's primary
			// vtable, and the first bytes after it. CHudElement is the primary base, so GCC has no second
			// copy, but another panel's ShouldDraw is the same, and only the next function's start (mov
			// eax, imm32) tells the two apart.
			signatures.cm_stats_should_draw = "53 83 EC 14 8B 5C 24 1C 53 E8 ? ? ? ? 83 C4 10 84 C0 75 0B 83 C4 08 31 C0 5B C3 8D 74 26 00 89 5C 24 10 83 C4 08 5B E9 ? ? ? ? 66 90 90 B8";

			// hide_sar_chat (docs/re/coop_hud.md): MsgFunc_SayText2 through its loads of the bf_read's next
			// word and end. the bf_read is in ebx, the second argument on the stack, and has Windows'
			// fields.
			signatures.chat_say_text2 = "55 57 56 53 81 EC 1C 1B 00 00 8B 9C 24 34 1B 00 00 8B 43 14 8B 53 10 83 F8 07 89 54 24 04 0F 8F ? ? ? ? 8B 73 1C 8B 4B 18";

			// ugc_download_guard (docs/re/steam_ugc.md): the workshop manager's update, the same function
			// as on Windows, but with the query queue at +0x74. the detour moves push ebx; sub esp, 8; mov
			// ebx, [esp + 0x10]: 8 bytes.
			signatures.ugc_workshop_update          = "53 83 EC 08 8B 5C 24 10 80 BB 44 01 00 00 00 75 12 8D 83 10 01 00 00 83 EC 0C 50 E8 ? ? ? ? 83 C4 10 83 C3 74 89 5C 24 10 83 C4 08 5B E9";
			signatures.ugc_workshop_update_prologue = 8;

			// its fallback, the handler of a finished download: the checks of the I/O failure flag and the
			// result code, then the GetUGCDetails call through ISteamRemoteStorage (+0x68). the detour
			// moves push ebp; push edi; push esi; push ebx; sub esp, 0x12c: 10 bytes.
			signatures.ugc_download_finished =
			    "55 57 56 53 81 EC 2C 01 00 00 8B 84 24 44 01 00 00 80 BC 24 48 01 00 00 00 8B 9C 24 40 01 00 00 8B 00 0F 85 ? ? ? ? 83 F8 01 0F 85 ? ? ? ? 8B 35 ? ? ? ? C7 44 "
			    "24 10 FF FF FF FF C7 44 24 14 00 00 00 00 C7 44 24 18 00 00 00 00 85 F6 74 03 8B 76 28 83 EC 04 8B 06 8D 4C 24 18 51 8D 4C 24 18 51 8D 4C 24 18 51 8D 4C 24 "
			    "18 51 FF B3 ? ? ? ? FF B3 ? ? ? ? 56 FF 50 68";
			signatures.ugc_download_finished_prologue = 10;

			// partner_view_fps: GetSplitScreenViewPlayer, the same test as on Windows. CViewRender keeps a
			// CViewSetup for each slot at +4, 0x104 apart (GetViewSetup, slot 12).
			signatures.split_view_player              = "8B 4C 24 04 B8 01 00 00 00 89 CA D3 E0 C1 FA 05 23 04 95 ? ? ? ? 75 0F 8B 04 8D ? ? ? ? C3";
			signatures.xref_split_view_local_mask     = 19;
			signatures.xref_split_view_remote_players = 28;

			// no_focus_sleep: the same slot as on Windows. it hands the wait to the launcher's SDL manager,
			// which waits for SDL events that long.
			signatures.input_system_interface = "InputSystemVersion001";
			signatures.sleep_until_input_slot = 33;

			// the console's help text in full (docs/re/console.md): "%-80s - %.80s\n", whose end becomes
			// "%s\n". it is Windows' text, not checked against the Linux binaries.
			signatures.help_format      = "25 2D 38 30 73 20 2D 20 25 2E 38 30 73 0A 00";
			signatures.help_format_text = 8;
			signatures.help_format_full = "25 73 0A 00";

			// no_weapon_sway (docs/re/viewmodel.md): CalcViewModelLag from its entry through AngleVectors,
			// the test of gpGlobals->frametime and the first read of m_vecLastFacing (+0xda0).
			// C_PredictedViewModel's override only jumps here, so this is the one copy. push esi becomes
			// ret.
			signatures.view_model_lag        = "56 53 83 EC 24 8B 74 24 30 8B 5C 24 34 6A 00 6A 00 8D 44 24 1C 50 FF 74 24 44 E8 ? ? ? ? A1 ? ? ? ? 83 C4 10 66 0F EF C9 "
			                                   "F3 0F 10 40 10 0F 2E C1 7A ? 0F 2F C1 75 ? 83 C4 24 5B 5E C3 F3 0F 10 64 24 18 F3 0F 10 74 24 14 0F 28 D4 F3 0F 10 AE A0 0D 00 00";
			signatures.view_model_lag_return = "C3";

			// no_viewmodel_shadow (docs/re/viewmodel.md): AddShadowToReceiver through its shadow lookup,
			// the handle times the 0x114 entry size in the array at +0x2c. the detour moves the 6 bytes
			// from push ebp to push ebx. GetModel is the renderable's slot 8 here too.
			signatures.shadow_add_to_receiver          = "55 89 E5 57 56 53 83 EC 44 8B 45 0C 8B 5D 08 8B 55 14 8B 75 10 89 45 C8 0F B7 C0 8B 7B 2C 89 45 D4 69 C0 14 01 00 00";
			signatures.shadow_add_to_receiver_prologue = 6;

			// fix_viewmodel (docs/re/viewmodel.md): CreateViewModel's check of the handle the player has.
			// GCC creates the entity in a helper it jumps to. the operands are the entity list and
			// m_hViewModel's offset (0xe1c). m_hActiveWeapon is 0x874 into the player, and SetViewModel is
			// the weapons' slot 256, one past Windows for GCC's two destructor slots.
			signatures.player_create_view_model = "56 8B 35 ? ? ? ? 53 8B 4C 24 0C 8B 5C 24 10 8B 84 99 ? ? ? ? 83 F8 FF 74 ? 0F B7 D0 C1 E8 10 8D 14 52 8D 14 D6 39 42 08 75 ? "
			                                      "8B 42 04 85 C0 74 ? 5B 5E C3";
			signatures.xref_player_view_models  = 19;
			signatures.xref_server_entity_list  = 3;

			// send_heavy_entities (docs/re/server_fixes.md): IsInPVS through its look at the PVS info's
			// second area (+0x1a) and the transmit info's area count (+0x2010). the edict is at +0xc, as on
			// Windows. the detour moves push ebp; push edi; push esi; push ebx; xor ebx, ebx: 6 bytes.
			signatures.network_property_in_pvs          = "55 57 56 53 31 DB 83 EC 0C 8B 74 24 20 8B 7C 24 24 66 83 7E 1A 00 8B 87 10 20 00 00 89 C2 0F 85";
			signatures.network_property_in_pvs_prologue = 6;

			// prevent_ehm and custom_ehm (docs/re/server_fixes.md): the whole OnRemoveEntity up to its two
			// counters at +0x3001c and +0x30018. the list's entries are as on Windows, and GCC passes the
			// handle through a pointer (CBaseHandle).
			signatures.entity_list_on_remove = "53 83 EC 08 8B 44 24 14 8B 5C 24 10 8B 10 8B 52 18 81 FA ? ? ? ? 75 ? 8B 40 24 85 C0 74 ? 83 AB 1C 00 03 00 01 83 AB 18 00 03 00 01";

			// keep_steam_logon (docs/re/server_fixes.md): CSteam3Server's helper up to its switch on the
			// reason. the detour moves push ebp; push edi; push esi; push ebx; sub esp, 0x2c: 7 bytes.
			signatures.steam_server_deny             = "55 57 56 53 83 EC 2C 8B 7C 24 40 8B 74 24 44 8B 5C 24 48 8B 6C 24 4C E8 ? ? ? ? 83 F8 02 74 ? 83 3D ? ? ? ? 01 7E ? 83 FB 0E 0F 87";
			signatures.steam_server_deny_prologue    = 7;

			// CSteam3Client's constructor, from its store of the ClientGameServerDeny_t callback's vtable
			// up to where it registers it as callback 113 (0x71). Run( param ) is slot 0: GCC keeps
			// overloads in the order they are declared, MSVC reverses them.
			signatures.steam_client_deny_callback    = "C7 43 5C ? ? ? ? C7 43 68 00 00 00 00 C7 43 6C 00 00 00 00 C7 43 70 00 00 00 00 85 DB 0F 84 ? ? ? ? 8D 43 5C 83 EC 08 89 5B 68 C7 43 6C ? ? ? ? 6A 71";
			signatures.xref_steam_client_deny_vtable = 3;
			signatures.steam_callback_run_slot       = 0;

			// frametime_uncap (docs/re/frametime.md): Host_AccumulateTime at 1x timescale, from the 2.0
			// ceiling of the -tools branch through the floor's comparison (comisd with the double 0.001)
			// and its load (movss of the float 0.001) to the store of the frame time. both branches jump to
			// that one load, and jmp short over it lands on the store with the frame time still in xmm0.
			signatures.frametime_floor      = "F3 0F 10 0D ? ? ? ? F3 0F 11 05 ? ? ? ? 0F 2F C8 0F 86 ? ? ? ? 66 0F EF C9 F3 0F 5A C8 66 0F 2F 0D ? ? ? ? 77 08 F3 0F 10 05 ? ? ? ? "
			                                  "F3 0F 11 05 ? ? ? ? E9";
			signatures.frametime_floor_load = 43;
			signatures.xref_frametime_floor = 37;
			signatures.frametime_floor_skip = "EB 06";

			// coop_spawn_fix (docs/re/coop_spawn.md): CPortal_Player's constructor where it stores its
			// vtable and three of its bases'. GCC inlines the bases' constructors, so this is in the middle
			// of it. the slots are one past Windows for GCC's two destructor slots.
			signatures.portal_player_constructor    = "8B 45 08 83 EC 0C C7 00 ? ? ? ? 05 DC 13 00 00 C7 80 5C FE FF FF ? ? ? ? C7 80 84 FE FF FF ? ? ? ? C7 80 8C FE FF FF ? ? ? ? C7 40 94";
			signatures.xref_portal_player_vtable    = 8;
			signatures.player_physics_simulate_slot = 109;
			signatures.player_run_command_slot      = 454;

			// CL_PreprocessEntities from its second call of GetBaseLocalClient up to the prediction's slot:
			// mov of command_ack, sub of last_command_ack, mov of m_nServerTick.
			// PreEntityPacketReceived's slot in the client's prediction.
			signatures.prediction_packet_slot             = 5;
			signatures.client_state_acks                  = "E8 ? ? ? ? 8B 98 ? ? ? ? E8 ? ? ? ? 2B 98 ? ? ? ? E8 ? ? ? ? 8B B0 ? ? ? ? E8 ? ? ? ? 8B 3D ? ? ? ? 2B B0 ? ? ? ? 8B 07 8B 68 14";
			signatures.xref_client_state_command_ack      = 7;
			signatures.xref_client_state_last_command_ack = 18;
			signatures.xref_client_state_server_tick      = 29;

			// ss_fullscreen_active (docs/re/splitscreen.md): the split-screen layout through its first
			// store of the whole screen's rect, of x. the detour moves push ebp; xor edx, edx; mov ebp,
			// esp: 5 bytes.
			signatures.splitscreen_layout          = "55 31 D2 89 E5 57 56 8D 7D D4 31 F6 53 31 DB 83 EC 3C 8B 45 0C C7 45 D4 00 00 00 00 C7 45 D8 00 00 00 00 C7 45 DC 00 00 00 00 C7 45 E0 00 00 00 00 A3 ? ? ? ? 8B 45 10";
			signatures.splitscreen_layout_prologue = 5;
			signatures.xref_splitscreen_full_rect  = 0x32;

			// crosshair_pixels (docs/re/crosshair.md): CHUDQuickInfo::ApplySchemeSettings through its
			// stores of the crosshair's sizes (10, 6, 10 and 1.0f).
			signatures.crosshair_apply_scheme       = "53 83 EC 10 8B 5C 24 18 FF 74 24 1C 53 E8 ? ? ? ? 8B 03 C7 83 ? ? ? ? 0A 00 00 00 C7 83 ? ? ? ? 06 00 00 00 C7 83 ? ? ? ? 0A 00 00 00 C7 83 ? ? ? ? 00 00 80 3F";
			signatures.xref_crosshair_dot_gap       = 0x16;
			signatures.xref_crosshair_bracket_x     = 0x20;
			signatures.xref_crosshair_bracket_y     = 0x2a;
			signatures.xref_crosshair_bracket_scale = 0x34;

			// custom_crosshair (docs/re/crosshair.md): the dots' helper( this, colour, alpha ) up to where
			// it has the screen's centre. the detour moves push ebp; push edi; push esi; push ebx; sub esp,
			// 1Ch: 7 bytes.
			signatures.crosshair_dots          = "55 57 56 53 83 EC 1C F3 0F 10 44 24 38 8B 6C 24 30 8B 7C 24 34 F3 0F 11 44 24 0C E8 ? ? ? ? 89 C2 C1 EA 1F 8D 34 02 E8";
			signatures.crosshair_dots_prologue = 7;

			// the server plugin block (docs/re/server_plugins.md): in CServerPlugin::LoadPlugins, the read
			// of the vdf's "file" (KeyValues::GetString( kv, "file", "" )) and the call it goes to. that is
			// LoadPlugin( this, file ), a cdecl, matched from its start until it made its CPlugin.
			signatures.server_plugin_load_call      = "6A 00 68 ? ? ? ? 56 E8 ? ? ? ? 83 C4 10 85 C0 74 1F 83 EC 04 68 ? ? ? ? 68 ? ? ? ? 56 E8 ? ? ? ? 5A 59 50 57 E8";
			signatures.xref_server_plugin_load_call = 43;
			signatures.server_plugin_load           = "57 56 53 83 EC 1C 8B 74 24 2C 68 90 00 00 00 E8 ? ? ? ? C7 80 84 00 00 00 00 00 00 00 89 C3 C7 80 8C 00 00 00 00 00 00 00 C6 80 80 00 00 00 00 C6 00 00";

			// no_small_angle_decay (docs/re/angle_decay.md): ApplyMouse through GetLocalPlayer( -1 ), the
			// call for the portal-local data and the read of the up vector in it. the detour moves push
			// ebp; push edi; push esi; push ebx; sub esp, 0B8h: 10 bytes. there is no apply_mouse_acos: the
			// game calls acosf there, in float.
			signatures.apply_mouse                   = "55 57 56 53 81 EC B8 00 00 00 8B B4 24 D4 00 00 00 8B AC 24 D8 00 00 00 6A FF E8 ? ? ? ? 83 C4 10 85 C0 0F 84 ? ? ? ? 83 EC 0C 89 C3 50 E8 ? ? ? ? 8B 90 C4 00 00 00";
			signatures.apply_mouse_prologue          = 10;
			signatures.apply_mouse_local_player_call = 0x1a;
			signatures.apply_mouse_portal_local_call = 0x30;
			signatures.portal_local_up               = 0xc4;

			// the test's input object, from three functions of CHLClient that pass on to IInput's slots 26,
			// 27 and 28: mov eax, [input]; mov edx, [eax]; mov [esp+4], eax; jmp [edx + slot * 4].
			signatures.client_input      = "A1 ? ? ? ? 8B 10 89 44 24 04 FF 62 68 66 90 A1 ? ? ? ? 8B 10 89 44 24 04 FF 62 6C 66 90 A1 ? ? ? ? 8B 10 89 44 24 04 FF 62 70";
			signatures.xref_client_input = 1;
			signatures.apply_mouse_slot  = 56;

			// not ported (docs/re/fixes.md, "Linux"): shadow_depth_reuse and
			// shadow_depth_fps install only with shadow_cache; xinput_throttle
			// doesn't apply (no XInput).
			// clang-format on
			return signatures;
		}

	}

	// Portal 2 on Linux.
	const fixes_signatures_t& portal2_fixes_signatures( ) noexcept {
		static const fixes_signatures_t signatures{ portal2_linux( ) };
		return signatures;
	}

}
