#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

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

	// everything engine/ scans for. the running OS's values are in signatures_windows.cpp or signatures_linux.cpp, and
	// every signature has a note in docs/re/. a null signature, or a slot of 0 where a member says so, isn't known on
	// that OS, and whatever needs it stays off.
	struct engine_signatures_t {
		// -- the engine bridge (docs/re/engine_events.md) --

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

		// INetChannel::GetMsgHandler, after a destructor pair on GCC (docs/re/coop_spawn.md).
		std::size_t net_channel_get_msg_handler_slot{ };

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

		// CBasePlayer::ProcessUsercmds( commands, count, total, dropped, paused ), which every player class shares.
		// each batch of user commands a player sends reaches it before the server runs them, so it is detoured to see
		// every command and not only the last one (docs/re/input_hud.md). null: the bridge sees one per tick.
		const char* player_process_usercmds{ };
		std::size_t player_process_usercmds_prologue{ };

		// ScoreboardTempUpdate's user message type: its place in the game's RegisterUserMessages, which server
		// and client share. -1: not known on this OS, and coop finishes aren't seen.
		std::int32_t scoreboard_message_type{ -1 };

		// -- the server's entities --

		// byte offsets of the fields the data map doesn't have; it gives the others (interfaces/server.h).

		std::ptrdiff_t player_last_command{ };     // CUserCmd m_LastCmd
		std::ptrdiff_t player_tick_base{ };        // int m_nTickBase
		std::ptrdiff_t player_game_paused{ };      // bool m_bGamePaused
		std::ptrdiff_t player_command_context{ };  // CUtlVector< CCommandContext > m_CommandContext

		// CBaseEntity::GetDataDescMap (docs/re/entity_fields.md). 0: not known on this OS, and no field the data
		// map names can be read.
		std::size_t base_entity_get_data_desc_map_slot{ };

		// CBaseEntity::SetAbsOrigin and SetAbsVelocity, each ( this, const Vector& ): they place a player every
		// tick without a teleport (docs/re/map_triggers.md, "Placing a player").
		const char* base_entity_set_abs_origin{ };
		const char* base_entity_set_abs_velocity{ };

		// the server's global states (docs/re/coop.md, "Coop dialogue flags"): GlobalEntity_GetIndex( name )
		// and GlobalEntity_SetCounter( index, counter ), both cdecl. null: not known on this OS, and the coop
		// reset keeps the dialogue flags.
		const char* global_entity_get_index{ };
		const char* global_entity_set_counter{ };

		// -- instant savestates (docs/re/savestates.md) --

		// the player's held input, which a load leaves as it is ("Held keys"): code that reads CInputSystem's
		// input_state_count states, input_state_stride apart, each starting with input_state_button_bytes of button
		// bits. null for it or key_states: not known on this OS, and a load lets go of all keys.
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
	};

	// Portal 2's values for the running OS.
	const engine_signatures_t& portal2_engine_signatures( ) noexcept;

}
