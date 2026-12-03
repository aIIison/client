#include "fixes_signatures.h"

#include "abi.h"

#include <cstddef>

namespace p2sr::game {

	namespace {

		// Portal 2 build 23973718 on Windows. every value is p2boost's, carried
		// over unchanged; docs/re/fixes.md has a note for each.
		fixes_signatures_t portal2_windows( ) noexcept {
			fixes_signatures_t signatures{ };
			signatures.frame_complete        = "84 DB 5B 74 0C 8B 0D ? ? ? ? FF 15 ? ? ? ? 0F 57 C0 F3 0F 11 46 18 5E 8B E5 5D C3";
			signatures.xref_frame_complete   = 17;
			signatures.frame_complete_length = 8;  // xorps xmm0, xmm0; movss [esi+18h], xmm0
			signatures.frame_host_register   = offsetof( os::registers_t, m_esi );
			signatures.frame_accumulator     = 0x18;
			signatures.frame_target_local    = 8;
			// fld [esi+18h]; push ecx; fstp [esp]; call <host frame> (#580).
			signatures.frame_host_call      = "8B 46 08 48 83 F8 02 77 0F D9 46 18 51 D9 1C 24 E8 ? ? ? ? 83 C4 04 8B 46 0C 3B 46 08";
			signatures.xref_frame_host_call = 16;

			signatures.shadow_manager             = "50 57 53 B9 ? ? ? ? E8 ? ? ? ? 5F 5B 5E 5D C3";
			signatures.xref_shadow_manager_object = 4;
			signatures.vmt_update_projected       = 24;
			signatures.vmt_destroy_shadow         = 17;
			signatures.shadow_remove_dirty_call   = 0x75;

			signatures.flashlight_models             = "6A 00 68 ? ? ? ? FF 15 ? ? ? ? 8B 0D ? ? ? ? 83 79 30 00 8D 86 A0 00 00 00";
			signatures.xref_flashlight_models_global = 15;
			signatures.shadow_flashlight_models      = 0x30;

			signatures.active_shadow_depth_call          = "8D 4D EC 51 8D 95 88 F6 FF FF 52 68 00 04 00 00 50 8B CE C7 45 EC 00 00 00 00 E8 ? ? ? ? 8B 15";
			signatures.xref_active_shadow_depth_call     = 26;
			signatures.active_shadow_depth_list          = "53 8B DC 83 EC 08 83 E4 F0 83 C4 04 55 8B 6B 04 89 6C 24 04 8B EC B8 88 11 00 00";
			signatures.active_shadow_manager             = "0F B7 3A 8B 0D ? ? ? ? 69 FF 14 01 00 00 03 7E 2C";
			signatures.xref_active_shadow_manager_global = 5;

			signatures.depth_slot_capacity      = "23 75 D8 8B 81 ? ? 00 00 3B F0 7D 21 8B 91 ? ? 00 00 80 3C 32 00 75 10 8B 91 ? ? 00 00";
			signatures.xref_depth_slot_capacity = 5;

			signatures.shadow_entries       = 0x2c;
			signatures.shadow_target_entity = 0xa0;

			signatures.flashlight_bucket_flush             = "53 8B D9 80 BB B8 41 01 00 00 75 59 0F B7 83 9C 41 01 00 B9 FF FF 00 00 66 3B C1 74 48 8B 8B 90 41 01 00 56 57 0F B7 C0 8D 34 40 C1 E6 08 FF 84 31 8C 02 00 00 8D BC 31 40 02 00 00 8D 4F 30 E8 ? ? ? ? 8B CF E8 ? ? ? ? 8B 8B 90 41 01 00 0F B7 84 31 F2 02 00 00 BA FF FF 00 00 66 3B C2 75 C2 5F 5E 5B C3";
			signatures.xref_flashlight_elements_remove_all = 64;
			signatures.xref_flashlight_sort_ids_remove_all = 71;
			signatures.shadow_flashlight_states            = 0x14190;
			signatures.shadow_flashlight_head              = 0x1419c;
			signatures.shadow_single_pass_flashlight       = 0x141b8;
			signatures.flashlight_state_size               = 0x300;
			signatures.flashlight_state_next               = 0x2f2;
			signatures.flashlight_material_buckets         = 0x240;

			signatures.xinput_get_state_call         = "8B 47 2C 03 C0 8D 4C C7 0C 51 53 FF 15 ? ? ? ? 85 C0 0F 84";
			signatures.xref_xinput_get_state_pointer = 13;

			// no_focus_sleep (#563): InputSystemVersion001's slot 33.
			signatures.input_system_interface = "InputSystemVersion001";
			signatures.sleep_until_input_slot = 33;

			signatures.world_occluder_count           = "A1 ? ? ? ? 8B 50 24 8B 58 2C 89 55 D8 8B 50 3C 8B 40 28 48";
			signatures.xref_world_brush_pointer       = 1;
			signatures.world_occluder_count_offset    = 0x28;
			signatures.occluded_renderables_call      = "8B 55 FC 52 56 50 8B CF E8 ? ? ? ? 8B 8D ? ? ? ? 8B 95";
			signatures.xref_occluded_renderables_call = 8;
			signatures.occluded_renderables           = "55 8B EC 83 EC 08 F6 05 ? ? ? ? 01 75 16 83 0D ? ? ? ? 01 68 ? ? ? ? B9 ? ? ? ? E8 ? ? ? ? 8B 0D ? ? ? ? 33 C0 39 41 30 75 09 8B 45 08 8B E5 5D C2 0C 00";

			signatures.vgui_screen_draw_model = "55 8B EC 51 53 56 8B F1 8D 8E ? ? 00 00 E8 ? ? ? ? 8B D8 85 DB 75 0A 5E 33 C0 5B 8B E5 5D C2 08 00 8A 8E ? ? 00 00 8B 03 8B 40 6C";
			signatures.current_view_id_store  = "8B 40 68 8D 55 0C 52 89 3D ? ? ? ? FF D0 8B 0D ? ? ? ?";
			signatures.xref_current_view_id   = 9;

			signatures.view_render             = "55 8B EC 81 EC 70 01 00 00 53 56 57 8B F9 8B 0D ? ? ? ? 89 7D F4 FF 15 ? ? ? ? 33 F6 88 45 FB 84 C0 74 1A 8B 0D ? ? ? ? 6A 04 56 68 ? ? ? ? 56 68";
			signatures.vmt_view_render         = 5;
			signatures.vmt_render_view         = 6;
			signatures.vmt_update_shadow_depth = 29;

			signatures.globals_frame        = "55 8B EC 51 A1 ? ? ? ? 53 56 57 8B F9 8B 48 04 49 89 0D ? ? ? ? 8B 0D ? ? ? ? 8B 11";
			signatures.xref_globals_pointer = 5;
			signatures.globals_framecount   = 4;

			signatures.view_x               = 0x00;
			signatures.view_y               = 0x08;
			signatures.view_width           = 0x10;
			signatures.view_height          = 0x18;
			signatures.view_unscaled_x      = 0x04;
			signatures.view_unscaled_y      = 0x0c;
			signatures.view_unscaled_width  = 0x14;
			signatures.view_unscaled_height = 0x1c;
			signatures.view_ortho           = 0x20;
			signatures.view_ortho_rect      = 0x24;
			signatures.view_ortho_rect_end  = 0x34;
			signatures.view_flags           = 0x34;
			signatures.view_fov             = 0x68;
			signatures.view_origin          = 0x70;
			signatures.view_angles          = 0x7c;
			signatures.view_near_z          = 0x88;
			signatures.view_far_z           = 0x8c;
			signatures.view_aspect_ratio    = 0x98;
			signatures.view_projection_end  = 0xbc;
			signatures.view_draw_flags      = 0x100;

			signatures.view_render_slots              = 4;
			signatures.view_render_slot_stride        = 0x104;
			signatures.split_view_player              = "55 8B EC 8B 45 08 8B C8 83 E1 1F BA 01 00 00 00 D3 E2 8B C8 C1 F9 05 85 14 8D ? ? ? ? 74 0B 50 E8 ? ? ? ? 83 C4 04 5D C3 8B 04 85 ? ? ? ? 5D C3";
			signatures.xref_split_view_local_mask     = 26;
			signatures.xref_split_view_remote_players = 46;

			signatures.materials_layout              = &material_system::msvc_layout;
			signatures.materials_end_frame           = "55 8B EC 83 EC 0C 56 8B F1 FF 15 ? ? ? ? 84 C0 0F 84 ? ? ? ? 8B 06 8B 90 00 02 00 00 8B CE FF D2 84 C0 0F 84";
			signatures.materials_begin_frame         = "55 8B EC 83 EC 0C 57 8B F9 FF 15 ? ? ? ? 84 C0 0F 84 ? ? ? ? 8B 07 8B 90 00 02 00 00 8B CF FF D2 84 C0 0F 85";
			signatures.materials_queued_context_ctor = "56 57 8B F1 E8 ? ? ? ? 8D 8E F0 01 00 00 C7 06 ? ? ? ? C7 46 04 ? ? ? ? E8 ? ? ? ? 0F 57 C0 33 FF F3 0F 11 86 50 02 00 00";
			signatures.materials_lock_render_data    = "55 8B EC 51 A1 ? ? ? ? 53 56 8D 34 80 8B 04 F5 ? ? ? ? 89 4D FC 8B 4D 08 8D 34 F5 ? ? ? ? 3B C8 0F 46 C8";
			signatures.materials_memory_stack_init   = "55 8B EC 8B 45 0C 83 EC 24 53 56 8B F1 8B 4D 18 83 C1 03 57 8B 7D 08 83 E1 FC C6 46 11 00 89 46 18 89 4E 1C";
			signatures.materials_memory_stack_term   = "53 56 8B F1 8B 4E 0C 33 DB 3B CB 74 ? 3B 4E 04 73 ? 8B 56 1C 4A 8B C2 F7 D0 23 C2 03 C1 3B C1 72 ? 3B 06 77 ? 89 06 38 5E 11";
			// push edi; mov edi, ecx; call [ThreadInMainThread]: 9 bytes, none relative.
			signatures.materials_force_single_threaded          = "57 8B F9 FF 15 ? ? ? ? 84 C0 75 0E 68 ? ? ? ? FF 15 ? ? ? ? 83 C4 04 8B 07 8B 50 38 8B CF FF D2 85 C0 0F 84 ? ? ? ? 8B 8F BC 2B 00 00";
			signatures.materials_force_single_threaded_prologue = 9;

			signatures.thread_module          = "kernel32.dll";
			signatures.tls_get_value_export   = "TlsGetValue";
			signatures.tls_set_value_export   = "TlsSetValue";
			signatures.wait_for_object_export = "WaitForSingleObject";

			signatures.fov_layout_add     = "55 8B EC 83 EC 2C 53 56 57 33 FF 8D 45 D4 50 89 7D D4 89 7D D8 89 7D DC 89 7D E0 89 7D E4 E8 ? ? ? ? 8B 0D ? ? ? ? 89 3D";
			signatures.fov_layout_remove  = "55 8B EC 8B 4D 08 83 EC 2C 57 33 FF 33 C0 8B FF 39 0C 85 ? ? ? ? 74 0B 40 83 F8 02 75 F1";
			signatures.fov_search_length  = 0x400;
			signatures.fov_cvar_ref       = "F6 05 ? ? ? ? 01 75 16 83 0D ? ? ? ? 01 68 ? ? ? ? B9 ? ? ? ? E8";
			signatures.xref_fov_cvar_name = 17;
			signatures.xref_fov_cvar_ref  = 22;
			signatures.fov_write          = "8B 0D ? ? ? ? 8B 11 F3 0F 10 45 F8 8B 42 08 83 C4 14 F3 0F 11 04 24 FF D0";
			signatures.xref_fov_write_ref = 2;
			signatures.fov_write_call     = 24;
			// the thiscall callee pops its float: pop eax; nop.
			signatures.fov_write_skip = "58 90";

			// the cl_viewmodelfov write right after it. the two copies build
			// its ConVarRef with different guard tests, so only the shared
			// tail (push name, mov ecx ref, call) is matched; three in each
			// copy, one named cl_viewmodelfov. the float goes into the slot
			// a push ecx made, which the callee pops: pop eax; nop again.
			signatures.viewmodel_fov_cvar_ref       = "68 ? ? ? ? B9 ? ? ? ? E8";
			signatures.xref_viewmodel_fov_cvar_name = 1;
			signatures.xref_viewmodel_fov_cvar_ref  = 6;
			signatures.viewmodel_fov_write          = "8B 0D ? ? ? ? 8B 11 F3 0F 10 45 F4 8B 42 08 51 F3 0F 11 04 24 FF D0";
			signatures.xref_viewmodel_fov_write_ref = 2;
			signatures.viewmodel_fov_write_call     = 22;
			signatures.viewmodel_fov_write_skip     = "58 90";

			// hide_coop_score (#335): the whole function; it reads two
			// interface globals (wildcarded) and returns whether to draw.
			signatures.coop_score_should_draw = "8B 0D ? ? ? ? 85 C9 74 28 8B 01 8B 90 84 00 00 00 FF D2 84 C0 74 1A 8B 0D ? ? ? ? 8B 01 8B 90 0C 01 00 00 FF D2 84 C0 75 06 B8 01 00 00 00 C3 33 C0 C3";

			// stock_cm_timer (#492, docs/re/cm_hud.md): the whole function: the
			// panel's own challenge mode test (a call), then a tail jump to
			// CHudElement's ShouldDraw.
			signatures.cm_stats_should_draw = "56 8B F1 E8 ? ? ? ? 84 C0 74 08 8B CE 5E E9 ? ? ? ? 32 C0 5E C3";

			// hide_sar_chat (#335): MsgFunc_SayText2's prologue, up to its
			// first look at the bf_read's bits left (esi is the bf_read).
			signatures.chat_say_text2     = "55 8B EC 81 EC 04 0F 00 00 53 56 8B 75 08 89 4D FC 8B 4E 14 57 83 F9 08 7C 60";
			signatures.bit_read_word      = 0x10;
			signatures.bit_read_available = 0x14;
			signatures.bit_read_next      = 0x18;
			signatures.bit_read_end       = 0x1C;

			// ugc_download_guard (#382): the workshop manager's update, whole:
			// the test of its byte at +0x144, the file request manager's
			// update (+0x110) and the tail jump to the query queue's (+0x70).
			// the first 10 bytes (push esi; mov esi, ecx; cmp byte [esi +
			// 0x144], 0) move to the trampoline, and the jnz after them keeps
			// the flags the cmp set.
			signatures.ugc_workshop_update          = "56 8B F1 80 BE 44 01 00 00 00 75 0B 8D 8E 10 01 00 00 E8 ? ? ? ? 8D 4E 70 5E E9";
			signatures.ugc_workshop_update_prologue = 10;

			// ugc_download_guard (#193, the fallback): the finished handler's frame setup,
			// its checks of the I/O failure flag and the result code, and the
			// GetUGCDetails call through ISteamRemoteStorage (slot 0x68).
			// the first 9 bytes (push ebp; mov ebp, esp; sub esp, 0x220)
			// move to the trampoline.
			signatures.ugc_download_finished          = "55 8B EC 81 EC 20 02 00 00 80 7D 0C 00 56 57 8B 7D 08 8B F1 0F 85 ? ? ? ? 83 3F 01 0F 85 ? ? ? ? A1 ? ? ? ? 53 33 DB C7 45 0C FF FF FF FF 89 5D EC 89 5D F0 3B C3 74 08 8B 48 28 89 4D FC EB 05 89 5D FC 8B CB 8B 01 8B 40 68";
			signatures.ugc_download_finished_prologue = 9;

			// no_weapon_sway (#546, docs/re/viewmodel.md): CalcViewModelLag
			// from its aligned-stack prologue through AngleVectors, the
			// gpGlobals->frametime test and the first m_vecLastFacing read
			// (+0xdbc). push ebx; mov ebx, esp becomes ret 0xc.
			signatures.view_model_lag        = "53 8B DC 83 EC 08 83 E4 F0 83 C4 04 55 8B 6B 04 89 6C 24 04 8B EC 83 EC 1C 56 6A 00 6A 00 8D 45 F4 8B F1 8B 4B 0C 50 51 E8 ? ? ? ? 8B 15 ? ? ? ? "
			                                   "F3 0F 10 42 10 83 C4 10 0F 2E 05 ? ? ? ? 9F F6 C4 44 0F 8B ? ? ? ? F3 0F 10 6D F8 F3 0F 10 75 FC F3 0F 5C AE BC 0D 00 00";
			signatures.view_model_lag_return = "C2 0C 00";

			// no_viewmodel_shadow (#546): AddShadowToReceiver's prologue and
			// its shadow lookup (the handle times the 0x114 entry size, plus
			// the shadow array at +0x2c); push ebp ... push edi, 7 bytes, move
			// to the trampoline. GetModel is the renderable's slot 8.
			signatures.shadow_add_to_receiver          = "55 8B EC 51 53 56 57 0F B7 7D 08 69 FF 14 01 00 00 03 79 2C";
			signatures.shadow_add_to_receiver_prologue = 7;
			signatures.renderable_get_model_slot       = 8;

			// fix_viewmodel (#546): CreateViewModel up to its "viewmodel"
			// entity creation; m_hViewModel's offset (0xe04) is the operand at
			// 13, the entity list's address the one at 24. m_hActiveWeapon is
			// 0x85c into the player, SetViewModel the weapons' slot 255.
			signatures.player_create_view_model   = "55 8B EC 53 8B 5D 08 57 8B F9 8B 84 9F ? ? ? ? 83 F8 FF 74 ? 8B 15 ? ? ? ? 8B C8 81 E1 FF FF 00 00 8D 0C 49 8D 4C CA 04 C1 E8 10 39 41 04 75 ? 83 39 00 75 ? "
			                                        "56 6A 01 6A FF 68";
			signatures.xref_player_view_models    = 13;
			signatures.xref_server_entity_list    = 24;
			signatures.player_active_weapon       = 0x85c;
			signatures.weapon_set_view_model_slot = 255;

			// send_heavy_entities (#547, docs/re/server_fixes.md): IsInPVS's
			// frame setup, its first look at the PVS info's second area
			// (+0x1a) and its compare against the transmit info's area count
			// (+0x2010). the first 5 bytes (push ebp; mov ebp, esp; push ecx;
			// push ebx) move to the trampoline. the property keeps its edict
			// at +0xc, as the transmit check reads it.
			signatures.network_property_in_pvs          = "55 8B EC 51 53 8B 5D 08 56 57 33 FF 89 4D FC 66 39 79 1A 75 ? 3B BB 10 20 00 00 0F 8D";
			signatures.network_property_in_pvs_prologue = 5;
			signatures.network_property_edict           = 0xC;

			// prevent_ehm and custom_ehm (#547): OnRemoveEntity up to its
			// counter updates (a call through the entity's vtable at +0x14, a
			// test of +0x1c in what it returns, and the counts at +0x3001c and
			// +0x30018 that go down by one). RemoveEntityAtSlot
			// reads the CEntInfo at list + 4 + slot * 24, passes ( serial <<
			// 16 ) | slot as the handle, then stores ( serial + 1 ) & 0x7fff
			// at +4.
			signatures.entity_list_on_remove = "55 8B EC 56 8B F1 8B 4D 08 8B 01 8B 50 14 FF D2 83 78 1C 00 74 ? 83 C8 FF 01 86 ? ? ? ? 01 86";
			signatures.entity_list_infos     = 4;
			signatures.entity_info_size      = 0x18;
			signatures.entity_info_serial    = 4;

			// keep_steam_logon (#547): CSteam3Server's deny helper's frame
			// setup up to its "Steam deny %s" warning; the first 6 bytes (push
			// ebp; mov ebp, esp; sub esp, 8) move to the trampoline. and the
			// constructor's store of CSteam3Client's ClientGameServerDeny_t
			// callback vtable (operand at +2), up to its registration as
			// callback 113 (0x71); Run( param ) is the vtable's slot 1.
			signatures.steam_server_deny             = "55 8B EC 83 EC 08 53 56 57 8B F1 E8 ? ? ? ? 8B 7D 10 83 F8 02 0F 94 C3 84 DB 74 ? 57 68";
			signatures.steam_server_deny_prologue    = 6;
			signatures.steam_client_deny_callback    = "C7 00 ? ? ? ? 89 58 0C 89 58 10 3B F3 74 ? B9 ? ? ? ? 85 C9 74 ? 6A 71";
			signatures.xref_steam_client_deny_vtable = 2;
			signatures.steam_callback_run_slot       = 1;

			// frametime_uncap (#579): Host_AccumulateTime's clamp at 1x
			// timescale, from the store of the unclamped frame time: the
			// ceiling (fld 0.1, fcomi, keep the smaller) then the floor (fld
			// 0.001 at 18, operand at 20; fxch, fcomi, keep the larger), then
			// fst host_frametime at 36. the floor's 6-byte fld becomes jmp
			// short +0x10, from 20 to that fst, so the frame time on the x87
			// stack is stored as the ceiling left it.
			signatures.frametime_floor      = "F3 0F 11 05 ? ? ? ? DB F1 76 04 DD D8 EB 02 DD D9 DD 05 ? ? ? ? D9 C9 DB F1 76 04 DD D9 EB 02 DD D8 D9 15 ? ? ? ? D9 1D ? ? ? ? E8";
			signatures.frametime_floor_load = 18;
			signatures.xref_frametime_floor = 20;
			signatures.frametime_floor_skip = "EB 10";

			// coop_spawn_fix (#624): CPortal_Player's constructor from its
			// prologue to the store of its vtable (operand at +0x1a) and the
			// next field store; the vtable's slots and the player's fields as
			// PhysicsSimulate, RunCommand and the datamaps use them.
			signatures.portal_player_constructor    = "55 8B EC 51 53 56 57 8B F1 E8 ? ? ? ? C7 86 ? ? ? ? ? ? ? ? C7 06 ? ? ? ? C7 86";
			signatures.xref_portal_player_vtable    = 0x1a;
			signatures.player_physics_simulate_slot = 108;
			signatures.player_run_command_slot      = 453;
			signatures.entity_think_slot            = 51;
			signatures.entity_next_think            = 0xa4;
			signatures.player_tick_base             = 0xed0;
			signatures.player_game_paused           = 0xed4;
			signatures.player_command_contexts      = 0xc40;
			signatures.command_context_size         = 0x24;
			signatures.command_context_commands     = 0x0c;
			signatures.command_context_count        = 0x14;
			signatures.command_context_dropped      = 0x1c;
			signatures.engine_server_net_info_slot  = 21;
			signatures.engine_server_paused_slot    = 81;
			signatures.engine_server_pause_slot     = 121;
			signatures.net_channel_latency_slot     = 10;
			signatures.net_channel_handler_slot     = 50;
			signatures.client_force_wait_tick       = 0x204;
			// CPrediction::PreEntityPacketReceived, and CL_PreprocessEntities
			// from its first GetBaseLocalClient call: lea of command_ack (+7),
			// sub of last_command_ack (+20), mov of m_nServerTick (+31), up to
			// the call into the prediction.
			signatures.prediction_packet_slot             = 4;
			signatures.client_state_acks                  = "E8 ? ? ? ? 8D B0 ? ? ? ? E8 ? ? ? ? 8B 36 2B B0 ? ? ? ? E8 ? ? ? ? 8B B8 ? ? ? ? E8 ? ? ? ? 2B B8 ? ? ? ? 8B 0D ? ? ? ? 8B 19 57 E8";
			signatures.xref_client_state_command_ack      = 7;
			signatures.xref_client_state_last_command_ack = 20;
			signatures.xref_client_state_server_tick      = 31;
			return signatures;
		}

	}

	// Portal 2 on Windows.
	const fixes_signatures_t& portal2_fixes_signatures( ) noexcept {
		static const fixes_signatures_t signatures{ portal2_windows( ) };
		return signatures;
	}

}
