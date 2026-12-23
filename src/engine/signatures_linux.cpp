#include "engine_signatures.h"
#include "interfaces/material_system.h"

namespace p2sr::game {

	namespace {

		// Portal 2 on Linux (the native build in bin/linux32 and portal2/bin/linux32). every value has a note
		// in docs/re/engine_events.md ("Linux") or docs/re/renderer.md.
		engine_signatures_t portal2_linux( ) noexcept {
			engine_signatures_t signatures{ };

			// clang-format off: a byte pattern stays one line.

			signatures.engine_module          = "engine.so";
			signatures.input_system_module    = "inputsystem.so";
			signatures.client_module          = "client.so";
			signatures.material_system_module = "materialsystem.so";

			// VFileSystem017 keeps Windows' slot numbers on Linux: 10, 11 and 16 for the search paths, 44, 110
			// and 111 for the modpacks (docs/re/modpacks.md).
			signatures.file_system_module      = "filesystem_stdio.so";
			signatures.steam_api_module        = "libsteam_api.so";
			signatures.surface_module          = "vguimatsurface.so";
			signatures.vgui_module             = "vgui2.so";
			signatures.shader_api_module       = "shaderapivk.so";
			signatures.dxvk_d3d9_module        = "libdxvk_d3d9.so";
			signatures.vulkan_module           = "libvulkan.so.1";
			signatures.vstdlib_module          = "libvstdlib.so";
			signatures.tier0_module            = "libtier0.so";
			signatures.con_color_msg_export    = "_Z11ConColorMsgRK5ColorPKcz";
			signatures.client_path             = "portal2/bin/linux32/client.so";
			signatures.dxvk_device             = "83 EC 08 89 2D ? ? ? ? 68 E1 0D 74 5E 53 E8";
			signatures.xref_dxvk_device_global = 5;

			// the engine bridge.
			signatures.server_module = "server.so";

			signatures.client_state_disconnect                    = "55 89 E5 56 8B 75 0C 53 8B 5D 08 83 EC 08 89 F0 0F B6 C0 50 53 E8 ? ? ? ? 83 C4 10 80 7B 14 00 74 0D 8D 65 F8 5B 5E 5D C3 8D B6 00 00 00 00 0F B6 05 ? ? ? ? 84 C0 0F 84 ? ? ? ? A1 ? ? ? ? 83 EC 08 8B 10 6A 00 50 FF 52 08 A1 ? ? ? ? 8B 10 89 04 24 FF 52 44 A1 ? ? ? ? 8B 10 89 04 24 FF 52 1C";
			signatures.xref_client_state_disconnect_demo_recorder = 93;
			signatures.demo_recorder_get_recording_tick_slot      = 1;
			signatures.demo_recorder_start_recording_slot         = 2;
			signatures.demo_recorder_set_signon_state_slot        = 3;
			signatures.demo_recorder_is_recording_slot            = 4;
			signatures.demo_recorder_stop_recording_slot          = 7;

			// RecordCustomData( index, data, size ), as on Windows: RecordDemoCustomData checks slot 4, then
			// jumps to the recorder's +0x38 (docs/re/engine_events.md).
			signatures.demo_recorder_record_custom_data_slot = 14;

			// docs/re/demo_playback.md, "Starting a demo aligned": the player's pointer is the `A1` load before
			// StopPlayback (`FF 52 44`, slot 17); IsSkipping is one slot later than on Windows (GCC's
			// destructor pair); the console command read is cdecl, with the CDemoFile pushed.
			signatures.xref_client_state_disconnect_demo_player = 80;
			signatures.demo_player_is_skipping_slot             = 10;
			signatures.demo_console_command                     = "68 FE 04 00 00 68 ? ? ? ? 56 E8 ? ? ? ? 58 FF B5 ? ? ? ? E8 ? ? ? ? 89 C7 A1";
			signatures.xref_demo_console_command                = 23;

			// "A demo's own end": the same loop over the split-screen slots in the dem_stop case; the getter
			// takes no arguments here too.
			signatures.demo_stop      = "68 F6 04 00 00 68 ? ? ? ? 56 E8 ? ? ? ? 83 C4 10 E8 ? ? ? ? 8B 10";
			signatures.xref_demo_stop = 19;

			// docs/re/console.md, "Aliases": where the alias command lists the aliases, not its start as on
			// Windows.
			signatures.alias_command   = "83 EC 0C 68 ? ? ? ? E8 ? ? ? ? 8B 1D ? ? ? ? 83 C4 10 85 DB 74 ? 8D B6 00 00 00 00 8D 43 04 83 EC 04 FF 73 24 50 68";
			signatures.xref_alias_list = 15;

			// the config writer: docs/re/loads.md, "The config writer". the bytes left open are addresses.
			signatures.write_configuration          = "55 BA ? ? ? ? 89 E5 57 56 53 81 EC 6C 01 00 00 8B 5D 0C 8B 45 08 85 DB 0F 44 DA 80 3D";
			signatures.write_configuration_prologue = 8;

			signatures.client_hud_update              = "55 89 E5 57 56 53 83 EC 3C A1 ? ? ? ? 0F B6 7D 0C F3 0F 10 48 10";
			signatures.xref_client_hud_update_globals = 10;

			// docs/re/crosshair.md, "When the game draws its crosshair": this from the stack, the four bracket
			// textures, then the client mode's virtual at +0x74.
			signatures.crosshair_should_draw = "57 56 53 8B 5C 24 10 8B 83 ? ? ? ? 85 C0 74 ? 8B 83 ? ? ? ? 85 C0 74 ? 8B 83 ? ? ? ? 85 C0 74 ? 8B 83 ? ? ? ? 85 C0 74 ? E8 ? ? ? ? 83 EC 0C 8B 10 50 FF 52 74 83 C4 10 84 C0 75";

			// CFadeOutStartGame's start handler: call CUIGameData::Get, then InitiateSinglePlayerPlay with this
			// on the stack.
			signatures.start_single_player           = "E8 ? ? ? ? 83 EC 0C 31 FF 89 44 24 18 55 E8 ? ? ? ? 83 C4 10 85 C0 75 ? 83 EC 0C 53 E8 ? ? ? ? 83 C4 10 56 57 50 FF 74 24 18 E8 ? ? ? ? 83 C4 10";
			signatures.xref_start_single_player_ui   = 0;
			signatures.xref_start_single_player_play = 46;

			signatures.accept_input                        = "55 57 56 53 81 EC 4C 01 00 00 A1 ? ? ? ? 8B BC 24 64 01 00 00 8B 40 30 85 C0 0F 84";
			signatures.accept_input_prologue               = 10;
			signatures.accept_input_variant_by_pointer     = true;
			signatures.server_unknown_get_base_entity_slot = 6;
			signatures.base_entity_teleport_slot           = 114;
			signatures.base_entity_think_slot              = 52;
			signatures.weapon_set_view_model_slot          = 256;
			signatures.net_channel_get_msg_handler_slot    = 51;
			signatures.client_state_command_ack            = 0x49f0;
			signatures.client_state_last_command_ack       = 0x49e8;
			signatures.client_state_server_tick            = 0xb8;

			// an online guest: docs/re/savestates_online.md, "Linux". the lists and the sub-channels sit four
			// bytes earlier than on Windows.
			signatures.online_guest.m_counters                = 0x8;
			signatures.online_guest.m_counter_bytes           = 0x18;
			signatures.online_guest.m_stream_bits             = 0x2c;
			signatures.online_guest.m_waiting_messages        = 0xc8;
			signatures.online_guest.m_waiting_files           = 0xdc;
			signatures.online_guest.m_received_messages       = 0x1ec;
			signatures.online_guest.m_received_files          = 0x31c;
			signatures.online_guest.m_sub_channels            = 0x344;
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
                "C7 43 08 01 00 00 00 83 C4 10 31 D2 C7 83 B0 00 00 00 10 27 00 00 8D 83 44 03 00 00 C7 83 08 42 00 00 00 00 96 43 C7 43 0C 00 00 00 00 C7 43 10 00 00 00 00 C7 43 14 00 00 00 00 C7 43 18 00 00 00 00 C7 43 1C 00 00 00 00",
                "8B 4A 2C 85 C9 7E 08 C3 8D B4 26 00 00 00 00 8B 8A C8 00 00 00 85 C9 7F EE 8B 82 DC 00 00 00 85 C0 0F 9F C0 C3",
                "69 C6 30 01 00 00 01 D8 8B B8 EC 01 00 00 85 FF 0F 84",
                "8D 90 58 03 00 00 31 C0 8D 76 00 83 3A 01 74 ? 83 C0 01 83 C2 1C 83 F8 08 75 F0",
                "F2 0F 10 05 ? ? ? ? 8B 44 24 10 F2 0F 5C 80 A8 00 00 00",
                "8B 93 08 02 00 00 85 D2 7E ? 39 D6 0F 8F ? ? ? ? 83 FE FF 74 ? 39 D6 0F 8C ? ? ? ? C7 83 08 02 00 00 FF FF FF FF 89 B3 E8 00 00 00",
                "8B 83 E0 00 00 00 83 EC 0C 8B 10 50 FF 92 F4 00 00 00 83 C4 10 84 C0 0F 84 ? ? ? ? C7 83 E8 00 00 00 FF FF FF FF",
                "8B 54 24 04 8B 82 F0 00 00 00 39 82 E8 00 00 00 0F 4D 82 E8 00 00 00 39 82 EC 00 00 00 0F 4D 82 EC 00 00 00 C3",
            };
			signatures.acknowledged_framecount      = "56 53 83 EC 14 8B 5C 24 20 8B 74 24 24 39 B3 E8 00 00 00 74 ? A1";
			signatures.acknowledged_framecount_slot = 51;

			signatures.portal_placement          = "55 57 56 53 83 EC 34 8B 5C 24 48 8D 6C 24 1C 8D 83 54 05 00 00 89 44 24 08 55 50 E8 ? ? ? ? 8B 83 60 05 00 00 83 C4 10 8D 48 F8 83 F9 01";
			signatures.portal_placement_prologue = 7;

			// docs/re/coop.md, "The run's start": the rules on the stack.
			signatures.coop_start          = "55 57 56 53 83 EC 1C A1 ? ? ? ? 8B 48 14 85 C9 0F 8E ? ? ? ? BD 01 00 00 00";
			signatures.coop_start_prologue = 7;

			signatures.cm_end_touch               = "56 53 83 EC 50 8B 74 24 60 8B 5C 24 5C 8B 06 56 FF 90 58 01 00 00 83 C4 10 84 C0 0F 84 ? ? ? ? 80 BB ? ? ? ? 00";
			signatures.xref_cm_end_touch_sad_horn = 35;

			signatures.update_seconds_taken              = "55 57 56 53 83 EC 6C A1 ? ? ? ? 8B 9C 24 80 00 00 00 F3 0F 10 50 0C F3 0F 10 8B ? ? ? ? 0F 28 C2 F3 0F 58 C1 F3 0F 5C 83";
			signatures.xref_update_seconds_taken_seconds = 28;

			// docs/re/input_hud.md: CBasePlayer::ProcessUsercmds in server.so.
			signatures.player_process_usercmds          = "55 57 56 53 83 EC 38 8B 44 24 60 8B 74 24 4C 89 44 24 14 88 44 24 1B 56 E8 ? ? ? ? 8B 6C 24 5C 83 C4 10 89 C3 8B 7C 24 44 83 ED 01 78 ? 90 83 EC 04 83 ED 01 57 83 C7 60";
			signatures.player_process_usercmds_prologue = 7;

			// docs/re/coop.md: client.so and server.so register the same 63 user messages in the same order,
			// ScoreboardTempUpdate 61st. VModelInfoClient004's GetModelIndex is one slot later than on Windows,
			// after GCC's destructor pair.
			signatures.scoreboard_message_type         = 60;
			signatures.model_info_get_model_index_slot = 3;
			signatures.model_info_get_model_name_slot  = 4;

			// docs/re/ghost.md, "The player model".
			signatures.temp_models                        = "83 78 14 01 F3 0F 59 D8 A1 ? ? ? ? F3 0F 10 4B 08";
			signatures.xref_temp_models_global            = 9;
			signatures.temp_models_spawn_slot             = 12;
			signatures.temp_model_die                     = 0xdb8;
			signatures.client_unknown_alpha_property_slot = 10;
			signatures.pose_entity                        = "5A 59 50 56 E8 ? ? ? ? 8B 03 83 C4 10 8B 80 ? ? ? ? 3D ? ? ? ? 0F 85 ? ? ? ? 83 EC 0C 53 E8 ? ? ? ? 83 C4 10 89 C2 B8 ? ? ? ? 84 D2 75 07 89 D8 E8 ? ? ? ? 83 EC 08 50 56 E8 ? ? ? ? 59 8D 86 ? ? ? ? 5D 50 56 E8 ? ? ? ? 58 5A 68 ? ? ? ? 56 E8 ? ? ? ? 59 BA 00 00 00 00 5D 83 F8 FF 0F 44 C2 50 56 E8 ? ? ? ? 58 5A 6A 00 56 E8 ? ? ? ?";
			signatures.xref_pose_entity_set_origin        = 4;
			signatures.xref_pose_entity_set_angles        = 66;
			signatures.xref_pose_entity_lookup_sequence   = 94;
			signatures.xref_pose_entity_set_sequence      = 114;
			signatures.xref_pose_entity_set_cycle         = 124;
			signatures.temp_model_renderable              = 4;
			signatures.renderable_slots                   = 45;
			signatures.renderable_vtable_prefix           = 2;
			signatures.renderable_draw_model_slot         = 9;
			signatures.renderable_model_renderable_slot   = 44;

			signatures.entity_class_name      = 0x68;
			signatures.entity_flags           = 0xd4;
			signatures.entity_target_name     = 0xd8;
			signatures.entity_abs_velocity    = 0x174;
			signatures.entity_abs_origin      = 0x1d4;
			signatures.player_life_state      = 0x23d;
			signatures.player_last_command    = 0xe24;
			signatures.entity_next_think      = 0xac;
			signatures.player_active_weapon   = 0x874;
			signatures.player_view_model      = 0xe1c;
			signatures.player_tick_base       = 0xee8;
			signatures.player_game_paused     = 0xeec;
			signatures.player_command_context = 0xc58;
			signatures.player_portals_placed  = 0x165c;
			signatures.portal_is_secondary    = 0x51c;
			signatures.portal_placed_position = 0x548;

			// the trigger view's map triggers (docs/re/map_triggers.md): GetDataDescMap one slot later (two
			// destructors), the entity fields 8 bytes later, and typedescription_t 4 bytes longer (inputfunc_t
			// is a member function pointer, 8 bytes on GCC).
			signatures.base_entity_get_data_desc_map_slot = 12;
			signatures.entity_abs_angles                  = 0x1e0;
			signatures.entity_collision_mins              = 0xf0 + 0x8;
			signatures.entity_collision_maxs              = 0xf0 + 0x14;

			// docs/re/paint.md: IVEngineServer has no destructor, so the slot is Windows'.
			signatures.engine_server_sphere_trace_paint_surface_slot = 131;

			// docs/re/traces.md: GetRefEHandle one slot later, after GCC's destructor pair.
			signatures.engine_trace_trace_ray_slot        = 5;
			signatures.handle_entity_get_ref_ehandle_slot = 3;

			// placing a player (docs/re/map_triggers.md).
			signatures.base_entity_set_abs_origin   = "55 57 56 53 83 EC 78 8B 9C 24 ? ? ? ? 8B B4 24 ? ? ? ? 53 E8 ? ? ? ? F3 0F 10 06";
			signatures.base_entity_set_abs_velocity = "57 56 53 83 EC 30 8B 5C 24 ? 8B 74 24 ? F3 0F 10 06";

			// the server's global states (docs/re/coop.md). the counter's pattern runs into the next function's
			// start: an identical copy sits just before it.
			signatures.global_entity_get_index   = "53 83 EC 18 8D 44 24 0E 83 EC 04 FF 74 24 24 68 ? ? ? ? 50 E8 ? ? ? ? 0F B7 4C 24 1A 83 C4 0C 66 83 F9 FF 74 ? 8B 15 ? ? ? ? 89 D0 83 E8 01 78";
			signatures.global_entity_set_counter = "80 3D ? ? ? ? 01 8B 44 24 04 74 ? 85 C0 78 ? 3B 05 ? ? ? ? 7D ? 8B 15 ? ? ? ? 8D 04 40 8D 04 82 8B 54 24 08 89 50 08 C3 8D 76 00 8B 44 24 04 85 C0 78";

			// vstdlib's CCvar keeps the command list's head at +0x30 on Linux too (docs/re/console.md).
			signatures.cvar_command_list = 0x30;

			// docs/re/world_overlay.md: the virtual call at +0x94 (with its inlined default), the screen-space
			// effects, then the DrawViewModels call at 68 (this, the view and flags & 1 on the stack), then the
			// post-processing.
			signatures.view_models_call      = "8B 45 08 83 C4 10 8B 00 8B 80 94 00 00 00 3D ? ? ? ? 0F 85 ? ? ? ? E8 ? ? ? ? 83 EC 0C 50 E8 ? ? ? ? 83 C4 10 83 EC 08 53 FF 75 08 E8 ? ? ? ? 8B 45 "
			                                   "18 83 C4 0C 83 E0 01 50 53 FF 75 08 E8 ? ? ? ? 59 FF 75 08 E8";
			signatures.xref_view_models_call = 68;

			// the savestate redirect (docs/re/practice.md): the primary table's slots are Windows' numbers; in
			// the IBaseFileSystem table (at +4, as on Windows) GCC puts Size( handle ) at 6 and Size( name,
			// path id ) at 7, the other way round.
			signatures.file_system_open_ex_slot          = 71;
			signatures.file_system_remove_file_slot      = 18;
			signatures.file_system_rename_file_slot      = 19;
			signatures.file_system_async_write_slot      = 79;
			signatures.file_system_base_offset           = 4;
			signatures.base_file_system_size_slot        = 7;
			signatures.base_file_system_file_exists_slot = 10;

			// modpacks (docs/re/modpacks.md): the same slots and the same argument-less r_flushlod as on
			// Windows, named on Linux from the functions' bodies (filesystem_stdio.so and materialsystem.so
			// have no method symbols).
			signatures.file_system_add_vpk_file_slot     = 110;
			signatures.file_system_remove_vpk_file_slot  = 111;
			signatures.file_system_async_finish_all_slot = 44;
			signatures.file_system_find_or_add_file_name_slot = 39;
			signatures.material_system_reload_files_slot = 131;
			signatures.model_reload_command              = "r_flushlod";

			// the material walk and ReportVarChanged: the same slots as on Windows, since neither
			// IMaterialSystem nor IMaterial has a virtual destructor before them. InvalidMaterial returns
			// 0xffffffff here; the walk reads the handles as 16 bits.
			signatures.material_system_first_material_slot   = 84;
			signatures.material_system_next_material_slot    = 85;
			signatures.material_system_invalid_material_slot = 86;
			signatures.material_system_get_material_slot     = 87;
			signatures.material_report_var_changed_slot      = 87;

			// the sound reload (docs/re/modpacks.md "Sounds"): engine.so keeps Windows' layouts, but locks the mixer's
			// mutex inline with pthread_mutex_lock, so the lock comes from libc. a source's CacheUnload is slot 18 and
			// its deleting destructor slot 1 (GCC's destructor pair).
			signatures.sound_stop_all =
			    "55 89 E5 57 56 53 81 EC B8 02 00 00 8B 45 08 68 ? ? ? ? 89 85 50 FD FF FF E8 ? ? ? ? A1 ? ? ? ? 83 C4 10 85 C0 74 0D 8B 10 8B 52 08 81 FA ? ? ? ? 75 18 83 EC "
			    "0C 68 ? ? ? ? E8 ? ? ? ? 83 C4 10 8D 65 F4 5B 5E 5F 5D C3 83 EC 0C 50 FF D2 83 C4 10 84 C0 74 DB C7 05 ? ? ? ? 40 00 00 00 83 EC 08 68 ? ? ? ? 6A 01 E8 ? ? ? "
			    "? A1 ? ? ? ? 83 C4 10";
			signatures.xref_sound_stop_all_mutex         = 0x10;
			signatures.xref_sound_stop_all_active_count  = 0x77;
			signatures.xref_sound_stop_all_active_list   = 0x1c6;
			signatures.xref_sound_stop_all_channels      = 0x129;
			signatures.sound_max_channels                = 128;
			signatures.sound_purge                       = "55 57 56 53 81 EC 28 01 00 00 A1 ? ? ? ? 8B 10 50 FF 52 50 C7 04 24 ? ? ? ? 83 E0 08 89 C7 E8";
			signatures.xref_sound_purge_sfx_table        = 0x18;
			signatures.sound_cache_init                  = "E8 ? ? ? ? 83 C4 0C 6A 00 68 ? ? ? ? 68 ? ? ? ? E8 ? ? ? ? 8B 15 ? ? ? ? 58 A1 ? ? ? ? 59 8B 0A C1 E8 02 50 52 FF";
			signatures.xref_sound_cache_init_cache       = 0x1b;

			// CAudioSourceCache::GetInfo (0x342d50) where it falls back to the master cache.
			signatures.sound_header_cache                = "8B 73 44 85 F6 75 A4 8B 95 D4 FC FF FF 31 DB 85 D2 74 DE";
			signatures.xref_sound_header_cache_master    = 0x02;
			signatures.sound_wave_cache_flush            = "A1 ? ? ? ? 83 EC 08 8B 10 6A 01 50 FF 52 48 81 C4 2C 01 00 00 5B 5E 5F 5D C3";
			signatures.xref_sound_wave_cache_flush_cache = 0x01;
			signatures.sound_mutex_module                = "libc.so.6";
			signatures.thread_mutex_lock_export          = "pthread_mutex_lock";
			signatures.thread_mutex_unlock_export        = "pthread_mutex_unlock";
			signatures.audio_source_cache_unload_slot    = 18;
			signatures.audio_source_delete_slot          = 1;

			// the menus' sounds while paused: EmitAmbientSound (slot 12, 0x441130) from its entry through the
			// start time test to its call of the find-or-precache (0x2d84a0) with the sample; the engine's VGUI
			// sound path (0x58a3e0) marks the same way, or byte [sfx+0xc], 2 (0x2cb590), as on Windows.
			signatures.emit_ambient_sound           = "83 EC 7C 66 0F EF C9 F3 0F 10 84 24 94 00 00 00 0F 2E C1 0F 8A ? ? ? ? 0F 2F C1 0F 85 ? ? ? ? F3 0F 11 84 24 94 00 00 00 83 EC 0C "
			                                          "FF B4 24 90 00 00 00 E8";
			signatures.xref_emit_ambient_sound_find = 0x35;
			signatures.sfx_flags                    = 0xc;
			signatures.sfx_ui_sound                 = 0x2;

			// dialogue_mute: MIX_PaintChannels' paint of one channel list, the mix groups' duck and layer
			// trigger update and S_GetMixGroupIndex (docs/re/dialogue_mute.md).
			signatures.sound_mix_channels             = "55 89 E5 57 56 53 83 EC 2C A1 ? ? ? ? F3 0F 7E 45 0C 89 45 CC 85 C0 0F 85 ? ? ? ? F3 0F 7E 0D ? ? ? ? B8 44 AC 00 00 99 F7 7D 1C";
			signatures.sound_mix_channels_prologue    = 9;
			signatures.sound_duck_update              = "A1 ? ? ? ? 8B 40 30 85 C0 0F 85 ? ? ? ? 55 57 56 53 81 EC B8 01 00 00";
			signatures.sound_duck_update_prologue     = 8;
			signatures.sound_mixgroup_index           = "53 83 EC 14 8B 5C 24 1C 53 E8 ? ? ? ? 83 C4 10 83 F8 7F 77 ? 83 C4 08 5B C3";
			signatures.xref_sound_mixgroup_index_find = 0x09;
			signatures.channel_volumes                = 0x18;
			signatures.channel_volume_count           = 24;
			signatures.channel_mixgroups              = 0xbc;
			signatures.channel_mixgroup_count         = 8;
			signatures.channel_duck_volume            = 0xe0;

			// instant savestates, docs/re/savestates.md "Linux".
			signatures.game_modules =
			    " engine.so client.so server.so matchmaking.so libvstdlib.so materialsystem.so shaderapivk.so datacache.so "
			    "studiorender.so stdshader_dx9.so vphysics.so vscript.so vgui2.so vguimatsurface.so inputsystem.so "
			    "soundemittersystem.so scenefilecache.so filesystem_stdio.so localize.so vaudio_miles.so vaudio_speex.so "
			    "valve_avi.so launcher.so ";
			signatures.thread_pool_export             = "g_pThreadPool";
			signatures.thread_pool_start_slot         = 23;
			signatures.thread_pool_threads_slot       = 7;
			signatures.thread_pool_idle_threads_slot  = 8;
			signatures.thread_pool_suspend_slot       = 9;
			signatures.thread_pool_resume_slot        = 10;
			signatures.file_system_async_suspend_slot = 47;
			signatures.file_system_async_resume_slot  = 48;
			signatures.paint_pool_made                = "A3 ? ? ? ? 83 EC 04 C7 85 ? ? ? ? 03 00 00 00 8D 8D ? ? ? ? C7 85 ? ? ? ? 01 00 00 00 C7 85 ? ? ? ? 00 80 00 00 "
			                                            "C7 85 ? ? ? ? 00 00 00 00 C6 45 ? 00 8B 10 68 ? ? ? ? 51 50 FF 52 5C A1 ? ? ? ? 83 C4 10 E9";
			signatures.xref_paint_pool                = 1;
			signatures.xref_paint_pool_users          = 71;
			signatures.client_clear_input_slot        = 18;
			signatures.engine_sound_stop_all_slot     = 9;
			signatures.engine_type                    = "7CEngine";
			signatures.engine_frame_timing            = 0x10;
			signatures.engine_frame_timing_size       = 0x18;

			// held keys through a load (docs/re/savestates.md "Held keys").
			signatures.input_state_check          = "0F B6 BE 9E 09 00 00 89 7C 24 0C EB ? 8D B6 00 00 00 00 83 C3 01 81 FB A2 02 00 00 74 ? 69 54 24 0C 60 16 00 00 89 D8 "
			                                        "89 D9 C1 F8 05 BF 01 00 00 00 D3 E7 8D 84 82 A0 09 00 00";
			signatures.input_state_buttons        = 0x9a0;
			signatures.input_state_stride         = 0x1660;
			signatures.input_state_count          = 2;
			signatures.input_state_button_bytes   = 0x58;
			signatures.key_states                 = "0F B6 04 F5 ? ? ? ? 0F 94 C2 89 C1 C0 E9 03 83 E1 01 38 D1";
			signatures.xref_key_states            = 4;
			signatures.key_state_stride           = 8;
			signatures.key_state_count            = 674;
			signatures.kbutton_size               = 24;
			signatures.audio_module               = "vaudio_miles.so";
			signatures.audio_type                 = "7CVAudio";
			signatures.audio_create_decoder_slot  = 2;
			signatures.audio_destroy_decoder_slot = 3;
			signatures.bink_module                = "valve_avi.so";
			signatures.bink_open_export           = "BinkOpen";
			signatures.bink_close_export          = "BinkClose";

			// vgui's interfaces: docs/re/frontend.md and docs/re/console.md.
			signatures.engine_vgui_get_panel_slot          = 2;
			signatures.engine_vgui_is_game_ui_visible_slot = 3;
			signatures.engine_vgui_activate_game_ui_slot   = 4;
			signatures.engine_vgui_hide_game_ui_slot       = 16;
			signatures.engine_vgui_show_console_slot       = 17;
			signatures.engine_vgui_hide_console_slot       = 18;
			signatures.engine_vgui_is_console_visible_slot = 19;
			signatures.engine_vgui_load_started_slot       = 22;
			signatures.engine_vgui_load_finished_slot      = 23;
			signatures.engine_vgui_update_progress_slot    = 27;
			signatures.panel_set_visible_slot              = 15;
			signatures.panel_is_visible_slot               = 16;
			signatures.panel_get_child_count_slot          = 18;
			signatures.panel_get_child_slot                = 19;
			signatures.panel_get_name_slot                 = 37;
			signatures.game_console_activate_slot          = 2;
			signatures.game_console_hide_slot              = 4;
			signatures.game_console_is_visible_slot        = 6;

			signatures.materials_layout                    = &material_system::gcc_layout;

			// clang-format on

			return signatures;
		}

	}

	const engine_signatures_t& portal2_engine_signatures( ) noexcept {
		static const engine_signatures_t signatures{ portal2_linux( ) };

		return signatures;
	}

}
