#include "engine_signatures.h"

namespace p2sr::game {

	namespace {

		// Portal 2 build 23973718 on Windows.
		engine_signatures_t portal2_windows( ) noexcept {
			engine_signatures_t signatures{ };

			// clang-format off: a byte pattern stays one line.

			// the engine bridge; every value has a note in docs/re/engine_events.md.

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
			signatures.scoreboard_message_type = 60;

			signatures.player_last_command    = 0xe0c;
			signatures.player_tick_base       = 0xed0;
			signatures.player_game_paused     = 0xed4;
			signatures.player_command_context = 0xc40;

			// the gel on a surface: docs/re/paint.md.
			signatures.engine_server_sphere_trace_paint_surface_slot = 131;

			// a box moved through the world: docs/re/traces.md.
			signatures.engine_trace_trace_ray_slot        = 5;
			signatures.handle_entity_get_ref_ehandle_slot = 2;

			// the map triggers' entity fields: docs/re/map_triggers.md.
			signatures.base_entity_get_data_desc_map_slot = 11;

			// placing a player (docs/re/map_triggers.md).
			signatures.base_entity_set_abs_origin   = "55 8B EC 83 EC 3C 56 57 8B F1 E8 ? ? ? ? 8B 7D";
			signatures.base_entity_set_abs_velocity = "55 8B EC 83 EC 18 56 57 8B 7D ? F3 0F 10 07";

			// the server's global states (docs/re/coop.md).
			signatures.global_entity_get_index   = "55 8B EC 51 8B 45 08 50 8D 4D FC 51 B9 ? ? ? ? E8 ? ? ? ? 66 8B 55 FC B8 FF FF 00 00 66 3B D0 74 27 A1 ? ? ? ? 48 78 1F 56 8B 35";
			signatures.global_entity_set_counter = "55 8B EC 80 3D ? ? ? ? 00 75 1F 8B 45 08 85 C0 78 18 3B 05 ? ? ? ? 7D 10 8B 4D 0C 8B 15 ? ? ? ? 8D 04 40 89 4C 82 08 5D C3";

			// the list of commands and variables: docs/re/console.md.

			// instant savestates, docs/re/savestates.md.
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

			// clang-format on

			return signatures;
		}

	}

	const engine_signatures_t& portal2_engine_signatures( ) noexcept {
		static const engine_signatures_t signatures{ portal2_windows( ) };

		return signatures;
	}

}
