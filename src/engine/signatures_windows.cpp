#include "engine_signatures.h"
#include "interfaces/material_system.h"

namespace p2sr::game {

	namespace {

		// Portal 2 build 23973718 on Windows.
		engine_signatures_t portal2_windows( ) noexcept {
			engine_signatures_t signatures{ };

			// clang-format off: a byte pattern stays one line.

			signatures.engine_module           = "engine.dll";
			signatures.input_system_module     = "inputsystem.dll";
			signatures.client_module           = "client.dll";
			signatures.material_system_module  = "materialsystem.dll";
			signatures.surface_module          = "vguimatsurface.dll";
			signatures.vgui_module             = "vgui2.dll";
			signatures.shader_api_module       = "shaderapivk.dll";
			signatures.dxvk_d3d9_module        = "dxvk_d3d9.dll";
			signatures.vulkan_module           = "vulkan-1.dll";
			signatures.vstdlib_module          = "vstdlib.dll";
			signatures.tier0_module            = "tier0.dll";
			signatures.file_system_module      = "filesystem_stdio.dll";
			signatures.steam_api_module        = "steam_api.dll";
			signatures.con_color_msg_export    = "?ConColorMsg@@YAXABVColor@@PBDZZ";
			signatures.client_path             = "portal2/bin/client.dll";
			signatures.dxvk_device             = "53 8B CE E8 ? ? ? ? 68 ? ? ? ? 8B CE 89 1D ? ? ? ? E8 ? ? ? ? 8B 55 08";
			signatures.xref_dxvk_device_global = 17;

			// the engine bridge; every value has a note in docs/re/engine_events.md.
			signatures.server_module = "server.dll";

			signatures.client_state_disconnect                    = "55 8B EC 53 8B 5D 08 56 53 8B F1 E8 ? ? ? ? 80 7E 14 00 0F 85 ? ? ? ? F6 05 ? ? ? ? 01 75 ? 83 0D ? ? ? ? 01 68 ? ? ? ? B9 ? ? ? ? E8 ? ? ? ? 8B 0D ? ? ? ? 8B 01 8B 50 04 6A 00 FF D2 8B 0D ? ? ? ? 8B 01 8B 50 40 FF D2 8B 0D ? ? ? ? 8B 01 8B 50 1C FF D2";
			signatures.xref_client_state_disconnect_demo_recorder = 87;
			signatures.demo_recorder_get_recording_tick_slot      = 1;
			signatures.demo_recorder_start_recording_slot         = 2;
			signatures.demo_recorder_set_signon_state_slot        = 3;
			signatures.demo_recorder_is_recording_slot            = 4;
			signatures.demo_recorder_stop_recording_slot          = 7;
			signatures.demo_recorder_record_custom_data_slot      = 14;

			// the demo player: docs/re/demo_playback.md, "Starting a demo aligned".
			signatures.xref_client_state_disconnect_demo_player = 74;
			signatures.demo_player_is_skipping_slot             = 9;
			signatures.demo_console_command                     = "68 FE 04 00 00 68 ? ? ? ? 8D 4D 90 E8 ? ? ? ? 8D 4F 04 E8 ? ? ? ? 8B 0D";
			signatures.xref_demo_console_command                = 21;

			// "A demo's own end": the slot's client state, in the loop that disconnects each split-screen slot
			// at dem_stop.
			signatures.demo_stop      = "56 68 F6 04 00 00 68 ? ? ? ? 8D 4D A0 E8 ? ? ? ? E8";
			signatures.xref_demo_stop = 19;

			// the alias list: docs/re/console.md, "Aliases".
			signatures.alias_command   = "55 8B EC 81 EC 04 04 00 00 53 8B 5D 08 56 57 8B 3B 83 FF 01 75 ? 8B 3D ? ? ? ? 68 ? ? ? ? FF D7 8B 35";
			signatures.xref_alias_list = 37;

			// the config writer: docs/re/loads.md, "The config writer".
			signatures.write_configuration          = "55 8B EC 81 EC 4C 01 00 00 56 8B 75 0C 85 F6 75 05 BE";
			signatures.write_configuration_prologue = 9;

			signatures.client_hud_update              = "55 8B EC 83 EC 24 A1 ? ? ? ? F3 0F 10 40 10 53 56";
			signatures.xref_client_hud_update_globals = 7;

			// the stock crosshair: docs/re/crosshair.md, "When the game draws its crosshair".
			signatures.crosshair_should_draw = "57 8B F9 83 BF ? ? ? ? 00 74 ? 83 BF ? ? ? ? 00 74 ? 83 BF ? ? ? ? 00 74 ? 83 BF ? ? ? ? 00 74 ? E8 ? ? ? ? 8B 10 8B C8 8B 42 70 "
			                                   "FF D0 84 C0 75 04 32 C0 5F C3 56 6A FF E8";

			signatures.start_single_player           = "57 50 8D 8E ? ? ? ? E8 ? ? ? ? 50 E8 ? ? ? ? 8B C8 E8 ? ? ? ? 5B 5F 5E 8B E5 5D C3";
			signatures.xref_start_single_player_ui   = 14;
			signatures.xref_start_single_player_play = 21;

			signatures.accept_input          = "55 8B EC A1 ? ? ? ? 81 EC 44 01 00 00 83 78 30 00 53 8B 5D 10 56 57 8B F1 0F 84";
			signatures.accept_input_prologue = 8;

			// variant_t by value (ret 0x24); GetBaseEntity is IServerUnknown slot 5.
			signatures.accept_input_variant_by_pointer     = false;
			signatures.server_unknown_get_base_entity_slot = 5;
			signatures.base_entity_teleport_slot           = 113;
			signatures.base_entity_think_slot              = 51;
			signatures.weapon_set_view_model_slot          = 255;
			signatures.net_channel_get_msg_handler_slot    = 50;
			signatures.client_state_command_ack            = 0x4a0c;
			signatures.client_state_last_command_ack       = 0x4a04;
			signatures.client_state_server_tick            = 0xc4;

			// an online guest: docs/re/savestates_online.md, "The offsets and their checks".
			signatures.online_guest.m_counters                = 0x8;
			signatures.online_guest.m_counter_bytes           = 0x18;
			signatures.online_guest.m_stream_bits             = 0x2c;
			signatures.online_guest.m_waiting_messages        = 0xcc;
			signatures.online_guest.m_waiting_files           = 0xe0;
			signatures.online_guest.m_received_messages       = 0x1f0;
			signatures.online_guest.m_received_files          = 0x320;
			signatures.online_guest.m_sub_channels            = 0x348;
			signatures.online_guest.m_sub_channel_size        = 0x1c;
			signatures.online_guest.m_sub_channel_count       = 8;
			signatures.online_guest.m_sub_channel_state       = 0x14;
			signatures.online_guest.m_connect_time            = 0xa8;
			signatures.online_guest.m_client_handler          = 0x4;
			signatures.online_guest.m_client_channel          = 0xe0;
			signatures.online_guest.m_client_confirmed_tick   = 0xe8;
			signatures.online_guest.m_client_tables_tick      = 0xec;
			signatures.online_guest.m_client_full_update_tick = 0x208;
			signatures.online_guest_checks                    = {
                "C7 46 08 01 00 00 00 89 5E 0C 89 5E 10 89 5E 14 89 5E 18 89 9E",
                "B8 01 00 00 00 01 41 08 01 41 1C C3",
                "83 79 2C 00 7F ? 83 B9 CC 00 00 00 00 7F ? 83 B9 E0 00 00 00 00 7F",
                "69 C0 30 01 00 00 56 57 8B F9 83 BC 38 F0 01 00 00 00",
                "8D 8F 48 03 00 00 8D 64 24 00 83 79 14 01 8B D9 89 5D ? 74 ? 40 83 C1 1C 83 F8 08 7C",
                "55 8B EC 51 DD 05 ? ? ? ? DC A1 A8 00 00 00",
                "83 CB FF 3B FB 75 ? 8B 8E E0 00 00 00 8B 01 8B 90 F0 00 00 00 FF D2 84 C0 75 ? 68 ? ? ? ? FF 15 ? ? ? ? 83 C4 04 68 ? ? ? ? 8B CE 89 9E E8 00 00 00 89 9E 08 02 00 00",
                "8B 81 EC 00 00 00 8B 91 E4 00 00 00 8B 89 E8 00 00 00 3B D0 0F 4F C2 3B C8 7E 02 8B C1 C3",
            };
			signatures.acknowledged_framecount      = "55 8B EC 51 56 57 8B 7D 08 8B F1 3B BE E8 00 00 00 74 ? 8B 0D";
			signatures.acknowledged_framecount_slot = 4;

			signatures.portal_placement          = "55 8B EC 83 EC 0C 53 56 57 8B F1 8D 45 F4 50 8D 9E 3C 05 00 00 53 E8 ? ? ? ? 8B 86 48 05 00 00 83 C4 08 83 F8 04";
			signatures.portal_placement_prologue = 7;

			signatures.coop_start          = "55 8B EC 51 A1 ? ? ? ? 53 BB 01 00 00 00 89 4D FC 39 58 14 0F 8C";
			signatures.coop_start_prologue = 9;

			signatures.cm_end_touch               = "55 8B EC 83 EC 0C 56 57 8B 7D 08 8B 07 8B 90 54 01 00 00 8B F1 8B CF FF D2 84 C0 0F 84 ? ? ? ? 80 BE ? ? ? ? 00";
			signatures.xref_cm_end_touch_sad_horn = 35;

			signatures.update_seconds_taken              = "55 8B EC 83 EC 54 A1 ? ? ? ? F3 0F 10 40 0C 56 8B F1 F3 0F 10 8E ? ? ? ? F3 0F 5C 86";
			signatures.xref_update_seconds_taken_seconds = 23;

			// a player's commands: docs/re/input_hud.md.
			signatures.player_process_usercmds          = "55 8B EC 83 EC 10 53 56 8B D9 8B 83 ? ? ? ? 57 50 8D 8B ? ? ? ? E8 ? ? ? ? 8B 93 ? ? ? ? 8D 0C C0 8B 45 10 8D 34 8A 8D 48 FF";
			signatures.player_process_usercmds_prologue = 6;

			// a coop guest: docs/re/coop.md.
			signatures.model_info_get_model_index_slot = 2;
			signatures.model_info_get_model_name_slot  = 3;
			signatures.scoreboard_message_type         = 60;

			// the ghost's player model: docs/re/ghost.md, "The player model".
			signatures.temp_models                        = "83 79 14 01 8B 0D ? ? ? ? F3 0F 59 CB F3 0F 59 D3 7E 6A";
			signatures.xref_temp_models_global            = 6;
			signatures.temp_models_spawn_slot             = 11;
			signatures.temp_model_die                     = 0xdd0;
			signatures.client_unknown_alpha_property_slot = 9;
			signatures.pose_entity                        = "8B CE E8 ? ? ? ? 8B 07 8B 50 08 8B CF FF D2 50 8B CE E8 ? ? ? ? 8D 86 ? ? ? ? 50 8B CE E8 ? ? ? ? 68 ? ? ? ? 8B CE E8 ? ? ? ? 83 F8 FF 75 02 33 C0 50 8B CE E8 ? ? ? ? 0F 57 C0 51 8B CE F3 0F 11 04 24 E8 ? ? ? ?";
			signatures.xref_pose_entity_set_origin        = 2;
			signatures.xref_pose_entity_set_angles        = 19;
			signatures.xref_pose_entity_lookup_sequence   = 45;
			signatures.xref_pose_entity_set_sequence      = 60;
			signatures.xref_pose_entity_set_cycle         = 76;
			signatures.temp_model_renderable              = 4;
			signatures.renderable_slots                   = 45;
			signatures.renderable_vtable_prefix           = 1;
			signatures.renderable_draw_model_slot         = 9;
			signatures.renderable_model_renderable_slot   = 44;

			signatures.entity_class_name      = 0x60;
			signatures.entity_flags           = 0xcc;
			signatures.entity_target_name     = 0xd0;
			signatures.entity_abs_velocity    = 0x16c;
			signatures.entity_abs_origin      = 0x1cc;
			signatures.player_life_state      = 0x229;
			signatures.player_last_command    = 0xe0c;
			signatures.entity_next_think      = 0xa4;
			signatures.player_active_weapon   = 0x85c;
			signatures.player_view_model      = 0xe04;
			signatures.player_tick_base       = 0xed0;
			signatures.player_game_paused     = 0xed4;
			signatures.player_command_context = 0xc40;
			signatures.player_portals_placed  = 0x1644;
			signatures.portal_is_secondary    = 0x504;
			signatures.portal_placed_position = 0x530;

			// the gel on a surface: docs/re/paint.md.
			signatures.engine_server_sphere_trace_paint_surface_slot = 131;

			// a box moved through the world: docs/re/traces.md.
			signatures.engine_trace_trace_ray_slot        = 5;
			signatures.handle_entity_get_ref_ehandle_slot = 2;

			// the map triggers' entity fields: docs/re/map_triggers.md.
			signatures.base_entity_get_data_desc_map_slot = 11;
			signatures.entity_abs_angles                  = 0x1d8;
			signatures.entity_collision_mins              = 0xe8 + 0x8;
			signatures.entity_collision_maxs              = 0xe8 + 0x14;

			// placing a player (docs/re/map_triggers.md).
			signatures.base_entity_set_abs_origin   = "55 8B EC 83 EC 3C 56 57 8B F1 E8 ? ? ? ? 8B 7D";
			signatures.base_entity_set_abs_velocity = "55 8B EC 83 EC 18 56 57 8B 7D ? F3 0F 10 07";

			// the server's global states (docs/re/coop.md).
			signatures.global_entity_get_index   = "55 8B EC 51 8B 45 08 50 8D 4D FC 51 B9 ? ? ? ? E8 ? ? ? ? 66 8B 55 FC B8 FF FF 00 00 66 3B D0 74 27 A1 ? ? ? ? 48 78 1F 56 8B 35";
			signatures.global_entity_set_counter = "55 8B EC 80 3D ? ? ? ? 00 75 1F 8B 45 08 85 C0 78 18 3B 05 ? ? ? ? 7D 10 8B 4D 0C 8B 15 ? ? ? ? 8D 04 40 89 4C 82 08 5D C3";

			// the list of commands and variables: docs/re/console.md.
			signatures.cvar_command_list = 0x30;

			// the savestate redirect: docs/re/practice.md, "Savestates: the redirect". MSVC puts
			// IBaseFileSystem's two Size overloads in reverse order, so Size( name ) is slot 6.
			signatures.file_system_open_ex_slot          = 71;
			signatures.file_system_remove_file_slot      = 18;
			signatures.file_system_rename_file_slot      = 19;
			signatures.file_system_async_write_slot      = 79;
			signatures.file_system_base_offset           = 4;
			signatures.base_file_system_size_slot        = 6;
			signatures.base_file_system_file_exists_slot = 10;

			// modpacks: docs/re/modpacks.md.
			signatures.file_system_add_vpk_file_slot     = 110;
			signatures.file_system_remove_vpk_file_slot  = 111;
			signatures.file_system_async_finish_all_slot = 44;
			signatures.file_system_find_or_add_file_name_slot = 39;
			signatures.material_system_reload_files_slot = 131;

			// a texture's handles, docs/re/modpacks.md.
			signatures.material_system_first_material_slot   = 84;
			signatures.material_system_next_material_slot    = 85;
			signatures.material_system_invalid_material_slot = 86;
			signatures.material_system_get_material_slot     = 87;
			signatures.material_report_var_changed_slot      = 87;

			// the model reload, docs/re/modpacks.md "Models".
			signatures.model_reload_command = "r_flushlod";

			// the sound reload, docs/re/modpacks.md "Sounds".
			signatures.sound_stop_all =
			    "55 8B EC 81 EC 8C 02 00 00 B9 ? ? ? ? FF 15 ? ? ? ? 8B 0D ? ? ? ? 85 C9 0F 84 ? ? ? ? 8B 01 8B 50 04 FF D2 84 C0 0F 84 ? ? ? ? 68 ? ? ? ? 6A 01 C7 05 ? ? ? ? 40 00 "
			    "00 00 FF 15 ? ? ? ? A1 ? ? ? ? 83 C4 08 89 85 78 FE FF FF 85 C0 74 17 03 C0 50 8D 8D 7C FE FF FF 68 ? ? ? ? 51 E8 ? ? ? ? 83 C4 0C 80 4D FC 1F 57 33 FF "
			    "39 BD 78 FE FF FF 7E 63 53 56 0F BF B4 7D 7C FE FF FF 69 F6 4C 01 00 00 81 C6 ? ? ? ? 8B 4E 08";
			signatures.xref_sound_stop_all_mutex         = 0x0a;
			signatures.xref_sound_stop_all_active_count  = 0x49;
			signatures.xref_sound_stop_all_active_list   = 0x64;
			signatures.xref_sound_stop_all_channels      = 0x92;
			signatures.sound_max_channels                = 128;
			signatures.sound_purge                       = "55 8B EC 81 EC 08 01 00 00 8B 0D ? ? ? ? 8B 01 8B 50 50 57 FF D2 C1 E8 03 24 01 B9 ? ? ? ? 88 45 FF E8";
			signatures.xref_sound_purge_sfx_table        = 0x1d;
			signatures.sound_cache_init                  = "68 ? ? ? ? E8 ? ? ? ? 8B 0D ? ? ? ? 8B 15 ? ? ? ? 8B 01 8B 00 83 C4 0C C1 EA 02 52 FF D0 C3";
			signatures.xref_sound_cache_init_cache       = 0x0c;
			signatures.sound_header_cache                = "8B 46 48 83 C4 10 85 C0 74 04 8B F0 EB 03 8B 76 44";
			signatures.xref_sound_header_cache_master    = 0x10;
			signatures.sound_wave_cache_flush            = "5E 8B 0D ? ? ? ? 8B 01 8B 50 48 6A 01 FF D2 5F 8B E5 5D C3";
			signatures.xref_sound_wave_cache_flush_cache = 0x03;
			signatures.sound_mutex_module                = "tier0.dll";
			signatures.thread_mutex_lock_export          = "?Lock@CThreadMutex@@QAEXXZ";
			signatures.thread_mutex_unlock_export        = "?Unlock@CThreadMutex@@QAEXXZ";
			signatures.audio_source_cache_unload_slot    = 17;
			signatures.audio_source_delete_slot          = 0;

			// the menus' sounds while paused, docs/re/menu_sounds.md.
			signatures.emit_ambient_sound           = "55 8B EC 83 EC 68 0F 57 C0 F3 0F 10 4D 18 0F 2E C8 9F F3 0F 11 45 FC F6 C4 44 7B 17 E8 ? ? ? ? F3 0F 10 45 18 F3 0F 5C 80 ? ? ? ? F3 0F 11 45 FC 8B 45 08 56 50 E8";
			signatures.xref_emit_ambient_sound_find = 0x38;
			signatures.sfx_flags                    = 0xc;
			signatures.sfx_ui_sound                 = 0x2;

			// dialogue_mute: MIX_PaintChannels' paint of one channel list, the mix groups' duck and layer
			// trigger update and S_GetMixGroupIndex (docs/re/dialogue_mute.md).
			signatures.sound_mix_channels             = "55 8B EC 83 EC 10 B8 44 AC 00 00 99 F7 7D 1C 8B 4D 0C 2B 0D ? ? ? ? 56 8B 75 10 1B 35 ? ? ? ? 99 52 50 56 51 E8";
			signatures.sound_mix_channels_prologue    = 6;
			signatures.sound_duck_update              = "55 8B EC A1 ? ? ? ? 81 EC 98 01 00 00 83 78 30 00 0F 85";
			signatures.sound_duck_update_prologue     = 8;
			signatures.sound_mixgroup_index           = "55 8B EC 56 8B 75 08 56 E8 ? ? ? ? 83 C4 04 83 F8 7F 76 ? 56 68";
			signatures.xref_sound_mixgroup_index_find = 0x08;
			signatures.channel_volumes                = 0x18;
			signatures.channel_volume_count           = 24;
			signatures.channel_mixgroups              = 0xbc;
			signatures.channel_mixgroup_count         = 8;
			signatures.channel_duck_volume            = 0xe0;

			// the world overlay: docs/re/world_overlay.md. the screen-space effects, then the DrawViewModels
			// call at 31, then the post-processing.
			signatures.view_models_call      = "8B 82 90 00 00 00 8B CE FF D0 53 8B CE E8 ? ? ? ? 8A 4D 14 80 E1 01 0F B6 D1 52 53 8B CE E8 ? ? ? ? 8B CE E8 ? ? ? ? E8";
			signatures.xref_view_models_call = 31;

			// instant savestates, docs/re/savestates.md.
			signatures.game_modules =
			    " engine.dll client.dll server.dll matchmaking.dll vstdlib.dll materialsystem.dll shaderapivk.dll datacache.dll "
			    "studiorender.dll stdshader_dx9.dll vphysics.dll vscript.dll vgui2.dll vguimatsurface.dll inputsystem.dll soundsystem.dll "
			    "soundemittersystem.dll scenefilecache.dll filesystem_stdio.dll localize.dll mdllib.dll vaudio_miles.dll vaudio_speex.dll valve_avi.dll launcher.dll ";
			signatures.mem_alloc_type                    = ".?AVCStdMemAlloc@@";
			signatures.mem_alloc_alloc_debug_slot        = 0;
			signatures.mem_alloc_alloc_slot              = 1;
			signatures.mem_alloc_realloc_debug_slot      = 2;
			signatures.mem_alloc_realloc_slot            = 3;
			signatures.mem_alloc_free_debug_slot         = 4;
			signatures.mem_alloc_free_slot               = 5;
			signatures.mem_alloc_expand_debug_slot       = 6;
			signatures.mem_alloc_expand_slot             = 7;
			signatures.mem_alloc_get_size_slot           = 8;
			signatures.mem_alloc_region_alloc_debug_slot = 37;
			signatures.mem_alloc_region_alloc_slot       = 38;
			signatures.key_values_system_export          = "KeyValuesSystem";
			signatures.key_values_alloc_slot             = 1;
			signatures.key_values_free_slot              = 2;
			signatures.thread_pool_export                = "g_pThreadPool";
			signatures.thread_pool_start_slot            = 3;
			signatures.thread_pool_threads_slot          = 7;
			signatures.thread_pool_idle_threads_slot     = 8;
			signatures.thread_pool_suspend_slot          = 9;
			signatures.thread_pool_resume_slot           = 10;
			signatures.file_system_async_suspend_slot    = 47;
			signatures.file_system_async_resume_slot     = 48;
			signatures.paint_pool_made                   = "83 3D ? ? ? ? 00 75 ? FF 15 ? ? ? ? 8A 4D F8 80 E1 F8 A3 ? ? ? ? 88 4D F8 F6 C1 02 74 ? B9 40 00 00 00 33 F6 8D BD ? ? ? ? F3 A5 BE 01 00 00 00 "
			                                               "C7 85 ? ? ? ? 03 00 00 00 C7 85 ? ? ? ? 00 00 00 00 C7 85 ? ? ? ? 00 80 00 00 89 B5 ? ? ? ? 8B 10 8B 52 0C 68";
			signatures.xref_paint_pool                   = 22;
			signatures.xref_paint_pool_users             = 2;
			signatures.client_clear_input_slot           = 18;
			signatures.engine_sound_stop_all_slot        = 9;
			signatures.engine_type                       = ".?AVCEngine@@";
			signatures.engine_frame_timing               = 0x10;
			signatures.engine_frame_timing_size          = 0x1c;
			signatures.input_state_check                 = "0F B6 93 9A 09 00 00 8B 8B 64 36 00 00 69 D2 60 16 00 00 8D 84 1A 9C 09 00 00";
			signatures.input_state_buttons               = 0x99c;
			signatures.input_state_stride                = 0x1660;
			signatures.input_state_count                 = 2;
			signatures.input_state_button_bytes          = 0x58;
			signatures.key_states                        = "8A 04 F5 ? ? ? ? 8A D0 C0 EA 03 80 E2 01 3A D1";
			signatures.xref_key_states                   = 3;
			signatures.key_state_stride                  = 8;
			signatures.key_state_count                   = 674;
			signatures.kbutton_size                      = 24;
			signatures.audio_module                      = "vaudio_miles.dll";
			signatures.audio_type                        = ".?AVCVAudio@@";
			signatures.audio_create_decoder_slot         = 1;
			signatures.audio_destroy_decoder_slot        = 2;
			signatures.audio_decoder_popped_bytes        = 4;
			signatures.bink_module                       = "binkw32.dll";
			signatures.bink_open_export                  = "_BinkOpen@8";
			signatures.bink_close_export                 = "_BinkClose@4";

			// vgui's interfaces: docs/re/frontend.md and docs/re/console.md.
			signatures.engine_vgui_get_panel_slot          = 1;
			signatures.engine_vgui_is_game_ui_visible_slot = 2;
			signatures.engine_vgui_activate_game_ui_slot   = 3;
			signatures.engine_vgui_hide_game_ui_slot       = 15;
			signatures.engine_vgui_show_console_slot       = 16;
			signatures.engine_vgui_hide_console_slot       = 17;
			signatures.engine_vgui_is_console_visible_slot = 18;
			signatures.engine_vgui_load_started_slot       = 21;
			signatures.engine_vgui_load_finished_slot      = 22;
			signatures.engine_vgui_update_progress_slot    = 26;
			signatures.panel_set_visible_slot              = 14;
			signatures.panel_is_visible_slot               = 15;
			signatures.panel_get_child_count_slot          = 17;
			signatures.panel_get_child_slot                = 18;
			signatures.panel_get_name_slot                 = 36;
			signatures.game_console_activate_slot          = 1;
			signatures.game_console_hide_slot              = 3;
			signatures.game_console_is_visible_slot        = 5;

			signatures.materials_layout                    = &material_system::msvc_layout;

			// clang-format on

			return signatures;
		}

	}

	const engine_signatures_t& portal2_engine_signatures( ) noexcept {
		static const engine_signatures_t signatures{ portal2_windows( ) };

		return signatures;
	}

}
