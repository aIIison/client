#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace p2sr::material_system {
	struct layout_t;
}

namespace p2sr::game {

	// where the server keeps an online guest's connection: byte offsets in its CNetChan, then in its
	// CGameClient (docs/re/savestates_online.md).
	struct online_guest_layout_t {
		std::ptrdiff_t m_counters;  // the packet counters and reliable states, m_counter_bytes of them
		std::size_t    m_counter_bytes;
		std::ptrdiff_t m_stream_bits;       // bits of the reliable stream not sent yet
		std::ptrdiff_t m_waiting_messages;  // reliable data waiting to be sent: messages, then files
		std::ptrdiff_t m_waiting_files;
		std::ptrdiff_t m_received_messages;  // reliable data arriving in parts: messages, then files
		std::ptrdiff_t m_received_files;
		std::ptrdiff_t m_sub_channels;  // the parts on their way
		std::ptrdiff_t m_sub_channel_size;
		std::ptrdiff_t m_sub_channel_count;
		std::ptrdiff_t m_sub_channel_state;  // 0 when free
		std::ptrdiff_t m_connect_time;       // double, the engine's time it connected at
		std::ptrdiff_t m_client_handler;     // the channel's message handler inside the client object
		std::ptrdiff_t m_client_channel;
		std::ptrdiff_t m_client_confirmed_tick;
		std::ptrdiff_t m_client_tables_tick;  // the string table changes up to it are confirmed
		std::ptrdiff_t m_client_full_update_tick;
	};

	// everything engine/ scans for. the values for the running OS are in engine/signatures_windows.cpp and
	// engine/signatures_linux.cpp, and every signature has a note in docs/re/.
	//
	// a null signature, or a slot of 0 where a member says so, means it isn't known on that OS, and whatever
	// needs it stays off.
	struct engine_signatures_t {
		// the file name of every module portal2_modules_t looks up. a null name leaves that module empty.
		const char* engine_module{ };
		const char* input_system_module{ };
		const char* client_module{ };
		const char* material_system_module{ };
		const char* surface_module{ };
		const char* vgui_module{ };
		const char* shader_api_module{ };
		const char* dxvk_d3d9_module{ };
		const char* vulkan_module{ };
		const char* vstdlib_module{ };
		const char* tier0_module{ };
		const char* file_system_module{ };

		// the Steam API: the signed-in account's id through its flat exports (docs/re/steam_user.md).
		const char* steam_api_module{ };

		// tier0's colored console print. it has C++ linkage, so its export name is the compiler's mangling of
		// ConColorMsg( const Color&, const char*, ... ).
		const char* con_color_msg_export{ };

		// the client module's path relative to the game root, with '/' separators. it shows that the loaded
		// copy belongs to this installation.
		const char* client_path{ };

		// shaderapivk keeps its D3D9 device in a global, whose address is the operand at
		// xref_dxvk_device_global.
		const char*    dxvk_device{ };
		std::ptrdiff_t xref_dxvk_device_global{ };

		// -- the engine bridge (docs/re/engine_events.md) --

		const char* server_module{ };

		// CClientState::Disconnect stops the demo recorder. the operand at
		// xref_client_state_disconnect_demo_recorder is the address of the recorder's pointer, loaded by `mov
		// ecx, [imm32]` on Windows and `mov eax, [imm32]` on Linux. the bridge checks for either.
		const char*    client_state_disconnect{ };
		std::ptrdiff_t xref_client_state_disconnect_demo_recorder{ };

		// VEngineVGui001's slots (docs/re/frontend.md, docs/re/console.md). vgui's interfaces are one slot
		// later on Linux, where GCC gives their virtual destructor two.
		std::size_t engine_vgui_get_panel_slot{ };
		std::size_t engine_vgui_is_game_ui_visible_slot{ };
		std::size_t engine_vgui_activate_game_ui_slot{ };
		std::size_t engine_vgui_hide_game_ui_slot{ };
		std::size_t engine_vgui_show_console_slot{ };
		std::size_t engine_vgui_hide_console_slot{ };
		std::size_t engine_vgui_is_console_visible_slot{ };
		std::size_t engine_vgui_load_started_slot{ };
		std::size_t engine_vgui_load_finished_slot{ };
		std::size_t engine_vgui_update_progress_slot{ };

		// vgui2's VGUI_Panel009 (docs/re/frontend.md).
		std::size_t panel_set_visible_slot{ };
		std::size_t panel_is_visible_slot{ };
		std::size_t panel_get_child_count_slot{ };
		std::size_t panel_get_child_slot{ };
		std::size_t panel_get_name_slot{ };

		// the client module's GameConsole004 (docs/re/console.md).
		std::size_t game_console_activate_slot{ };
		std::size_t game_console_hide_slot{ };
		std::size_t game_console_is_visible_slot{ };

		// the demo recorder's vtable slots.
		std::size_t demo_recorder_get_recording_tick_slot{ };
		std::size_t demo_recorder_start_recording_slot{ };
		std::size_t demo_recorder_set_signon_state_slot{ };
		std::size_t demo_recorder_is_recording_slot{ };
		std::size_t demo_recorder_stop_recording_slot{ };

		// RecordCustomData( callback, data, size ), for the demo stamps (docs/re/engine_events.md). 0: not
		// known on this OS.
		std::size_t demo_recorder_record_custom_data_slot{ };

		// the demo player (docs/re/demo_playback.md, "Starting a demo aligned"). 0 or null: not known on this OS, and
		// demos start as they are.
		//
		// CClientState::Disconnect stops it too, and the operand at this xref is the address of its pointer.
		std::ptrdiff_t xref_client_state_disconnect_demo_player{ };
		std::size_t    demo_player_is_skipping_slot{ };

		// its packet reader's dem_consolecmd case, and in it the call of CDemoFile::ReadConsoleCommand.
		const char*    demo_console_command{ };
		std::ptrdiff_t xref_demo_console_command{ };

		// the packet reader's dem_stop case (docs/re/demo_playback.md, "A demo's own end"). the call at
		// xref_demo_stop runs only when a demo plays to its stop frame, never for stopdemo or a disconnect.
		// null: not known on this OS, and a run's demo list ends after its first demo.
		const char*    demo_stop{ };
		std::ptrdiff_t xref_demo_stop{ };

		// the alias command's callback (docs/re/console.md, "Aliases"). the operand at xref_alias_list is the
		// address of the alias list's head. null: not known on this OS, and a key bound to an alias records
		// only the alias's name.
		const char*    alias_command{ };
		std::ptrdiff_t xref_alias_list{ };

		// Host_WriteConfiguration, which writes a config file (docs/re/loads.md, "The config writer"): detoured, so
		// a cvar the client holds goes in with the player's value. null: not known on this OS.
		const char* write_configuration{ };
		std::size_t write_configuration_prologue{ };

		// the client's HudUpdate, which reads the client's global variables. the operand at
		// xref_client_hud_update_globals is the address of the pointer to them.
		const char*    client_hud_update{ };
		std::ptrdiff_t xref_client_hud_update_globals{ };

		// the stock crosshair's CHUDQuickInfo::ShouldDraw (docs/re/crosshair.md), from its start. it is in one
		// vtable slot of the client module. null: not known on this OS, and the client's crosshair draws
		// without asking.
		const char* crosshair_should_draw{ };

		// the call site in the fade-out screen where the game's own front end starts a single-player map, challenge
		// mode runs included.
		const char* start_single_player{ };

		// its direct calls: CUIGameData::Get, which returns the singleton, and InitiateSinglePlayerPlay( map, save,
		// play type ) on it.
		std::ptrdiff_t xref_start_single_player_ui{ };
		std::ptrdiff_t xref_start_single_player_play{ };

		// CBaseEntity::AcceptInput. every entity class shares it, so it is detoured, and accept_input_prologue
		// bytes move to the trampoline.
		const char* accept_input{ };
		std::size_t accept_input_prologue{ };

		// how the game passes AcceptInput's variant_t, which picks the matching hook: by value (MSVC), or by a
		// hidden pointer (GCC, for which the game's variant_t isn't trivially copyable).
		bool accept_input_variant_by_pointer{ };

		// IVEngineServer::SphereTracePaintSurface, the gel on the world's surfaces in a ball
		// (docs/re/paint.md). 0: not known on this OS, and EngineBridge::paint_at reads nothing.
		std::size_t engine_server_sphere_trace_paint_surface_slot{ };

		// IEngineTrace::TraceRay and IHandleEntity::GetRefEHandle, for a box moved through the server's world
		// (docs/re/traces.md). 0: not known on this OS, and EngineBridge::sweep answers nothing.
		std::size_t engine_trace_trace_ray_slot{ };
		std::size_t handle_entity_get_ref_ehandle_slot{ };

		// IServerUnknown::GetBaseEntity. GCC puts a destructor pair in front of it, so it is one slot later on
		// Linux.
		std::size_t server_unknown_get_base_entity_slot{ };

		// CBaseEntity::Teleport( origin, angles, velocity, slow_high_accuracy ), which ent_teleport calls. a
		// null pointer leaves that part as it is. one slot later on Linux, for the same destructor pair.
		std::size_t base_entity_teleport_slot{ };

		// CBaseEntity::Think and CBaseCombatWeapon::SetViewModel, one slot later on Linux too
		// (docs/re/coop_spawn.md, docs/re/viewmodel.md).
		std::size_t base_entity_think_slot{ };
		std::size_t weapon_set_view_model_slot{ };

		// INetChannel::GetMsgHandler, after a destructor pair on GCC, and the engine's CClientState fields
		// (docs/re/coop_spawn.md).
		std::size_t    net_channel_get_msg_handler_slot{ };
		std::ptrdiff_t client_state_command_ack{ };       // int command_ack
		std::ptrdiff_t client_state_last_command_ack{ };  // int last_command_ack
		std::ptrdiff_t client_state_server_tick{ };       // int m_nServerTick of its clock drift

		// an online guest during a savestate (docs/re/savestates_online.md): where the server keeps its
		// connection, and the engine code that shows each of those offsets. every check must be found.
		online_guest_layout_t        online_guest{ };
		std::array< const char*, 8 > online_guest_checks{ };

		// CGameClient::UpdateAcknowledgedFramecount and its slot. null: online savestates are off.
		const char* acknowledged_framecount{ };
		std::size_t acknowledged_framecount_slot{ };

		// the portal's placement step, which credits the owner's portals placed statistic when the placement
		// succeeded. detoured too.
		const char* portal_placement{ };
		std::size_t portal_placement_prologue{ };

		// the coop game rules' start of a run, once both players are in (docs/re/coop.md "The run's start").
		// detoured too.
		const char* coop_start{ };
		std::size_t coop_start_prologue{ };

		// the challenge mode end flags' touch handler, hooked through its one vtable slot. the byte at the
		// operand at xref_cm_end_touch_sad_horn selects the joke ending, which completes nothing.
		const char*    cm_end_touch{ };
		std::ptrdiff_t xref_cm_end_touch_sad_horn{ };

		// the player's statistics update, which adds the frame time to the seconds taken. the operand at
		// xref_update_seconds_taken_seconds is that float's offset in the player.
		const char*    update_seconds_taken{ };
		std::ptrdiff_t xref_update_seconds_taken_seconds{ };

		// CBasePlayer::ProcessUsercmds( commands, count, total, dropped, paused ), which every player class
		// shares. each batch of user commands a player sends reaches it before the server runs them, so it is
		// detoured to see every command and not only the last one (docs/re/input_hud.md). null: the bridge sees
		// one per tick.
		const char* player_process_usercmds{ };
		std::size_t player_process_usercmds_prologue{ };

		// IVModelInfoClient::GetModelIndex, for a coop guest (docs/re/coop.md). a slot later on GCC for the
		// destructor pair. 0: not known on this OS, and the guest's cm_flags stays off.
		std::size_t model_info_get_model_index_slot{ };

		// IVModelInfoClient::GetModelName( model ), the slot after GetModelIndex; "?" for a null model.
		// no_viewmodel_shadow (docs/re/viewmodel.md) names a shadow receiver's model with it. 0: not known on
		// this OS, and the row stays off.
		std::size_t model_info_get_model_name_slot{ };

		// ScoreboardTempUpdate's user message type: its place in the game's RegisterUserMessages, which server
		// and client share. -1: not known on this OS, and coop finishes aren't seen.
		std::int32_t scoreboard_message_type{ -1 };

		// -- the ghost's player model (docs/re/ghost.md) --

		// the client's temporary models (ITempEnts): the operand at the xref is the global that points to them, and the
		// slot is SpawnTempModel. null or 0: not known on this OS, and the ghost stays a figure.
		const char*    temp_models{ };
		std::ptrdiff_t xref_temp_models_global{ };
		std::size_t    temp_models_spawn_slot{ };

		// in a temporary model: when it goes (float), and the slot of IClientUnknown::GetClientAlphaProperty.
		std::ptrdiff_t temp_model_die{ };
		std::size_t    client_unknown_alpha_property_slot{ };

		// a temporary model's IClientRenderable: where in the model that part's vtable pointer is, how many
		// slots the vtable has, and how many words of type data stand in front of it. the ghost is drawn
		// untextured through its own copy of it. 0: not known on this OS, and the ghost stays a figure.
		std::ptrdiff_t temp_model_renderable{ };
		std::size_t    renderable_slots{ };
		std::size_t    renderable_vtable_prefix{ };

		// DrawModel, and GetClientModelRenderable, which lets the game draw the model in a batch without DrawModel.
		std::size_t renderable_draw_model_slot{ };
		std::size_t renderable_model_renderable_slot{ };

		// one place in the client that puts an entity somewhere in a named animation, for the direct calls that
		// do it.
		const char*    pose_entity{ };
		std::ptrdiff_t xref_pose_entity_set_origin{ };
		std::ptrdiff_t xref_pose_entity_set_angles{ };
		std::ptrdiff_t xref_pose_entity_lookup_sequence{ };
		std::ptrdiff_t xref_pose_entity_set_sequence{ };
		std::ptrdiff_t xref_pose_entity_set_cycle{ };

		// -- the server's entities, as byte offsets into them --

		std::ptrdiff_t entity_class_name{ };       // string_t m_iClassname
		std::ptrdiff_t entity_flags{ };            // int m_fFlags
		std::ptrdiff_t entity_target_name{ };      // string_t m_iName
		std::ptrdiff_t entity_abs_velocity{ };     // Vector m_vecAbsVelocity
		std::ptrdiff_t entity_abs_origin{ };       // Vector m_vecAbsOrigin
		std::ptrdiff_t player_life_state{ };       // char m_lifeState
		std::ptrdiff_t player_last_command{ };     // CUserCmd m_LastCmd
		std::ptrdiff_t entity_next_think{ };       // int m_nNextThinkTick
		std::ptrdiff_t player_active_weapon{ };    // EHANDLE m_hActiveWeapon
		std::ptrdiff_t player_view_model{ };       // EHANDLE m_hViewModel[ ]
		std::ptrdiff_t player_tick_base{ };        // int m_nTickBase
		std::ptrdiff_t player_game_paused{ };      // bool m_bGamePaused
		std::ptrdiff_t player_command_context{ };  // CUtlVector< CCommandContext > m_CommandContext
		std::ptrdiff_t player_portals_placed{ };   // int, the portals placed statistic
		std::ptrdiff_t portal_is_secondary{ };     // bool, set on the second portal of a pair
		std::ptrdiff_t portal_placed_position{ };  // Vector, where the placement put the portal

		// the trigger view's map triggers (docs/re/map_triggers.md): the slot of CBaseEntity::GetDataDescMap,
		// and the entity's angles and collision box. slot 0: not known on this OS, and the trigger view draws
		// split zones only.
		std::size_t    base_entity_get_data_desc_map_slot{ };
		std::ptrdiff_t entity_abs_angles{ };      // QAngle m_angAbsRotation
		std::ptrdiff_t entity_collision_mins{ };  // m_Collision ( CCollisionProperty ).m_vecMins
		std::ptrdiff_t entity_collision_maxs{ };  // m_Collision.m_vecMaxs

		// CBaseEntity::SetAbsOrigin and SetAbsVelocity, each ( this, const Vector& ): they place a player every
		// tick without a teleport (docs/re/map_triggers.md, "Placing a player").
		const char* base_entity_set_abs_origin{ };
		const char* base_entity_set_abs_velocity{ };

		// the server's global states (docs/re/coop.md, "Coop dialogue flags"): GlobalEntity_GetIndex( name )
		// and GlobalEntity_SetCounter( index, counter ), both cdecl. null: not known on this OS, and the coop
		// reset keeps the dialogue flags.
		const char* global_entity_get_index{ };
		const char* global_entity_set_counter{ };

		// the offset in vstdlib's CCvar of the head of its list of every registered command and variable,
		// linked through ConCommandBase::m_pNext (docs/re/console.md). 0: not known on this OS, and the
		// client's console completes nothing.
		std::ptrdiff_t cvar_command_list{ };

		// the run saves' redirect (docs/re/practice.md): the VFileSystem017 calls the game's save and load make by file
		// name. OpenEx is what IBaseFileSystem::Open forwards to. slot 0 for it: not known on this OS, and the run
		// saves stay off.
		std::size_t file_system_open_ex_slot{ };
		std::size_t file_system_remove_file_slot{ };
		std::size_t file_system_rename_file_slot{ };
		std::size_t file_system_async_write_slot{ };

		// the object's IBaseFileSystem table, with Size( name, path id ) and FileExists.
		std::ptrdiff_t file_system_base_offset{ };
		std::size_t    base_file_system_size_slot{ };
		std::size_t    base_file_system_file_exists_slot{ };

		// -- modpacks (docs/re/modpacks.md) --

		// VFileSystem017's AddVPKFile and RemoveVPKFile, which keep the VPK list every relative open searches before
		// any folder. 0: not known on this OS, and modpacks stay off.
		std::size_t file_system_add_vpk_file_slot{ };
		std::size_t file_system_remove_vpk_file_slot{ };

		// the wait for its async reads, which it runs itself before a search path changes.
		std::size_t file_system_async_finish_all_slot{ };
		std::size_t file_system_find_or_add_file_name_slot{ };

		// VMaterialSystem080's ReloadFilesInList, which reloads the materials and textures whose file a list names.
		std::size_t material_system_reload_files_slot{ };

		// a texture reloaded in place gets new shader API handles when its size or format changed, and a material's
		// shaders keep the old ones in the command buffers they built ("A texture's handles"). marking every material
		// changed makes them build those again at the next draw: four of these walk VMaterialSystem080's materials, and
		// IMaterialInternal's ReportVarChanged marks one. 0: not known on this OS, and a changed texture isn't reloaded
		// in place.
		std::size_t material_system_first_material_slot{ };
		std::size_t material_system_next_material_slot{ };
		std::size_t material_system_invalid_material_slot{ };
		std::size_t material_system_get_material_slot{ };
		std::size_t material_report_var_changed_slot{ };

		// the engine command whose callback reloads every loaded studio model from the file system, called
		// directly (r_flushlod, "Models"). null: not known on this OS, and a changed model shows when the game
		// loads it again.
		const char* model_reload_command{ };

		// -- the engine's sounds (docs/re/modpacks.md "Sounds") --

		// S_StopAllSounds, whose operands name the mixer's globals: its CThreadMutex, the count (int) and list (int16
		// indices) of the active channels, and the array of all sound_max_channels channels.
		const char*    sound_stop_all{ };
		std::ptrdiff_t xref_sound_stop_all_mutex{ };
		std::ptrdiff_t xref_sound_stop_all_active_count{ };
		std::ptrdiff_t xref_sound_stop_all_active_list{ };
		std::ptrdiff_t xref_sound_stop_all_channels{ };
		std::size_t    sound_max_channels{ };

		// CResourcePreloadSound's purge at a map load; a changed sound file gets what it does to one sound, so the file
		// is read again when it next plays. the operand is the table of every sound the engine knows: a CUtlMap by file
		// name handle, with CSfxTable* values. null for it or one of the next three: not known on this OS, and a
		// changed sound that was loaded keeps its old data until a restart.
		const char*    sound_purge{ };
		std::ptrdiff_t xref_sound_purge_sfx_table{ };

		// where the engine starts audiosourcecache. the operand is the pointer to it.
		const char*    sound_cache_init{ };
		std::ptrdiff_t xref_sound_cache_init_cache{ };

		// where audiosourcecache picks the map's or the master header cache (GetInfo). the byte at the xref is the
		// master one's offset in it.
		const char*    sound_header_cache{ };
		std::ptrdiff_t xref_sound_header_cache_master{ };

		// the purge's last step, after the sources are gone: the async wave data cache's flush of every unlocked entry.
		// the operand is the pointer to the cache.
		const char*    sound_wave_cache_flush{ };
		std::ptrdiff_t xref_sound_wave_cache_flush_cache{ };

		// the module that exports the mutex's lock and unlock: tier0's CThreadMutex::Lock and Unlock on Windows. on
		// Linux the engine itself locks the pthread_mutex_t at the mutex's start, so they are libc's.
		const char* sound_mutex_module{ };
		const char* thread_mutex_lock_export{ };
		const char* thread_mutex_unlock_export{ };

		// a CAudioSource's CacheUnload and its deleting destructor.
		std::size_t audio_source_cache_unload_slot{ };
		std::size_t audio_source_delete_slot{ };

		// IEngineSound's EmitAmbientSound, for the menus' sounds while the game is paused (docs/re/menu_sounds.md
		// "Playing while paused"); the bridge checks that it is the interface's slot. the direct call at the xref is
		// the engine's find-or-precache of a sound by name, which returns its CSfxTable. null: not known on this OS,
		// and a menu sound asked for while paused plays when the game resumes.
		const char*    emit_ambient_sound{ };
		std::ptrdiff_t xref_emit_ambient_sound_find{ };

		// while paused the mixer holds every channel but a UI sound's: one whose CSfxTable has sfx_ui_sound set in its
		// byte at sfx_flags, as the engine's VGUI sound path sets it.
		std::ptrdiff_t sfx_flags{ };
		std::uint8_t   sfx_ui_sound{ };

		// -- dialogue_mute (docs/re/dialogue_mute.md); null: not known on this OS, and the row stays off --

		// the mixer's paint of one channel list (cdecl: the list, the end time as two halves, the list's kind, the
		// sample rate and its divisor). detoured, to mix the muted groups' channels at no volume. the callers of this
		// and of the next one hold the mixer's mutex.
		const char* sound_mix_channels{ };
		std::size_t sound_mix_channels_prologue{ };

		// the mix groups' duck and layer trigger update (cdecl, no arguments). detoured, so those channels trigger
		// nothing.
		const char* sound_duck_update{ };
		std::size_t sound_duck_update_prologue{ };

		// S_GetMixGroupIndex. its direct call at the xref looks up a mix group's id by name without the warning; -1
		// when there is none.
		const char*    sound_mixgroup_index{ };
		std::ptrdiff_t xref_sound_mixgroup_index_find{ };

		// in a channel: its volumes as floats (the targets, then the current ones), its mix groups' ids as ints (-1:
		// none), and the volume the duck update sums.
		std::ptrdiff_t channel_volumes{ };
		std::size_t    channel_volume_count{ };
		std::ptrdiff_t channel_mixgroups{ };
		std::size_t    channel_mixgroup_count{ };
		std::ptrdiff_t channel_duck_volume{ };

		// CViewRender::RenderView's direct call of DrawViewModels (client), right after the world and its
		// entities are drawn, so the world overlay can be drawn against the scene's depth
		// (docs/re/world_overlay.md). null: the overlay is drawn whole over the picture.
		const char*    view_models_call{ };
		std::ptrdiff_t xref_view_models_call{ };

		// -- instant savestates (docs/re/savestates.md) --

		// the game's modules, with a space around each name: a savestate copies their writable sections, and their
		// calls are the game's. null: not known on this OS, and savestates use the game's own save.
		const char* game_modules{ };

		// Windows: tier0's allocator, CStdMemAlloc by its RTTI name, and the slots of IMemAlloc the arena takes
		// over. before a slot is patched, it is checked by the bytes of stack arguments its function pops.
		const char* mem_alloc_type{ };
		std::size_t mem_alloc_alloc_debug_slot{ };
		std::size_t mem_alloc_alloc_slot{ };
		std::size_t mem_alloc_realloc_debug_slot{ };
		std::size_t mem_alloc_realloc_slot{ };
		std::size_t mem_alloc_free_debug_slot{ };
		std::size_t mem_alloc_free_slot{ };
		std::size_t mem_alloc_expand_debug_slot{ };
		std::size_t mem_alloc_expand_slot{ };
		std::size_t mem_alloc_get_size_slot{ };
		std::size_t mem_alloc_region_alloc_debug_slot{ };
		std::size_t mem_alloc_region_alloc_slot{ };

		// vstdlib's KeyValues pool, through its KeyValuesSystem( ) export.
		const char* key_values_system_export{ };
		std::size_t key_values_alloc_slot{ };
		std::size_t key_values_free_slot{ };

		// what a savestate stops before it copies: vstdlib's job pool (g_pThreadPool) and the file system's
		// async reads, which file_system_async_finish_all_slot above finishes first.
		const char* thread_pool_export{ };
		std::size_t thread_pool_threads_slot{ };
		std::size_t thread_pool_idle_threads_slot{ };
		std::size_t thread_pool_suspend_slot{ };
		std::size_t thread_pool_resume_slot{ };
		std::size_t file_system_async_suspend_slot{ };
		std::size_t file_system_async_resume_slot{ };

		// IBaseClientDLL::IN_ClearStates, which lets go of held buttons after a restore, and
		// IEngineSound::StopAllSounds( bool ), called before it.
		std::size_t client_clear_input_slot{ };
		std::size_t engine_sound_stop_all_slot{ };

		// CEngine's frame clock, which keeps its value across a restore.
		const char*    engine_type{ };
		std::ptrdiff_t engine_frame_timing{ };
		std::size_t    engine_frame_timing_size{ };

		// the player's held input, which a load leaves as it is (docs/re/savestates.md "Held keys"): code that reads
		// CInputSystem's input states at exactly these offsets. there are input_state_count of them, input_state_stride
		// apart, and each starts with input_state_button_bytes of held-button bits. null for it or key_states: not
		// known on this OS, and a load lets go of every key.
		const char*    input_state_check{ };
		std::ptrdiff_t input_state_buttons{ };
		std::size_t    input_state_stride{ };
		std::size_t    input_state_count{ };
		std::size_t    input_state_button_bytes{ };

		// the engine's key table. the operand at xref_key_states is key 0's flags byte, and the key_state_count
		// keys are key_state_stride apart.
		const char*    key_states{ };
		std::ptrdiff_t xref_key_states{ };
		std::size_t    key_state_stride{ };
		std::size_t    key_state_count{ };

		// the client's kbutton_t, one per split-screen player.
		std::size_t kbutton_size{ };

		// the MP3 decoders (vaudio_miles' CVAudio) and Bink videos a savestate keeps alive. popped bytes of -1:
		// the decoder functions pop nothing to check.
		const char* audio_module{ };
		const char* audio_type{ };
		std::size_t audio_create_decoder_slot{ };
		std::size_t audio_destroy_decoder_slot{ };
		int         audio_decoder_popped_bytes{ -1 };
		const char* bink_module{ };
		const char* bink_open_export{ };
		const char* bink_close_export{ };

		// the material system's layout in this OS's build, from engine/interfaces/material_system.h
		// (docs/re/fixes.md).
		const material_system::layout_t* materials_layout{ };
	};

	// Portal 2's values for the running OS.
	const engine_signatures_t& portal2_engine_signatures( ) noexcept;

}
