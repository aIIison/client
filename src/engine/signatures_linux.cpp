#include "engine_signatures.h"

namespace p2sr::game {

	namespace {

		// Portal 2 on Linux (the native build in bin/linux32 and portal2/bin/linux32). every value has a note
		// in docs/re/engine_events.md ("Linux") or docs/re/renderer.md.
		engine_signatures_t portal2_linux( ) noexcept {
			engine_signatures_t signatures{ };

			// clang-format off: a byte pattern stays one line.

			// the engine bridge.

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
			// ScoreboardTempUpdate 61st.
			signatures.scoreboard_message_type = 60;

			signatures.player_last_command    = 0xe24;
			signatures.player_tick_base       = 0xee8;
			signatures.player_game_paused     = 0xeec;
			signatures.player_command_context = 0xc58;

			// the trigger view's map triggers (docs/re/map_triggers.md): GetDataDescMap one slot later (two
			// destructors), the entity fields 8 bytes later, and typedescription_t 4 bytes longer (inputfunc_t
			// is a member function pointer, 8 bytes on GCC).
			signatures.base_entity_get_data_desc_map_slot = 12;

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

			// instant savestates, docs/re/savestates.md "Linux".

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

			// clang-format on

			return signatures;
		}

	}

	const engine_signatures_t& portal2_engine_signatures( ) noexcept {
		static const engine_signatures_t signatures{ portal2_linux( ) };

		return signatures;
	}

}
