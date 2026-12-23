#include "tests.h"
#include <memory>
#include <cmath>
#include <vector>
#include <string>
#include <initializer_list>
#include <algorithm>
#include <iterator>

#include "abi.h"
#include "aliases.h"
#include "bridge/bridge_logic.h"
#include "console_commands.h"
#include "bridge/coop_logic.h"
#include "bridge/game_config.h"
#include "ticks.h"
#include "detour.h"
#include "engine_signatures.h"
#include "functor.h"
#include "bridge/held_buttons.h"
#include "bridge/held_input.h"
#include "savestates/arena.h"
#include "savestates/kept_memory.h"
#include "world/map_entities.h"
#include "assets/mixgroup_mute.h"
#include "mod_console.h"
#include "bridge/online_guest.h"
#include "bridge/save_redirect.h"
#include "bridge/string_table_copy.h"
#include "steam_user.h"
#include "text.h"
#include "world/world_draw.h"
#include "world/world_view.h"
#include "game_profile.h"
#include "interfaces.h"
#include "os.h"
#include "pattern.h"
#include "tier1.h"
#include "vmt.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>

namespace p2sr::tests {
	namespace {
		// the interface slots and console ABI other areas rely on, and a base
		// game profile whose signatures parse. a null field is unavailable on
		// this OS, so only filled fields are checked.
		bool test_interface_abi_contract( ) {
			static_assert( sdk::IVEngineClient::get_screen_size_slot == 5 );
			static_assert( sdk::IVEngineClient::get_max_clients_slot == 20 );
			static_assert( sdk::IEngineVGui::paint_slot == 14 );
			static_assert( sdk::ISurface::get_font_tall_slot == 72 );
			static_assert( sdk::ISurface::get_kerned_char_width_slot == 147 );
			static_assert( sdk::ISurface::draw_colored_text_slot == 160 );
			static_assert( sdk::ICvar::register_con_command_slot == 9 );
			static_assert( sdk::ICvar::unregister_con_command_slot == 10 );
			static_assert( sdk::ICvar::find_command_base_slot == 13 );
			static_assert( sdk::ICvar::install_global_change_callback_slot == 19 );
			static_assert( sdk::ICvar::remove_global_change_callback_slot == 20 );
			static_assert( sizeof( UtlLinkedListElem_t< int > ) == 8 );

			// the profile has every part and a name.
			const auto& portal2 = game::portal2( );
			if( !portal2.name || !portal2.name[ 0 ] || !portal2.engine || !portal2.platform || !portal2.fixes ||
			    !portal2.frontend )
				return false;

			// no module name is filled but empty.
			const game::engine_signatures_t& engine = *portal2.engine;
			const char* const                names[]{
                engine.engine_module,          engine.input_system_module, engine.client_module,
                engine.material_system_module, engine.surface_module,      engine.vgui_module,
                engine.shader_api_module,      engine.dxvk_d3d9_module,    engine.vulkan_module,
                engine.vstdlib_module,         engine.tier0_module,        engine.con_color_msg_export };
			for( const char* name : names ) {
				if( name && !name[ 0 ] )
					return false;
			}

			// the client path uses '/' on every OS; os/ converts.
			if( engine.client_path && ( !engine.client_path[ 0 ] || std::strchr( engine.client_path, '\\' ) ) )
				return false;

			return !engine.dxvk_device || !pattern::parse( engine.dxvk_device ).empty( );
		}

		// the engine drives a functor only through vtable slots 0 (AddRef),
		// 1 (Release), and 3 (Run); the last Release must destroy it.
		bool test_functor_abi( ) {
			struct probe_t final : sdk::Functor< probe_t > {
				probe_t( int* runs, int* destroyed ) noexcept : m_runs{ runs }, m_destroyed{ destroyed } {
				}

				~probe_t( ) {
					++*m_destroyed;
				}

				void Run( ) override {
					++*m_runs;
				}

				int* m_runs;
				int* m_destroyed;
			};

			// two references: the one it starts with and one added.
			int   runs = 0, destroyed = 0;
			auto* probe = new probe_t( &runs, &destroyed );
			if( call_virtual< int >( probe, 0 ) != 2 )
				return false;

			// run it, then release both: the last release destroys it.
			call_virtual< void >( probe, 3 );

			if( call_virtual< int >( probe, 1 ) != 1 || destroyed != 0 )
				return false;

			return runs == 1 && call_virtual< int >( probe, 1 ) == 0 && destroyed == 1;
		}

		// the engine bridge's interface slots (docs/re/engine_events.md).
		bool test_bridge_slots( ) {
			static_assert( sdk::IVEngineClient::get_local_player_slot == 12 );
			static_assert( sdk::IVEngineClient::is_in_game_slot == 25 );
			static_assert( sdk::IVEngineClient::is_connected_slot == 26 );
			static_assert( sdk::IVEngineClient::is_drawing_loading_image_slot == 27 );
			static_assert( sdk::IVEngineClient::get_level_name_short_slot == 53 );
			static_assert( sdk::IVEngineClient::is_playing_demo_slot == 78 );
			static_assert( sdk::IVEngineClient::is_recording_demo_slot == 79 );
			static_assert( sdk::IVEngineClient::is_paused_slot == 86 );
			static_assert( sdk::IVEngineClient::is_split_screen_active_slot == 132 );
			static_assert( sdk::IVEngineClient::key_binding_for_key_slot == 22 );
			static_assert( sdk::IMaterialSystem::get_current_config_slot == 21 );
			static_assert( sdk::IBaseClientDLL::shutdown_slot == 4 );
			static_assert( sdk::IBaseClientDLL::level_init_post_entity_slot == 6 );
			static_assert( sdk::IBaseClientDLL::level_shutdown_slot == 7 );
			static_assert( sdk::IBaseClientDLL::hud_update_slot == 11 );
			static_assert( sdk::IBaseClientDLL::frame_stage_notify_slot == 35 );
			static_assert( sdk::IServerGameDLL::game_frame_slot == 4 );
			static_assert( sdk::IPlayerInfoManager::get_global_vars_slot == 1 );

			// the coop guest's (docs/re/coop.md): no destructor in these
			// interfaces, so the same on both compilers.
			static_assert( sdk::IBaseClientDLL::get_all_classes_slot == 8 );
			static_assert( sdk::IBaseClientDLL::dispatch_user_message_slot == 36 );
			static_assert( sdk::IClientEntityList::get_client_networkable_slot == 0 );
			static_assert( sdk::IClientEntityList::get_client_entity_slot == 3 );
			static_assert( sdk::IClientEntityList::get_highest_entity_index_slot == 6 );
			static_assert( sdk::IClientNetworkable::get_client_class_slot == 2 );
			static_assert( sdk::IVEngineServer::client_command_slot == 39 );
			static_assert( sdk::IVEngineServer::get_client_convar_value_slot == 55 );

			// the coop connection's (docs/re/coop.md "Connection quality").
			static_assert( sdk::IVEngineClient::get_net_channel_info_slot == 74 );
			static_assert( sdk::IVEngineServer::get_player_net_info_slot == 21 );
			static_assert( sdk::INetChannelInfo::get_avg_latency_slot == 10 );
			static_assert( sdk::INetChannelInfo::get_avg_loss_slot == 11 );
			static_assert( sdk::INetChannelInfo::get_avg_choke_slot == 12 );

			// ScoreboardTempUpdate is the 61st user message on both sides; the
			// model lookup sits after the destructor (one slot on MSVC, two on
			// GCC) or is unavailable.
			const game::engine_signatures_t& signatures = game::portal2_engine_signatures( );
			if( signatures.scoreboard_message_type != 60 )
				return false;

			const std::size_t model_index = signatures.model_info_get_model_index_slot;
			if( model_index != 0 && model_index != 2 && model_index != 3 )
				return false;

			// MSVC: after IHandleEntity's three slots and GetCollideable and
			// GetNetworkable; GCC adds a destructor pair in front.
			const std::size_t base_entity = game::portal2_engine_signatures( ).server_unknown_get_base_entity_slot;
			if( base_entity != 5 && base_entity != 6 )
				return false;

			static_assert( sizeof( sdk::variant_t ) == 20 );
			static_assert( offsetof( sdk::variant_t, fieldType ) == 16 );
			static_assert( offsetof( sdk::CGlobalVars, interval_per_tick ) == 0x1c );

			return true;
		}

		// a signature parses, and every byte the code reads at an offset into it lies inside it: operands are 4 bytes,
		// and a detour moves only covered bytes, which may be wildcards (relocated addresses are copied as they are).
		bool signature_holds( const char* signature, std::ptrdiff_t operand, std::size_t covered ) {
			if( !signature )
				return true;

			const pattern::bytes_t bytes = pattern::parse( signature );
			if( bytes.empty( ) )
				return false;

			if( operand && ( operand < 0 || static_cast< std::size_t >( operand ) + 4 > bytes.size( ) ) )
				return false;

			return covered <= bytes.size( );
		}

		// the ghost's renderable vtable copy: DrawModel and
		// GetClientModelRenderable inside it, and the copy (type data in
		// front) within what the model keeps.
		bool renderable_slots_fit( const game::engine_signatures_t& engine ) {
			return !( engine.temp_model_renderable &&
			          ( engine.renderable_draw_model_slot >= engine.renderable_slots ||
			            engine.renderable_model_renderable_slot >= engine.renderable_slots ||
			            engine.renderable_model_renderable_slot == engine.renderable_draw_model_slot ||
			            engine.renderable_vtable_prefix < 1 || engine.renderable_vtable_prefix > 2 ||
			            engine.renderable_vtable_prefix + engine.renderable_slots > 64 ) );
		}

		// the recorder's load right before the operand: `mov ecx, [imm32]`
		// (8B 0D, MSVC) or `mov eax, [imm32]` (A1, GCC); and its four slots differ.
		bool demo_recorder_holds( const game::engine_signatures_t& engine ) {
			if( !engine.client_state_disconnect )
				return true;

			const pattern::bytes_t bytes = pattern::parse( engine.client_state_disconnect );
			const auto operand = static_cast< std::size_t >( engine.xref_client_state_disconnect_demo_recorder );
			const bool mov_ecx = operand >= 2 && !bytes[ operand - 2 ].m_wildcard &&
			                     bytes[ operand - 2 ].m_value == 0x8b && bytes[ operand - 1 ].m_value == 0x0d;

			const bool mov_eax = operand >= 1 && !bytes[ operand - 1 ].m_wildcard &&
			                     bytes[ operand - 1 ].m_value == 0xa1;
			if( !mov_ecx && !mov_eax )
				return false;

			const std::size_t slots[]{
			    engine.demo_recorder_get_recording_tick_slot, engine.demo_recorder_start_recording_slot,
			    engine.demo_recorder_is_recording_slot, engine.demo_recorder_stop_recording_slot };

			for( std::size_t first = 0; first < 4; ++first ) {
				for( std::size_t second = first + 1; second < 4; ++second ) {
					if( slots[ first ] == slots[ second ] )
						return false;
				}
			}

			return true;
		}

		// a detour moves whole bytes the signature fixes, and enough for a jump.
		bool prologues_fit( const game::engine_signatures_t& engine ) {
			const std::size_t prologues[]{
			    engine.accept_input ? engine.accept_input_prologue : Detour::min_prologue,
			    engine.portal_placement ? engine.portal_placement_prologue : Detour::min_prologue,
			    engine.coop_start ? engine.coop_start_prologue : Detour::min_prologue,
			    engine.player_process_usercmds ? engine.player_process_usercmds_prologue : Detour::min_prologue };

			for( const std::size_t prologue : prologues ) {
				if( prologue < Detour::min_prologue || prologue > Detour::max_prologue )
					return false;
			}

			return true;
		}

		// the entity offsets go with the server signatures.
		bool entity_offsets_filled( const game::engine_signatures_t& engine ) {
			if( !engine.accept_input )
				return true;

			const std::ptrdiff_t offsets[]{ engine.entity_class_name,   engine.entity_flags,
			                                engine.entity_target_name,  engine.entity_abs_velocity,
			                                engine.entity_abs_origin,   engine.player_life_state,
			                                engine.player_last_command, engine.player_portals_placed,
			                                engine.portal_is_secondary, engine.portal_placed_position };

			for( const std::ptrdiff_t offset : offsets ) {
				if( offset <= 0 )
					return false;
			}

			return true;
		}

		// the shape of every bridge signature: a null one is unavailable on
		// this OS, and a filled one must be usable.
		bool test_bridge_signatures( ) {
			// every signature parses and holds the bytes read or moved inside it.
			const game::engine_signatures_t& engine = *game::portal2( ).engine;
			if( !signature_holds( engine.client_state_disconnect, engine.xref_client_state_disconnect_demo_recorder,
			                      0 ) ||
			    !signature_holds( engine.client_hud_update, engine.xref_client_hud_update_globals, 0 ) ||
			    !signature_holds( engine.cm_end_touch, engine.xref_cm_end_touch_sad_horn, 0 ) ||
			    !signature_holds( engine.update_seconds_taken, engine.xref_update_seconds_taken_seconds, 0 ) ||
			    !signature_holds( engine.temp_models, engine.xref_temp_models_global, 0 ) ||
			    !signature_holds( engine.pose_entity, engine.xref_pose_entity_set_cycle + 1, 0 ) ||
			    !signature_holds( engine.accept_input, 0, engine.accept_input_prologue ) ||
			    !signature_holds( engine.portal_placement, 0, engine.portal_placement_prologue ) ||
			    !signature_holds( engine.coop_start, 0, 0 ) ||
			    !signature_holds( engine.player_process_usercmds, 0, engine.player_process_usercmds_prologue ) ||
			    !signature_holds( engine.base_entity_set_abs_origin, 0, 0 ) ||
			    !signature_holds( engine.base_entity_set_abs_velocity, 0, 0 ) )
				return false;

			// then what goes with them.
			if( !renderable_slots_fit( engine ) || !demo_recorder_holds( engine ) || !prologues_fit( engine ) ||
			    !entity_offsets_filled( engine ) )
				return false;

			return !engine.accept_input || ( engine.server_module && engine.server_module[ 0 ] );
		}

		bool test_ticks_from_seconds( ) {
			constexpr float interval = 1.0f / 60.0f;

			// the game adds one interval per tick to a float. over a minute the sum still rounds back to the tick;
			// longer runs drift, and the event then reports the game's own count, which is what it submits.
			float seconds = 0.0f;

			for( int tick = 0; tick < 60 * 60; ++tick )
				seconds += interval;

			// the sum rounds to its tick, fractions to the nearest, bad input to 0.
			return ticks_from_seconds( seconds, interval ) == 60 * 60 && ticks_from_seconds( 0.0f, interval ) == 0 &&
			       ticks_from_seconds( interval * 0.4f, interval ) == 0 &&
			       ticks_from_seconds( interval * 0.6f, interval ) == 1 && ticks_from_seconds( 1.0f, 0.0f ) == 0 &&
			       ticks_from_seconds( -1.0f, interval ) == 0;
		}

		// a ScoreboardTempUpdate time back to ticks: the server truncates the
		// seconds * 100, and the float sum of the intervals may sit just under
		// a whole cent, one cent short.
		bool test_ticks_from_centiseconds( ) {
			constexpr float interval = 1.0f / 60.0f;

			// every whole tick up to a million, also one cent short where the server's truncation can lose it.
			for( std::int32_t ticks = 0; ticks <= 1000000; ++ticks ) {
				const auto centiseconds =
				    static_cast< std::int32_t >( static_cast< std::int64_t >( ticks ) * 100 / 60 );
				if( ticks_from_centiseconds( centiseconds, interval ) != ticks )
					return false;

				if( ticks && ticks % 3 == 0 && ticks_from_centiseconds( centiseconds - 1, interval ) != ticks )
					return false;
			}

			// the game's own float sum for a minute, as the server sends it.
			float seconds = 0.0f;

			for( int tick = 0; tick < 60 * 60; ++tick )
				seconds += interval;

			return ticks_from_centiseconds( static_cast< std::int32_t >( seconds * 100.0f ), interval ) == 60 * 60 &&
			       ticks_from_centiseconds( 100, 0.0f ) == 0 && ticks_from_centiseconds( -1, interval ) == 0;
		}

		// the end node's skin: 3 none, 2 the second team, 1 the first, 0 both.
		bool test_cm_end_flags( ) {
			// every skin from 0 to 3 sets both flags, others are refused.
			cm_end_flags_t flags{ true, true };
			if( !cm_end_flags_from_skin( 3, flags ) || flags.m_first || flags.m_second )
				return false;

			if( !cm_end_flags_from_skin( 2, flags ) || flags.m_first || !flags.m_second )
				return false;

			if( !cm_end_flags_from_skin( 1, flags ) || !flags.m_first || flags.m_second )
				return false;

			if( !cm_end_flags_from_skin( 0, flags ) || !flags.m_first || !flags.m_second )
				return false;

			return !cm_end_flags_from_skin( 4, flags ) && !cm_end_flags_from_skin( -1, flags );
		}

		// a guest's buttons from its button commands: two keys hold a button until both let go, a press and release
		// within a frame is seen once, a console release lets go of every key, and each splitscreen slot keeps its own.
		bool test_client_buttons( ) {
			// button commands are told apart from other text.
			std::size_t jump{ }, forward{ };
			bool        down{ }, up{ true };
			const bool  names =
			    parse_button_command( "+jump", jump, down ) && down &&
			    parse_button_command( "-forward", forward, up ) && !up && client_buttons[ jump ].m_bit == button_jump &&
			    client_buttons[ forward ].m_bit == button_forward && !parse_button_command( "+jumpy", jump, down ) &&
			    !parse_button_command( "jump", jump, down ) && !parse_button_command( nullptr, jump, down );

			ClientButtons buttons;

			// W and Up both on +forward: held until both are up.
			buttons.command( 0, forward, true, "87" );
			buttons.command( 0, forward, true, "88" );
			buttons.command( 0, forward, false, "87" );
			const bool two_keys = buttons.held( 0 ) == button_forward;
			buttons.command( 0, forward, false, "88" );
			const bool released = buttons.held( 0 ) == 0 && buttons.take_seen( 0 ) == button_forward &&
			                      buttons.take_seen( 0 ) == 0;

			// a scroll-wheel jump: down and up between two frames.
			buttons.command( 0, jump, true, "112" );
			buttons.command( 0, jump, false, "112" );
			const bool scroll = buttons.held( 0 ) == 0 && buttons.take_seen( 0 ) == button_jump &&
			                    buttons.take_seen( 0 ) == 0;

			// typed: "+jump" then "-jump" with no key; a typed release lets go of a key too.
			buttons.command( 0, jump, true, nullptr );
			const bool typed = buttons.held( 0 ) == button_jump;
			buttons.command( 0, forward, true, "87" );
			buttons.command( 0, forward, false, "" );
			buttons.command( 0, jump, false, "" );
			const bool unstuck = buttons.held( 0 ) == 0;

			// slot 1 (cmd2) apart from slot 0; a bad slot or button changes nothing.
			buttons.take_seen( 0 );
			buttons.command( 1, jump, true, "5" );
			buttons.command( 2, jump, true, "5" );
			buttons.command( 0, client_button_count, true, "5" );
			const bool slots = buttons.held( 1 ) == button_jump && buttons.held( 0 ) == 0 &&
			                   buttons.take_seen( 0 ) == 0 && buttons.take_seen( 1 ) == button_jump;

			// opposite buttons give a move of one way, the other or none.
			const bool move = button_move( button_forward, button_forward, button_back ) == 1.0f &&
			                  button_move( button_back, button_forward, button_back ) == -1.0f &&
			                  button_move( button_forward | button_back, button_forward, button_back ) == 0.0f;
			if( !( names && two_keys && released && scroll && typed && unstuck && slots && move ) )
				std::printf( "  names=%d two_keys=%d released=%d scroll=%d typed=%d unstuck=%d slots=%d move=%d\n",
				             names, two_keys, released, scroll, typed, unstuck, slots, move );

			return names && two_keys && released && scroll && typed && unstuck && slots && move;
		}

		// networked fields from synthetic receive tables: own fields first,
		// nested offsets add up, a path walks into an embedded table.
		bool test_recv_prop_offset( ) {
			// three tables: statistics and a base, both reached from the player's.
			sdk::RecvProp stats_props[ 2 ]{ };
			stats_props[ 0 ].m_pVarName = "iNumPortalsPlaced";
			stats_props[ 0 ].m_Offset   = 4;
			stats_props[ 1 ].m_pVarName = "fNumSecondsTaken";
			stats_props[ 1 ].m_Offset   = 0xc;
			sdk::RecvTable stats{ stats_props, 2, nullptr, "DT_PortalPlayerStatistics", false, false };

			sdk::RecvProp base_props[ 2 ]{ };
			base_props[ 0 ].m_pVarName = "m_iTeamNum";
			base_props[ 0 ].m_Offset   = 0xf0;
			base_props[ 1 ].m_pVarName = "m_nSkin";
			base_props[ 1 ].m_Offset   = 0x200;
			sdk::RecvTable base{ base_props, 2, nullptr, "DT_BaseEntity", false, false };

			sdk::RecvProp player_props[ 3 ]{ };
			player_props[ 0 ].m_pVarName   = "baseclass";
			player_props[ 0 ].m_pDataTable = &base;
			player_props[ 1 ].m_pVarName   = "m_StatsThisLevel";
			player_props[ 1 ].m_pDataTable = &stats;
			player_props[ 1 ].m_Offset     = 0x23c8;
			player_props[ 2 ].m_pVarName   = "m_nSkin";
			player_props[ 2 ].m_Offset     = 0x300;
			sdk::RecvTable player{ player_props, 3, nullptr, "DT_Portal_Player", false, false };

			// each path gives its summed offset, anything else -1.
			return recv_prop_offset( &player, "m_StatsThisLevel.fNumSecondsTaken" ) == 0x23c8 + 0xc &&
			       recv_prop_offset( &player, "m_StatsThisLevel.iNumPortalsPlaced" ) == 0x23c8 + 4 &&
			       recv_prop_offset( &player, "m_iTeamNum" ) == 0xf0 &&
			       recv_prop_offset( &player, "m_nSkin" ) == 0x300 &&
			       recv_prop_offset( &player, "m_StatsThisLevel" ) == 0x23c8 &&
			       recv_prop_offset( &player, "m_StatsThisLevel.m_iTeamNum" ) == -1 &&
			       recv_prop_offset( &player, "m_nSkin.x" ) == -1 && recv_prop_offset( &player, "m_iTeam" ) == -1 &&
			       recv_prop_offset( &player, ".m_nSkin" ) == -1 && recv_prop_offset( &player, "" ) == -1 &&
			       recv_prop_offset( nullptr, "m_nSkin" ) == -1;
		}

		bool test_find_client_class( ) {
			// three classes in a list.
			sdk::ClientClass portal{ nullptr, nullptr, "CProp_Portal", nullptr, nullptr, 2 };
			sdk::ClientClass animating{ nullptr, nullptr, "CBaseAnimating", nullptr, &portal, 1 };
			sdk::ClientClass player{ nullptr, nullptr, "CPortal_Player", nullptr, &animating, 0 };

			// found by exact name only.
			return find_client_class( &player, "CProp_Portal" ) == &portal &&
			       find_client_class( &player, "CPortal_Player" ) == &player &&
			       !find_client_class( &player, "CProp_Portal2" ) && !find_client_class( nullptr, "CProp_Portal" ) &&
			       !find_client_class( &player, nullptr );
		}

		// the setting's value and the host's sync lines.
		bool test_coop_text( ) {
			// a protocol number is read from the setting's text.
			std::int32_t protocol{ };
			if( !parse_coop_protocol( "1", protocol ) || protocol != 1 || !parse_coop_protocol( "12", protocol ) ||
			    protocol != 12 )
				return false;

			// anything that isn't a whole positive number is refused.

			for( const char* bad : { "", "0", "01", "-1", "1a", " 1", "99999999999" } ) {
				if( parse_coop_protocol( bad, protocol ) )
					return false;
			}

			if( parse_coop_protocol( nullptr, protocol ) )
				return false;

			// a sync line can't end or add a command.
			if( !coop_line_safe( "start 120 sp_a1_intro1" ) )
				return false;

			for( const char* bad : { "", "a;quit", "a\"b", "a\nb", "a\tb" } ) {
				if( coop_line_safe( bad ) )
					return false;
			}

			// the longest line passes, one more byte doesn't.
			std::string line( max_coop_line, 'a' );

			if( !coop_line_safe( line.c_str( ) ) )
				return false;

			line += 'a';
			return !coop_line_safe( line.c_str( ) ) && !coop_line_safe( nullptr ) && handle_index( 0x00050003u ) == 3;
		}

		// the host learns from the setting and says hello once; a stock guest
		// is taken for stock after ten seconds; a guest that leaves is asked again.
		bool test_coop_partner_host( ) {
			CoopPartnerTracker coop;

			// no role, no partner.
			coop.frame( coop_role_t::none, false, false, 0.0f );

			if( coop.partner( ) != coop_partner_t::none )
				return false;

			// hosting: unknown until a guest is in, and stock ten seconds after.
			coop.frame( coop_role_t::host, false, false, 1.0f );

			if( coop.partner( ) != coop_partner_t::unknown || coop.host_setting( "1" ) )
				return false;

			coop.frame( coop_role_t::host, false, true, 2.0f );

			if( coop.host_setting( "" ) || coop.partner( ) != coop_partner_t::unknown )
				return false;

			coop.frame( coop_role_t::host, false, true, 11.9f );

			if( coop.partner( ) != coop_partner_t::unknown )
				return false;

			coop.frame( coop_role_t::host, false, true, 12.0f );

			if( coop.partner( ) != coop_partner_t::stock || coop.protocol( ) != 0 )
				return false;

			// a late setting still counts; the hello goes once.
			if( !coop.host_setting( "1" ) || coop.partner( ) != coop_partner_t::p2sr || coop.protocol( ) != 1 ||
			    coop.host_setting( "1" ) )
				return false;

			if( coop.host_setting( "" ) || coop.partner( ) != coop_partner_t::stock )
				return false;

			// the guest left: the next one is asked and greeted again.
			coop.frame( coop_role_t::host, false, false, 13.0f );

			if( coop.partner( ) != coop_partner_t::unknown )
				return false;

			coop.frame( coop_role_t::host, false, true, 14.0f );

			if( !coop.host_setting( "2" ) || coop.protocol( ) != 2 )
				return false;

			// splitscreen has no channel.
			coop.frame( coop_role_t::host, true, true, 15.0f );
			return coop.partner( ) == coop_partner_t::splitscreen && !coop.host_setting( "1" ) &&
			       !coop.guest_hello( 1 ) && coop.protocol( ) == 0;
		}

		// a stock guest's setting is read host_setting_reads times, then no more until it comes back; a late setting
		// inside that counts, and a P2SR guest is read on, whatever it said before.
		bool test_coop_partner_reads( ) {
			CoopPartnerTracker coop;
			coop.frame( coop_role_t::host, false, true, 0.0f );

			// every read but the last comes back empty, then one with the setting.
			for( std::uint32_t read = 1; read < CoopPartnerTracker::host_setting_reads; ++read ) {
				if( !coop.host_reads_setting( ) || coop.host_setting( "" ) )
					return false;
			}

			if( !coop.host_setting( "3" ) || coop.partner( ) != coop_partner_t::p2sr )
				return false;

			// and a P2SR guest is read on past the cap.
			for( std::uint32_t read = 0; read < CoopPartnerTracker::host_setting_reads; ++read )
				coop.host_setting( "3" );

			if( !coop.host_reads_setting( ) )
				return false;

			// a P2SR guest's reads never spend the cap: one that doesn't parse
			// for a moment makes it stock, and the next read P2SR again.
			coop.host_setting( "" );

			if( coop.partner( ) != coop_partner_t::stock || !coop.host_reads_setting( ) )
				return false;

			coop.host_setting( "3" );

			if( coop.partner( ) != coop_partner_t::p2sr || coop.protocol( ) != 3 )
				return false;

			// a guest that comes back silent is stock once the reads are spent.
			coop.frame( coop_role_t::host, false, false, 1.0f );
			coop.frame( coop_role_t::host, false, true, 2.0f );

			for( std::uint32_t read = 0; read < CoopPartnerTracker::host_setting_reads; ++read )
				coop.host_setting( "" );

			coop.frame( coop_role_t::host, false, true, 13.0f );

			if( coop.host_reads_setting( ) || coop.host_setting( "3" ) || coop.partner( ) != coop_partner_t::stock )
				return false;

			// it reconnects: read again.
			coop.frame( coop_role_t::host, false, false, 14.0f );
			coop.frame( coop_role_t::host, false, true, 15.0f );

			return coop.host_reads_setting( ) && coop.host_setting( "3" );
		}

		// the guest counts only the time it plays, and the hello wins.
		bool test_coop_partner_guest( ) {
			CoopPartnerTracker coop;

			// a guest doesn't read the host's setting.
			coop.frame( coop_role_t::guest, false, false, 0.0f );

			if( coop.partner( ) != coop_partner_t::unknown || coop.host_setting( "1" ) )
				return false;

			// some seconds in and out of the game: still unknown.
			coop.frame( coop_role_t::guest, false, true, 30.0f );
			coop.frame( coop_role_t::guest, false, false, 35.0f );
			coop.frame( coop_role_t::guest, false, true, 50.0f );
			coop.frame( coop_role_t::guest, false, true, 59.0f );

			if( coop.partner( ) != coop_partner_t::unknown )
				return false;

			// the hello, with a protocol, makes the host P2SR and it stays.
			if( coop.guest_hello( 0 ) || !coop.guest_hello( 1 ) || coop.partner( ) != coop_partner_t::p2sr ||
			    coop.protocol( ) != 1 )
				return false;

			coop.frame( coop_role_t::guest, false, true, 70.0f );

			if( coop.partner( ) != coop_partner_t::p2sr )
				return false;

			// a new connection starts over, and a silent host is stock.
			coop.frame( coop_role_t::none, false, false, 71.0f );
			coop.frame( coop_role_t::guest, false, true, 72.0f );
			coop.frame( coop_role_t::guest, false, true, 82.0f );

			return coop.partner( ) == coop_partner_t::stock &&
			       std::strcmp( coop_partner_name( coop_partner_t::stock ), "stock" ) == 0;
		}

		// a net channel with INetChannelInfo's first 13 slots: each
		// average answers with its flow in the tenths, so the test sees which
		// flow was read.
		struct fake_channel_t {
			fake_channel_t( float latency, float loss, float choke ) noexcept
			    : m_latency{ latency }, m_loss{ loss }, m_choke{ choke } {
			}

			float m_latency;
			float m_loss;
			float m_choke;

			virtual void unused0( ) {
			}

			virtual void unused1( ) {
			}

			virtual void unused2( ) {
			}

			virtual void unused3( ) {
			}

			virtual void unused4( ) {
			}

			virtual void unused5( ) {
			}

			virtual void unused6( ) {
			}

			virtual void unused7( ) {
			}

			virtual void unused8( ) {
			}

			virtual void unused9( ) {
			}

			virtual float GetAvgLatency( int flow ) {
				return m_latency + 0.1f * static_cast< float >( flow );
			}

			virtual float GetAvgLoss( int flow ) {
				return m_loss + 0.1f * static_cast< float >( flow );
			}

			virtual float GetAvgChoke( int flow ) {
				return m_choke + 0.1f * static_cast< float >( flow );
			}
		};

		// the connection reads ping out, loss in and the server's choke: the host's outgoing flow, the guest's incoming
		// one; no channel is a waiting host or split screen, and numbers out of range are kept in it.
		bool test_coop_connection( ) {
			// a channel with known numbers.
			fake_channel_t channel{ 0.04f, 0.0f, 0.0f };
			auto*          info = reinterpret_cast< sdk::INetChannelInfo* >( &channel );
			const auto     near = []( float value, float expected ) { return std::fabs( value - expected ) < 1e-4f; };

			// each role reads its own flow.
			const coop_connection_t host  = read_coop_connection( coop_role_t::host, false, info );
			const coop_connection_t guest = read_coop_connection( coop_role_t::guest, false, info );
			const coop_connection_t local = read_coop_connection( coop_role_t::host, true, info );
			const bool              flows = host.m_link == coop_link_t::online && near( host.m_latency, 0.04f ) &&
			                   near( host.m_loss, 0.1f ) && near( host.m_choke, 0.0f ) &&
			                   guest.m_link == coop_link_t::online && near( guest.m_latency, 0.04f ) &&
			                   near( guest.m_loss, 0.1f ) && near( guest.m_choke, 0.1f ) &&
			                   local.m_link == coop_link_t::local && near( local.m_choke, 0.1f );

			// no role or no channel.
			const bool none    = read_coop_connection( coop_role_t::none, false, info ).m_link == coop_link_t::none;
			const bool waiting = read_coop_connection( coop_role_t::host, false, nullptr ).m_link ==
			                         coop_link_t::waiting &&
			                     read_coop_connection( coop_role_t::guest, true, nullptr ).m_link == coop_link_t::local;

			// numbers out of range are kept in it.
			channel                       = { -1.0f, 3.0f, std::numeric_limits< float >::quiet_NaN( ) };
			const coop_connection_t wrong = read_coop_connection( coop_role_t::host, false, info );
			const bool              kept  = wrong.m_latency == 0.0f && wrong.m_loss == 1.0f && wrong.m_choke == 0.0f;

			return flows && none && waiting && kept &&
			       std::strcmp( coop_link_name( coop_link_t::online ), "online" ) == 0;
		}

		// the four coop loading videos are kept from starting; any other
		// video, and a missing argument, plays as before.
		bool test_coop_loading_videos( ) {
			for( const char* video : coop_loading_videos ) {
				if( !coop_loading_video( video ) )
					return false;
			}

			return coop_loading_video( "COOP_BOTS_LOAD" ) && !coop_loading_video( "p2_menu01" ) &&
			       !coop_loading_video( "coop_bts_radar" ) && !coop_loading_video( "coop_bots_load_" ) &&
			       !coop_loading_video( "" ) && !coop_loading_video( nullptr );
		}

		// the level resumes at the first fullscreen 0 after the fadeout, once per level, and its transition is the
		// first transition video after it; outside coop or in challenge mode nothing is reported.
		bool test_coop_level_tracker( ) {
			CoopLevelTracker level;

			// no resume without a fadeout.
			if( level.fullscreen( 0, true ) )
				return false;

			// then once, at fullscreen 0.
			level.fadeout( );

			if( level.fullscreen( 1, true ) || !level.fullscreen( 0, true ) || level.fullscreen( 0, true ) )
				return false;

			// a second fadeout gives no second resume, but the transition is still to come.
			level.fadeout( );

			if( level.fullscreen( 0, true ) )
				return false;

			if( !level.transition( true ) || level.transition( true ) )
				return false;

			// the next level starts over: no fadeout yet, no resume. a video
			// before the resume (online coop's waiting or joining video) isn't the transition and doesn't use it up.
			level.level_end( );

			if( level.fullscreen( 0, true ) || level.transition( true ) )
				return false;

			level.fadeout( );

			if( level.transition( true ) )
				return false;

			if( !level.fullscreen( 0, true ) || !level.transition( true ) )
				return false;

			// challenge mode and single player: nothing, and nothing is used up.
			level.level_end( );
			level.fadeout( );

			if( level.fullscreen( 0, false ) || level.transition( false ) )
				return false;

			return level.fullscreen( 0, true ) && level.transition( true );
		}

		bool test_map_names( ) {
			char name[ max_map_name ];
			// a map path gives the bare name.
			copy_map_name( "maps/sp_a1_intro1.bsp", name, sizeof( name ) );

			if( std::strcmp( name, "sp_a1_intro1" ) != 0 )
				return false;

			// backslashes turn, a missing path gives nothing, a small buffer cuts.
			copy_map_name( "workshop\\123\\my_map", name, sizeof( name ) );

			if( std::strcmp( name, "workshop/123/my_map" ) != 0 )
				return false;

			copy_map_name( nullptr, name, sizeof( name ) );

			if( name[ 0 ] )
				return false;

			char small[ 4 ];
			copy_map_name( "mp_coop_lobby_3", small, sizeof( small ) );

			return std::strcmp( small, "mp_" ) == 0;
		}

		bool test_variant_text( ) {
			char           text[ 64 ];
			sdk::variant_t value{ };

			// each field type in turn, formatted as text.

			value.fieldType = sdk::fieldtype_t::string_type;
			value.iszVal    = "!player";
			format_variant( value, text, sizeof( text ) );

			if( std::strcmp( text, "!player" ) != 0 )
				return false;

			value.iszVal = nullptr;
			format_variant( value, text, sizeof( text ) );

			if( text[ 0 ] )
				return false;

			value.fieldType = sdk::fieldtype_t::float_type;
			value.flVal     = 0.5f;
			format_variant( value, text, sizeof( text ) );

			if( std::strcmp( text, "0.5" ) != 0 )
				return false;

			value.fieldType = sdk::fieldtype_t::integer_type;
			value.iVal      = -3;
			format_variant( value, text, sizeof( text ) );

			if( std::strcmp( text, "-3" ) != 0 )
				return false;

			value.fieldType   = sdk::fieldtype_t::vector_type;
			value.vecVal[ 0 ] = 1.0f;
			value.vecVal[ 1 ] = 2.5f;
			value.vecVal[ 2 ] = -4.0f;
			format_variant( value, text, sizeof( text ) );

			if( std::strcmp( text, "1 2.5 -4" ) != 0 )
				return false;

			value.fieldType = sdk::fieldtype_t::void_type;
			format_variant( value, text, sizeof( text ) );

			return text[ 0 ] == '\0';
		}

		// a run from the first counted tick to the flags, then the level end.
		bool test_cm_timer( ) {
			constexpr float interval = 1.0f / 60.0f;
			CmTimerTracker  timer;

			// outside challenge mode the statistic counts but the timer doesn't.
			if( timer.sample( false, 5.0f, 100, interval ).m_started )
				return false;

			timer.level_end( 101 );

			// the first sample may come a few ticks late; the start is where the count began.
			if( timer.sample( true, 0.0f, 200, interval ).m_started )
				return false;

			const cm_timer_change_t start = timer.sample( true, 3.0f * interval, 203, interval );
			if( !start.m_started || start.m_start_tick != 200 || start.m_stopped || !timer.running( ) )
				return false;

			// sample ten more seconds: nothing starts or stops.
			float seconds = 3.0f * interval;

			for( std::int32_t tick = 204; tick < 204 + 600; ++tick ) {
				seconds += interval;
				const cm_timer_change_t change = timer.sample( true, seconds, tick, interval );
				if( change.m_started || change.m_stopped )
					return false;
			}

			// 603 ticks counted by the flags, and the time keeps counting after.
			const cm_timer_change_t stop = timer.finish( seconds, 803, interval );
			if( !stop.m_stopped || !stop.m_finished || stop.m_ticks != 603 || stop.m_stop_tick != 803 ||
			    timer.running( ) )
				return false;

			if( timer.finish( seconds, 804, interval ).m_stopped ||
			    timer.sample( true, seconds + interval, 804, interval ).m_started )
				return false;

			// the level end after a finish stops nothing more.
			return !timer.level_end( 900 ).m_stopped;
		}

		// a reset stops the attempt unfinished and starts the next; a level
		// end mid-attempt stops it unfinished.
		bool test_cm_timer_reset( ) {
			constexpr float interval = 1.0f / 60.0f;
			CmTimerTracker  timer;

			// two ticks into an attempt.
			timer.sample( true, interval, 10, interval );
			timer.sample( true, 2.0f * interval, 11, interval );
			// a drop within the level counts the same attempt from zero
			// again: a start without a stop.
			const cm_timer_change_t reset = timer.sample( true, interval, 12, interval );
			if( reset.m_stopped || !reset.m_started || reset.m_start_tick != 11 || !timer.running( ) ||
			    timer.ticks( ) != 1 )
				return false;

			// the level ends mid-attempt.
			const cm_timer_change_t end = timer.level_end( 20 );
			if( !end.m_stopped || end.m_finished || end.m_stop_tick != 20 || timer.running( ) )
				return false;

			// a finished attempt starts again once the statistic is reset.
			timer.sample( true, interval, 30, interval );
			timer.finish( 2.0f * interval, 31, interval );
			const cm_timer_change_t again = timer.sample( true, interval, 40, interval );

			return !again.m_stopped && again.m_started && again.m_start_tick == 39;
		}

		// a coop finish takes the ticks the official result stands for.
		bool test_cm_timer_finish_ticks( ) {
			constexpr float interval = 1.0f / 60.0f;
			CmTimerTracker  timer;

			// no attempt, nothing to stop.
			if( timer.finish_ticks( 10, 5 ).m_stopped )
				return false;

			// an attempt stops once, with the ticks given.
			timer.sample( true, interval, 100, interval );
			const cm_timer_change_t stop = timer.finish_ticks( 1234, 1300 );

			return stop.m_stopped && stop.m_finished && stop.m_ticks == 1234 && stop.m_stop_tick == 1300 &&
			       !timer.running( ) && !timer.finish_ticks( 1, 1301 ).m_stopped;
		}

		// a fly is reported once, when it starts: a count of beams without a beam.
		bool test_crouch_fly_tracker( ) {
			constexpr std::uint32_t none{ 0xffffffff };
			CrouchFlyTracker        fly;

			// no beam, or a beam behind the count, is no fly.
			const bool calm = !fly.sample( 0, none ) && !fly.sample( 1, 0x1234 ) && !fly.sample( 0, 0x1234 ) &&
			                  !fly.sample( -1, none );

			// the first sample of one reports it, the next ones don't.
			const bool once = fly.sample( 1, none ) && !fly.sample( 1, none ) && !fly.sample( 2, none );
			// back in a beam, or out of every beam, ends it; the next one counts again.
			return calm && once && !fly.sample( 2, 0x1234 ) && fly.sample( 1, none ) && !fly.sample( 0, none ) &&
			       fly.sample( 1, none );
		}

		// the game's start of a coop run goes on at once with no partner, and with one
		// at its run's tick: once, and again in the next level.
		bool test_run_start_hold( ) {
			int          rules{ };
			RunStartHold start;

			// no partner: nothing waits.
			const bool at_once = !start.waits( ) && !start.keep( &rules, 104 ) && !start.due( 105 );

			// a partner whose run's tick isn't known yet holds the start.
			start.level_end( );
			start.want( std::numeric_limits< std::int32_t >::max( ) );  // its demo is being read
			const bool unknown = start.waits( ) && start.keep( &rules, 104 ) && !start.due( 105 ) &&
			                     !start.hurries( 105 );

			// known: it goes on at that tick, once, and waits again in the next level.
			start.want( 298 );
			const bool kept = start.waits( ) && start.hurries( 200 ) && !start.hurries( 270 ) && !start.due( 297 ) &&
			                  start.due( 298 ) == &rules && !start.waits( ) && !start.due( 299 );
			start.level_end( );
			const bool again = start.waits( ) && start.keep( &rules, 104 );

			// a savestate from before the start, with another tick wanted since.
			RunStartHold later;
			later.want( 200 );
			later.restore( start );
			const bool back = later.waits( ) && !later.due( 199 ) && later.due( 200 ) == &rules;

			// the partner is gone, or its run started before ours.
			start.want( -1 );
			const bool let_go = !start.waits( ) && start.due( 110 ) == &rules && !start.due( 111 );
			start.level_end( );
			start.want( 100 );

			return at_once && unknown && kept && again && back && let_go && !start.keep( &rules, 104 ) &&
			       !start.waits( );
		}

		// every level event fires exactly once, and restart only for the same
		// map without the menu in between.
		bool test_level_tracker( ) {
			LevelTracker level;
			bool         restart{ };

			// nothing fires before a map is loaded.
			if( level.frame( false, false, false, restart ) || level.level_shutdown( ) )
				return false;

			// loaded, then the first frame in game and not loading, once.
			if( !level.map_loaded( "sp_a1_intro1" ) || std::strcmp( level.map( ), "sp_a1_intro1" ) != 0 )
				return false;

			if( level.frame( true, false, false, restart ) || level.frame( true, true, true, restart ) )
				return false;

			if( !level.frame( true, true, false, restart ) || restart || level.frame( true, true, false, restart ) )
				return false;

			// restart_level: the same map, never disconnected.
			if( !level.level_shutdown( ) || level.level_shutdown( ) || level.map( )[ 0 ] )
				return false;

			level.map_loaded( "sp_a1_intro1" );

			if( !level.frame( true, true, false, restart ) || !restart )
				return false;

			// the next map is no restart.
			level.level_shutdown( );
			level.map_loaded( "sp_a1_intro2" );

			if( !level.frame( true, true, false, restart ) || restart )
				return false;

			// the same map again after the menu is a fresh start.
			level.level_shutdown( );
			level.frame( false, false, false, restart );
			level.map_loaded( "sp_a1_intro2" );

			return level.frame( true, true, false, restart ) && !restart;
		}

		// detour a hand-written cdecl add( a, b ) and check that the
		// replacement runs, the trampoline still adds, and remove restores it.
		using add_fn_t = int( P2SR_CDECL* )( int, int );
		add_fn_t g_add_original{ };

		int P2SR_CDECL detoured_add( int a, int b ) {
			return g_add_original( a, b ) + 100;
		}

		bool test_detour( ) {
			// push ebp; mov ebp, esp; mov eax, [ebp+8]; add eax, [ebp+0xc]; pop ebp; ret
			const std::uint8_t code[]{ 0x55, 0x8b, 0xec, 0x8b, 0x45, 0x08, 0x03, 0x45, 0x0c, 0x5d, 0xc3 };
			const std::size_t  size = os::page_size( );

			auto* page =
			    static_cast< std::uint8_t* >( os::allocate_pages( size, os::protection_t::read_write_execute ) );
			if( !page )
				return false;

			std::memcpy( page, code, sizeof( code ) );
			os::flush_instruction_cache( page, sizeof( code ) );
			const auto add = reinterpret_cast< add_fn_t >( page );

			// detoured, the replacement runs and a second install is refused.
			bool passed = false;
			{
				Detour detour;

				if( detour.install( page, 6, reinterpret_cast< void* >( &detoured_add ) ) ) {
					g_add_original = reinterpret_cast< add_fn_t >( detour.trampoline( ) );
					passed         = add( 2, 3 ) == 105 && g_add_original( 2, 3 ) == 5 &&
					         !detour.install( page, 6, reinterpret_cast< void* >( &detoured_add ) );
					passed = detour.remove( ) && passed;
				}

				// removed, the bytes and the result are the original's.
				passed = passed && std::memcmp( page, code, sizeof( code ) ) == 0 && add( 2, 3 ) == 5;

				// too few bytes for the jump: refused, nothing changed.
				passed = passed && !detour.install( page, 4, reinterpret_cast< void* >( &detoured_add ) ) &&
				         std::memcmp( page, code, sizeof( code ) ) == 0;
			}

			os::free_pages( page, size );
			return passed;
		}

		// GetSteamID's CSteamID as the boards know it: an individual
		// account in the public universe gives the same id as the local
		// player's info; anything else is 0.
		bool test_steam_id_conversion( ) {
			// one account, and the id its player info gives.
			const std::uint32_t account = 12345678;
			std::uint8_t        info[ player_info_size ]{ };
			std::memcpy( info + player_info_friends_id, &account, sizeof( account ) );

			// universe 1, individual (type 1), desktop instance 1.
			const std::uint64_t desktop = 0x0110000100000000ull | account;
			if( individual_steam_id( desktop ) != 76561197972611406ull ||
			    individual_steam_id( desktop ) != steam_id_from_player_info( info ) )
				return false;

			// another instance is the same account.
			if( individual_steam_id( 0x0110000000000000ull | account ) != 76561197972611406ull )
				return false;

			// no account, another account type and another universe give 0.
			const std::uint64_t anonymous_server = 0x0140000000000000ull | account;  // type 4
			const std::uint64_t beta_universe    = 0x0210000100000000ull | account;  // universe 2

			return individual_steam_id( 0 ) == 0 && individual_steam_id( 0x0110000100000000ull ) == 0 &&
			       individual_steam_id( anonymous_server ) == 0 && individual_steam_id( beta_universe ) == 0;
		}

		// the Steam API first, the local player's info only when Steam has no answer (not initialised, no exports, or a
		// non-individual id). nothing is called through a null pointer on the way.
		namespace steam_fakes {
			int           users_given{ };
			int           ids_asked{ };
			int           fallbacks{ };
			void*         user{ };
			std::uint64_t raw_id{ };

			void* P2SR_CDECL steam_user( ) {
				++users_given;
				return user;
			}

			std::uint64_t P2SR_CDECL steam_id( void* asked ) {
				++ids_asked;
				return asked == user ? raw_id : 0;
			}

			std::uint64_t player_info( const void* context ) {
				++fallbacks;
				return *static_cast< const std::uint64_t* >( context );
			}

			void reset( void* new_user, std::uint64_t new_raw_id ) {
				users_given = ids_asked = fallbacks = 0;
				user                                = new_user;
				raw_id                              = new_raw_id;
			}
		}

		bool test_steam_id_fallback( ) {
			namespace fake                      = steam_fakes;
			const std::uint64_t from_map        = 76561197960265729ull;
			const std::uint64_t signed_in       = 0x0110000100000000ull | 12345678u;
			const std::uint64_t from_steam      = 76561197972611406ull;
			int                 steam_interface = 0;

			// no exports (the module isn't there): the player's info, and Steam is never called.
			SteamUser missing;
			fake::reset( &steam_interface, signed_in );

			if( missing.connect( "p2sr_no_such_steam_api.dll" ) || missing.connected( ) ||
			    missing.steam_id_or( &fake::player_info, &from_map ) != from_map || fake::users_given != 0 ||
			    fake::fallbacks != 1 )
				return false;

			// no fallback either: 0.
			if( missing.steam_id_or( nullptr, nullptr ) != 0 )
				return false;

			// before the game initialised Steam: no interface yet, the player's info answers.
			SteamUser user;
			user.connect( &fake::steam_user, &fake::steam_id );
			fake::reset( nullptr, signed_in );

			if( user.steam_id( ) != 0 || user.steam_id_or( &fake::player_info, &from_map ) != from_map ||
			    fake::ids_asked != 0 || fake::fallbacks != 1 )
				return false;

			// Steam is up: its account wins and the player's info isn't asked.
			fake::reset( &steam_interface, signed_in );

			if( user.steam_id_or( &fake::player_info, &from_map ) != from_steam || fake::fallbacks != 0 ||
			    fake::ids_asked != 1 )
				return false;

			// remembered: Steam isn't asked again.
			if( user.steam_id( ) != from_steam || fake::users_given != 1 || fake::ids_asked != 1 )
				return false;

			// an id that isn't an individual account counts as no answer.
			SteamUser odd;
			odd.connect( &fake::steam_user, &fake::steam_id );
			fake::reset( &steam_interface, 0x0140000000000000ull | 12345678u );

			if( odd.steam_id_or( &fake::player_info, &from_map ) != from_map || fake::fallbacks != 1 )
				return false;

			// disconnected: back to the fallback alone.
			user.disconnect( );
			fake::reset( &steam_interface, signed_in );

			return !user.connected( ) && user.steam_id_or( &fake::player_info, &from_map ) == from_map &&
			       fake::users_given == 0;
		}

		// the playdemo line for a demo path; names that aren't a demo or could end the command are refused.
		bool check_play_demo_command( ) {
			char command[ 128 ];

			if( !play_demo_command( "C:/Users/a b/p2sr/demos/run.dem", command, sizeof( command ) ) ||
			    std::strcmp( command, "playdemo \"C:/Users/a b/p2sr/demos/run.dem\"" ) != 0 )
				return false;

			// a name with another dot keeps its .dem, or playdemo would take ".83" as the extension.
			if( !play_demo_command( "C:/p2sr/demos/sp_a1_intro3_20261201-002053_2.83.dem", command,
			                        sizeof( command ) ) ||
			    std::strcmp( command, "playdemo \"C:/p2sr/demos/sp_a1_intro3_20261201-002053_2.83.dem\"" ) != 0 )
				return false;

			if( !play_demo_command( "/home/a/.local/share/p2sr-client/demos/RUN.DEM", command, sizeof( command ) ) )
				return false;

			// bad names, no name and a buffer too small.
			char tiny[ 8 ];

			for( const char* bad : { "", ".dem", "run.txt", "run", "a;quit.dem", "a\"b.dem", "a\nb.dem" } ) {
				if( play_demo_command( bad, command, sizeof( command ) ) )
					return false;
			}

			return !play_demo_command( nullptr, command, sizeof( command ) ) &&
			       !play_demo_command( "long_name.dem", tiny, sizeof( tiny ) );
		}

		// the second splitscreen player's name: quotes, semicolons
		// and control characters go; 31 bytes at most, never half a UTF-8
		// character.
		bool check_second_player_name( ) {
			char command[ 128 ];
			char tiny[ 8 ];

			if( !second_player_name_command( "Runner \"X\"; quit\n", command, sizeof( command ) ) ||
			    std::strcmp( command, "name2 \"Runner X quit\"" ) != 0 )
				return false;

			if( !second_player_name_command( "abcdefghijklmnopqrstuvwxyz01234567", command, sizeof( command ) ) ||
			    std::strcmp( command, "name2 \"abcdefghijklmnopqrstuvwxyz01234\"" ) != 0 )
				return false;

			// 29 bytes, then a 3-byte character that doesn't fit.
			if( !second_player_name_command( "abcdefghijklmnopqrstuvwxyz012\xE2\x9C\x93", command,
			                                 sizeof( command ) ) ||
			    std::strcmp( command, "name2 \"abcdefghijklmnopqrstuvwxyz012\"" ) != 0 )
				return false;

			if( !second_player_name_command( "J\xC3\xA9r\xC3\xB4me", command, sizeof( command ) ) ||
			    std::strcmp( command, "name2 \"J\xC3\xA9r\xC3\xB4me\"" ) != 0 )
				return false;

			// nothing left of the name, no name, or no room.
			return !second_player_name_command( "\"\";", command, sizeof( command ) ) &&
			       !second_player_name_command( nullptr, command, sizeof( command ) ) &&
			       !second_player_name_command( "Runner", tiny, sizeof( tiny ) );
		}

		// the Steam ID from player_info_t's account id, the playdemo line
		// for a demo path and the second player's name command.
		bool test_player_info_and_demos( ) {
			std::uint8_t        info[ player_info_size ]{ };
			const std::uint32_t account = 12345678;
			std::memcpy( info + player_info_friends_id, &account, sizeof( account ) );

			if( steam_id_from_player_info( info ) != 76561197972611406ull || steam_id_from_player_info( nullptr ) != 0 )
				return false;

			// no account, no id.
			std::uint8_t empty[ player_info_size ]{ };

			if( steam_id_from_player_info( empty ) != 0 )
				return false;

			return check_play_demo_command( ) && check_second_player_name( );
		}

		void set_config_word( std::uint8_t* config, std::size_t offset, std::uint32_t value ) {
			std::memcpy( config + offset, &value, sizeof( value ) );
		}

		// the video mode from a material system config: the size at 0 and 4,
		// windowed (bit 0) and no border (bit 17) in the flags at 0x34.
		bool test_video_mode_from_config( ) {
			alignas( 4 ) std::uint8_t config[ 0x64 ]{ };
			const auto&               view = *reinterpret_cast< const sdk::MaterialSystem_Config_t* >( config );

			std::int32_t width{ };
			std::int32_t height{ };
			bool         windowed{ };
			bool         borderless{ };

			// an empty config has no size.
			if( video_mode_from_config( view, width, height, windowed, borderless ) )
				return false;

			// a fullscreen 1280 by 720.
			set_config_word( config, sdk::MaterialSystem_Config_t::width_offset, 1280 );
			set_config_word( config, sdk::MaterialSystem_Config_t::height_offset, 720 );
			set_config_word( config, sdk::MaterialSystem_Config_t::flags_offset, 0x10 );

			if( !video_mode_from_config( view, width, height, windowed, borderless ) || width != 1280 ||
			    height != 720 || windowed || borderless )
				return false;

			// windowed, then without a border.
			set_config_word( config, sdk::MaterialSystem_Config_t::flags_offset, 0x11 );

			if( !video_mode_from_config( view, width, height, windowed, borderless ) || !windowed || borderless )
				return false;

			set_config_word( config, sdk::MaterialSystem_Config_t::flags_offset, 0x20011 );

			if( !video_mode_from_config( view, width, height, windowed, borderless ) || !windowed || !borderless )
				return false;

			// fullscreen keeps a no-border flag from before; it means nothing there.
			set_config_word( config, sdk::MaterialSystem_Config_t::flags_offset, 0x20010 );
			return video_mode_from_config( view, width, height, windowed, borderless ) && !windowed && !borderless;
		}

		// a stand-in for the engine's ICvar: slots 9, 10 and 13 (RegisterConCommand,
		// UnregisterConCommand, FindCommandBase) over a list, and listdemo, whose
		// command VMT the registry borrows.
		struct fake_cvar_t {
			void**                                       m_vmt;
			static inline std::vector< ConCommandBase* > registered;
			static inline ConCommandBase                 listdemo{ "listdemo", "", 0 };
			static inline void*                          fake_vmt[ 1 ]{ };

			static void P2SR_THISCALL_HOOK Register( void* P2SR_EDX, void* command ) {
				registered.push_back( static_cast< ConCommandBase* >( command ) );
			}

			static void P2SR_THISCALL_HOOK Unregister( void* P2SR_EDX, void* command ) {
				registered.erase( std::remove( registered.begin( ), registered.end( ), command ), registered.end( ) );
			}

			static void* P2SR_THISCALL_HOOK Find( void* P2SR_EDX, const char* name ) {
				if( std::strcmp( name, "listdemo" ) == 0 )
					return &listdemo;

				for( ConCommandBase* command : registered ) {
					if( std::strcmp( command->m_pszName, name ) == 0 )
						return command;
				}

				return nullptr;
			}
		};

		// an engine CCommand as callbacks receive it: argc first, argv at 1032.
		struct fake_command_t {
			alignas( 8 ) std::uint8_t m_bytes[ sizeof( sdk::CCommand ) ]{ };

			explicit fake_command_t( std::initializer_list< const char* > arguments ) {
				const int count = static_cast< int >( arguments.size( ) );
				std::memcpy( m_bytes, &count, sizeof( count ) );
				std::size_t index = 0;

				for( const char* argument : arguments )
					std::memcpy( m_bytes + 1032 + index++ * sizeof( const char* ), &argument, sizeof( argument ) );
			}

			const sdk::CCommand& command( ) const noexcept {
				return *reinterpret_cast< const sdk::CCommand* >( m_bytes );
			}
		};

		struct mod_calls_t {
			int          m_calls{ };
			std::int32_t m_count{ };
			std::string  m_second;
		};

		// the mod command's callback: what it was called with.
		void record_mod_call( void* context, std::int32_t count, const char* const* arguments ) {
			auto* seen = static_cast< mod_calls_t* >( context );
			++seen->m_calls;
			seen->m_count  = count;
			seen->m_second = count > 1 ? arguments[ 1 ] : "";
		}

		// a mod adds a command and a cvar; duplicates, empty names and engine names are refused.
		bool add_mod_entries( EngineModConsole& console, mod_calls_t& calls ) {
			return console.add_command( "mymod_hello", "says hello", &record_mod_call, &calls ) &&
			       !console.add_command( "MYMOD_HELLO", "", &record_mod_call, &calls ) &&
			       !console.add_command( "listdemo", "", &record_mod_call, &calls ) &&
			       !console.add_command( "", "", &record_mod_call, &calls ) &&
			       console.add_cvar( "mymod_speed", "how fast", "1" ) && !console.add_cvar( "mymod_hello", "", "0" ) &&
			       fake_cvar_t::registered.size( ) == 2;
		}

		// the engine runs both, the API reads and sets the cvar, and the command is removed by name.
		bool use_mod_entries( EngineModConsole& console, const mod_calls_t& calls ) {
			// the engine calls the command's callback with its arguments.
			const fake_command_t hello{ "mymod_hello", "world" };
			static_cast< ConCommand* >( fake_cvar_t::registered[ 0 ] )->m_fnCommandCallback( hello.command( ) );

			if( !( calls.m_calls == 1 && calls.m_count == 2 && calls.m_second == "world" ) )
				return false;

			// the cvar's command sets it; the API reads and sets it too.
			const fake_command_t speed{ "mymod_speed", "5" };
			static_cast< ConCommand* >( fake_cvar_t::registered[ 1 ] )->m_fnCommandCallback( speed.command( ) );

			if( !( console.cvar_text( "mymod_speed" ) && std::strcmp( console.cvar_text( "mymod_speed" ), "5" ) == 0 &&
			       console.set_cvar_text( "mymod_speed", "7" ) &&
			       std::strcmp( console.cvar_text( "MYMOD_SPEED" ), "7" ) == 0 && !console.cvar_text( "mymod_hello" ) &&
			       !console.set_cvar_text( "nothing", "1" ) ) )
				return false;

			console.remove_command( "mymod_hello" );

			return fake_cvar_t::registered.size( ) == 1;
		}

		// a mod's command and cvar go through the registry and come out by
		// name; duplicates and engine names are refused; removing unregisters.
		bool test_mod_console( ) {
			// a fake engine console with listdemo.
			void* table[ 14 ]{ };
			table[ 9 ]                  = reinterpret_cast< void* >( &fake_cvar_t::Register );
			table[ 10 ]                 = reinterpret_cast< void* >( &fake_cvar_t::Unregister );
			table[ 13 ]                 = reinterpret_cast< void* >( &fake_cvar_t::Find );
			fake_cvar_t::listdemo.m_vmt = fake_cvar_t::fake_vmt;
			fake_cvar_t::registered.clear( );
			fake_cvar_t cvar{ table };

			ConsoleCommandRegistry registry;

			if( !registry.connect( reinterpret_cast< sdk::ICvar* >( &cvar ) ) )
				return false;

			// a mod's console adds and uses its entries.
			mod_calls_t calls;
			bool        passed = false;
			{
				EngineModConsole console{ registry };

				passed = add_mod_entries( console, calls ) && use_mod_entries( console, calls );
			}

			// the console going away takes the rest with it.
			passed = passed && fake_cvar_t::registered.empty( );
			registry.disconnect( );

			return passed;
		}

		// a camera at (10, 20, 30) looking along +x with a 90 degree field of
		// view: Source's view axes (x forward, y left, z up) to the device's
		// (x right, y up), then a perspective with near 4 and far 4096.
		view_matrix_t test_view( ) {
			const float near_plane = 4.0f, far_plane = 4096.0f;
			const float a = far_plane / ( far_plane - near_plane ),
			            b = -near_plane * far_plane / ( far_plane - near_plane );

			// rows: right = -y, up = z, depth = x; translated by -camera.
			return { { { 0, -1, 0, 20 }, { 0, 0, 1, -30 }, { a, 0, 0, -10 * a + b }, { 1, 0, 0, -10 } } };
		}

		// a missing game command leaves the wrap out, so its event stays off.
		bool test_command_wrap_missing( ) {
			// an engine that has only listdemo.
			void* table[ 14 ]{ };
			table[ 13 ] = reinterpret_cast< void* >( &fake_cvar_t::Find );
			fake_cvar_t::registered.clear( );
			fake_cvar_t cvar{ table };

			CommandWrap wrap;
			const auto  callback = []( const sdk::CCommand& ) {};

			// wrapping a command it lacks, or with no engine, fails.
			return !wrap.install( reinterpret_cast< sdk::ICvar* >( &cvar ), coop_transition_video_command, callback ) &&
			       !wrap.installed( ) && !wrap.install( nullptr, coop_transition_fadeout_command, callback );
		}

		// a game in miniature for GameConfig: two archived cvars and one that isn't, the binds, the writer's
		// command, which records what the file would get, and an engine that runs lines at once.
		struct fake_game_t {
			struct cvar_t {
				ConVar      m_variable{ { "", "", 0 } };
				std::string m_text;

				void set( const char* text ) {
					m_text                 = text;
					m_variable.m_pszString = m_text.data( );
				}
			};

			static inline cvar_t      cvars[ 3 ];
			static inline std::string binds[ 4 ];
			static inline std::string written;  // the last file: the archived cvars, a space after each
			static inline int         writes{ };
			static inline ConCommand* writer{ };

			static void P2SR_CDECL write( const sdk::CCommand& ) {
				++writes;
				written.clear( );

				for( const cvar_t& cvar : cvars ) {
					if( cvar.m_variable.m_nFlags & ( 1 << 7 ) )
						written += std::string{ cvar.m_variable.m_pszString } + " ";
				}
			}

			static void* P2SR_THISCALL_HOOK find( void* P2SR_EDX, const char* name ) {
				if( std::strcmp( name, "host_writeconfig" ) == 0 )
					return writer;

				for( cvar_t& cvar : cvars ) {
					if( std::strcmp( cvar.m_variable.m_pszName, name ) == 0 )
						return &cvar.m_variable;
				}

				return nullptr;
			}

			static const char* P2SR_THISCALL_HOOK binding( void* P2SR_EDX, int code ) {
				return code >= 1 && code < 4 ? binds[ code ].c_str( ) : nullptr;
			}

			// name "value", bind "key" "command" or unbind "key".
			static void P2SR_THISCALL_HOOK execute( void* P2SR_EDX, const char* line ) {
				std::vector< std::string > words;
				std::string                rest = line;

				for( std::size_t at = rest.find( '"' ); at != std::string::npos; at = rest.find( '"' ) ) {
					const std::size_t end = rest.find( '"', at + 1 );
					words.push_back( rest.substr( at + 1, end - at - 1 ) );
					rest = rest.substr( end + 1 );
				}

				if( std::strncmp( line, "bind ", 5 ) == 0 || std::strncmp( line, "unbind ", 7 ) == 0 ) {
					binds[ words[ 0 ][ 1 ] - '0' ] = words.size( ) > 1 ? words[ 1 ] : "";
					return;
				}

				const std::string name{ line, std::strchr( line, ' ' ) };
				for( cvar_t& cvar : cvars ) {
					if( name == cvar.m_variable.m_pszName )
						cvar.set( words[ 0 ].c_str( ) );
				}
			}

			static const char* key_name( std::int32_t code ) {
				static constexpr const char* names[]{ nullptr, "k1", "k2", "k3" };
				return code >= 0 && code < 4 ? names[ code ] : nullptr;
			}

			static void hold_sensitivity( void*, player_cvars_t& held ) {
				held.push_back( { "sensitivity", "3" } );
			}
		};

		// the game's config is written once a change has settled, with the player's own value of a held cvar;
		// a savestate's load leaves options and binds alone.
		bool test_game_config( ) {
			using game_t = fake_game_t;
			bool passed  = true;

			const auto expect = [ &passed ]( bool value ) { passed = passed && value; };

			// the cvars, linked as the engine's list.
			constexpr const char* names[]{ "sensitivity", "name2", "fps_max" };
			for( std::size_t index = 0; index < 3; ++index ) {
				ConVar& variable   = game_t::cvars[ index ].m_variable;
				variable.m_pszName = names[ index ];
				variable.m_nFlags  = index < 2 ? 1 << 7 : 0;
				variable.m_pParent = &variable;
				variable.m_pNext   = index < 2 ? &game_t::cvars[ index + 1 ].m_variable : nullptr;
				game_t::cvars[ index ].set( "1" );
			}

			void*      command_vmt[ 1 ]{ };
			ConCommand writer{ "host_writeconfig", "", &game_t::write };
			writer.m_vmt   = command_vmt;
			game_t::writer = &writer;
			game_t::writes = 0;

			// the engine's two interfaces.
			void* cvar_table[ 16 ]{ };
			cvar_table[ sdk::ICvar::find_command_base_slot ] = reinterpret_cast< void* >( &game_t::find );
			cvar_table[ sdk::ICvar::find_var_slot ]          = reinterpret_cast< void* >( &game_t::find );

			void* cvar_object[ 32 ]{ cvar_table };
			cvar_object[ game::portal2_engine_signatures( ).cvar_command_list / sizeof( void* ) ] =
			    &game_t::cvars[ 0 ].m_variable;

			std::vector< void* > engine_table( 256 );
			engine_table[ sdk::IVEngineClient::key_binding_for_key_slot ] =
			    reinterpret_cast< void* >( &game_t::binding );
			engine_table[ sdk::IVEngineClient::execute_client_cmd_slot ] =
			    reinterpret_cast< void* >( &game_t::execute );
			void** engine_object = engine_table.data( );

			GameConfig config;
			expect( config.install( reinterpret_cast< sdk::ICvar* >( cvar_object ),
			                        reinterpret_cast< sdk::IVEngineClient* >( &engine_object ) ) );

			// nothing changed: no write. a change: once it stood still for a look, and once only.
			expect( !config.write_changes( false ) );
			game_t::cvars[ 0 ].set( "3" );
			expect( !config.write_changes( true ) );
			expect( config.write_changes( true ) && game_t::written == "3 1 " );
			expect( !config.write_changes( true ) );

			// a bind counts too; one that isn't archived doesn't.
			game_t::binds[ 1 ] = "+duck";
			expect( config.write_changes( false ) );
			game_t::cvars[ 2 ].set( "90" );
			expect( !config.write_changes( false ) && game_t::writes == 2 );

			// a held value: no change of the player's, and the writer gets theirs.
			game_t::cvars[ 0 ].set( "0.76" );
			config.set_held( &game_t::hold_sensitivity, nullptr );
			expect( !config.write_changes( false ) );
			game_t::cvars[ 1 ].set( "2" );
			expect( config.write_changes( false ) && game_t::written == "3 2 " );
			expect( std::strcmp( game_t::cvars[ 0 ].m_variable.GetString( ), "0.76" ) == 0 );

			// a savestate's load brings old values and binds back; they go again.
			config.keep( { "fps_max" } );
			game_t::cvars[ 0 ].set( "5" );
			game_t::cvars[ 2 ].set( "60" );
			game_t::binds[ 1 ] = "";
			game_t::binds[ 2 ] = "+use";
			config.put_back( &game_t::key_name );
			expect( game_t::cvars[ 0 ].m_text == "0.76" && game_t::cvars[ 1 ].m_text == "2" );
			expect( game_t::cvars[ 2 ].m_text == "90" );
			expect( game_t::binds[ 1 ] == "+duck" && game_t::binds[ 2 ].empty( ) );

			return passed;
		}

		// projecting and casting back agree, the centre looks straight ahead, and behind the camera there is no screen
		// point.
		bool test_world_view( ) {
			// a point straight ahead is at the centre of the screen.
			const view_matrix_t view = test_view( );
			float               x = 0, y = 0;
			if( !world_to_screen( view, { 110, 20, 30 }, 1280, 720, x, y ) || std::fabs( x - 640 ) > 0.01f ||
			    std::fabs( y - 360 ) > 0.01f )
				return false;

			// one behind the camera has no screen point.
			if( world_to_screen( view, { -50, 20, 30 }, 1280, 720, x, y ) )
				return false;

			// cast a ray back through another point's screen place.
			const vector_t point{ 300, -40, 75 };
			if( !world_to_screen( view, point, 1280, 720, x, y ) )
				return false;

			vector_t origin{ }, direction{ };
			if( !screen_ray( view, x, y, 1280, 720, origin, direction ) )
				return false;

			// the point lies on the ray: its offset from the origin is parallel to the direction.
			const vector_t offset{ point.m_x - origin.m_x, point.m_y - origin.m_y, point.m_z - origin.m_z };
			const float    along = offset.m_x * direction.m_x + offset.m_y * direction.m_y + offset.m_z * direction.m_z;
			const vector_t miss{ offset.m_x - along * direction.m_x, offset.m_y - along * direction.m_y,
			                     offset.m_z - along * direction.m_z };
			const float    distance = std::sqrt( miss.m_x * miss.m_x + miss.m_y * miss.m_y + miss.m_z * miss.m_z );

			// and the centre's ray starts near the camera, along +x.
			vector_t      centre_origin{ }, centre_direction{ };
			const bool    centre = screen_ray( view, 640, 360, 1280, 720, centre_origin, centre_direction );
			view_matrix_t singular{ };
			view_matrix_t inverse{ };

			return along > 0 && distance < 0.05f && centre && std::fabs( centre_origin.m_x - 14 ) < 0.01f &&
			       std::fabs( centre_origin.m_y - 20 ) < 0.01f && std::fabs( centre_direction.m_x - 1 ) < 0.0001f &&
			       !invert( singular, inverse ) && !screen_ray( singular, 1, 1, 2, 2, centre_origin, centre_direction );
		}

		// the test view's near plane and the camera's place; a polygon or
		// segment through the near plane is cut there.
		bool test_world_depth( ) {
			// the near plane and the camera come out of the matrix.
			const view_matrix_t view  = test_view( );
			const depth_map_t   depth = depth_mapping( view );

			vector_t camera{ };
			if( std::fabs( near_depth( depth ) - 4.0f ) > 0.01f || !camera_position( view, camera ) ||
			    std::fabs( camera.m_x - 10 ) > 0.01f || std::fabs( camera.m_y - 20 ) > 0.01f ||
			    std::fabs( camera.m_z - 30 ) > 0.01f )
				return false;

			// in front: as it is; across the near plane: cut, every point at
			// least near deep; behind: nothing.
			screen_point_t points[ max_polygon + 1 ];
			const vector_t ahead[ 4 ]{ { 110, 0, 20 }, { 110, 40, 20 }, { 110, 40, 40 }, { 110, 0, 40 } };
			const vector_t across[ 4 ]{ { 0, 0, 20 }, { 110, 0, 20 }, { 110, 0, 40 }, { 0, 0, 40 } };
			const vector_t behind[ 4 ]{ { 0, 0, 20 }, { 5, 0, 20 }, { 5, 0, 40 }, { 0, 0, 40 } };

			const std::size_t whole = polygon_to_screen( view, ahead, 4, 1280, 720, 4.0f, points );
			if( whole != 4 || std::fabs( points[ 0 ].m_w - 100 ) > 0.01f )
				return false;

			const std::size_t cut  = polygon_to_screen( view, across, 4, 1280, 720, 4.0f, points );
			bool              deep = cut == 4;

			for( std::size_t index = 0; index < cut; ++index )
				deep = deep && points[ index ].m_w >= 4.0f - 0.001f;

			// the depth a shape is tested at: a little nearer than the
			// point, in the buffer's 0 to 1, never nearer than the near plane.
			const float true_depth = depth.m_a + depth.m_b / 100.0f;
			const float tested     = scene_depth( depth, 100.0f, 4.0f );
			if( !( tested < true_depth ) || !( tested > depth.m_a + depth.m_b / 98.0f ) ||
			    std::fabs( scene_depth( depth, 4.5f, 4.0f ) ) > 0.0001f || scene_depth( depth, 1e30f, 4.0f ) > 1.0f )
				return false;

			// segments: one behind the near plane is dropped, one through it is cut there.
			screen_point_t a{ }, b{ };
			return deep && polygon_to_screen( view, behind, 4, 1280, 720, 4.0f, points ) == 0 &&
			       !segment_to_screen( view, { -10, 20, 30 }, { 0, 20, 30 }, 1280, 720, 4.0f, a, b ) &&
			       segment_to_screen( view, { 0, 20, 30 }, { 110, 20, 30 }, 1280, 720, 4.0f, a, b ) &&
			       std::fabs( a.m_w - 4 ) < 0.001f && std::fabs( b.m_x - 640 ) < 0.01f &&
			       std::fabs( b.m_y - 360 ) < 0.01f;
		}

		// a line is a band with an opaque core and a clear feather; a point draws nothing and a full sink refuses.
		bool check_line_shapes( ) {
			shape_vertex_t           vertices[ 64 * 3 ]{ };
			overlay::triangle_sink_t sink{ vertices, 0, 64 };
			if( !overlay::add_line( sink, { 10, 10, 110, 10, 2.0f, 0xFF102030u } ) ||
			    sink.m_count != overlay::line_triangles )
				return false;

			float top = 1e9f, bottom = -1e9f;

			for( std::size_t index = 0; index < sink.m_count * 3; ++index ) {
				const shape_vertex_t& vertex = vertices[ index ];
				top                          = std::fmin( top, vertex.m_y );
				bottom                       = std::fmax( bottom, vertex.m_y );

				// the core is opaque, the feather's edge clear.
				const float offset = std::fabs( vertex.m_y - 10 );
				if( !( ( offset > 1.5f ? ( vertex.m_colour >> 24 ) == 0 : vertex.m_colour == 0xFF102030u ) &&
				       vertex.m_u == 0.0f && vertex.m_v == 0.0f ) )
					return false;
			}

			if( std::fabs( top - 8 ) > 0.001f || std::fabs( bottom - 12 ) > 0.001f )
				return false;

			// nothing for a point; no room, no line.
			sink.m_count = 0;
			if( !overlay::add_line( sink, { 5, 5, 5, 5, 2, 1 } ) || sink.m_count != 0 )
				return false;

			overlay::triangle_sink_t full{ vertices, 60, 64 };
			if( overlay::add_line( full, { 0, 0, 10, 0, 1, 1 } ) || full.m_count != 60 )
				return false;

			// a world edge: each end has its depth, u counts the pixels
			// along it (its caps too), v marks it.
			const overlay::line_depth_t ends{ 0.25f, 0.75f };
			if( !overlay::add_line( sink, { 10, 10, 110, 10, 2.0f, 0xFF102030u, &ends } ) ||
			    sink.m_count != overlay::line_triangles )
				return false;

			for( std::size_t index = 0; index < sink.m_count * 3; ++index ) {
				const shape_vertex_t& vertex = vertices[ index ];
				const bool            start  = vertex.m_x < 60;
				if( !( vertex.m_z == ( start ? 0.25f : 0.75f ) && vertex.m_u == ( start ? 0.0f : 102.0f ) &&
				       vertex.m_v == 1.0f && std::fabs( vertex.m_x - ( start ? 9 : 111 ) ) < 0.001f ) )
					return false;
			}

			return true;
		}

		// a rounded rectangle's outline stays in its box and faces out; a filled shape takes its triangles.
		bool check_rounded_shapes( ) {
			overlay::edge_point_t outline[ overlay::rounded_points ];
			overlay::rounded_outline( 100, 50, 180, 76, 8, outline );

			for( const overlay::edge_point_t& point : outline ) {
				if( !( point.m_x >= 99.999f && point.m_x <= 180.001f && point.m_y >= 49.999f && point.m_y <= 76.001f &&
				       std::fabs( std::hypot( point.m_nx, point.m_ny ) - 1 ) < 0.001f &&
				       ( point.m_x - 140 ) * point.m_nx + ( point.m_y - 63 ) * point.m_ny > 0 ) )
					return false;
			}

			// room for exactly one shape: it fills it, and a second is refused.
			shape_vertex_t           vertices[ overlay::shape_triangles( overlay::rounded_points, true ) * 3 ]{ };
			overlay::triangle_sink_t shapes{ vertices, 0, overlay::shape_triangles( overlay::rounded_points, true ) };

			return overlay::add_shape( shapes, outline, overlay::rounded_points, { 0xA80C0D0Fu, 0xFF5B9DFFu, 1.5f } ) &&
			       shapes.m_count == shapes.m_capacity &&
			       !overlay::add_shape( shapes, outline, overlay::rounded_points, { 1, 1, 1 } ) &&
			       vertices[ 0 ].m_colour == 0xA80C0D0Fu;
		}

		// is one label box at least 4 pixels clear of the other, after their shifts?
		bool labels_clear( const overlay::label_box_t& a, const overlay::label_box_t& b ) {
			const float a_top = a.m_y - a.m_shift, b_top = b.m_y - b.m_shift;
			return a_top + a.m_height + 4 <= b_top + 0.001f || b_top + b.m_height + 4 <= a_top + 0.001f ||
			       a.m_x + a.m_width + 4 <= b.m_x || b.m_x + b.m_width + 4 <= a.m_x;
		}

		// three pills at one spot and one apart: the second and third stack
		// up 4 pixels clear; a fourth would go too far; the one apart stays.
		bool check_label_stacking( ) {
			overlay::label_box_t boxes[ 5 ]{
			    { 100, 100, 80, 26, 0, false }, { 110, 104, 60, 26, 0, false }, { 90, 98, 100, 26, 0, false },
			    { 300, 100, 80, 26, 0, false }, { 100, 100, 80, 26, 0, false },
			};

			overlay::layout_labels( boxes, 5, 4, 70 );

			return boxes[ 0 ].m_placed && boxes[ 0 ].m_shift == 0 && boxes[ 1 ].m_placed &&
			       std::fabs( boxes[ 1 ].m_shift - 34 ) < 0.001f && boxes[ 2 ].m_placed &&
			       std::fabs( boxes[ 2 ].m_y - boxes[ 2 ].m_shift - 40 ) < 0.001f && boxes[ 3 ].m_placed &&
			       boxes[ 3 ].m_shift == 0 && !boxes[ 4 ].m_placed && labels_clear( boxes[ 0 ], boxes[ 1 ] ) &&
			       labels_clear( boxes[ 0 ], boxes[ 2 ] ) && labels_clear( boxes[ 1 ], boxes[ 2 ] ) &&
			       labels_clear( boxes[ 0 ], boxes[ 3 ] );
		}

		// the flat shapes: a line is a feathered band, a rounded rectangle's outline stays in its box and faces out, a
		// filled shape takes its triangles, colours blend, and labels stack clear of each other or aren't placed.
		bool test_overlay_shapes( ) {
			if( !check_line_shapes( ) || !check_rounded_shapes( ) )
				return false;

			// colours: over an opaque ground stays opaque; alpha scales.
			const std::uint32_t mixed = overlay::over( 0x80FFFFFFu, 0xFF000000u );
			if( ( mixed >> 24 ) != 0xFF || ( mixed & 0xFF ) < 0x7F || ( mixed & 0xFF ) > 0x81 ||
			    overlay::over( 0, 0 ) != 0 || overlay::over( 0xFF123456u, 0x80FFFFFFu ) != 0xFF123456u ||
			    scale_alpha( 0x80FF0000u, 0.5f ) != 0x40FF0000u || scale_alpha( 0x80FF0000u, 2.0f ) != 0x80FF0000u ||
			    scale_alpha( 0x80FF0000u, -1.0f ) != 0x00FF0000u || overlay::ease_out( 0 ) != 0 ||
			    overlay::ease_out( 1 ) != 1 || !( overlay::ease_out( 0.5f ) > 0.5f ) || overlay::ease_out( 2 ) != 1 )
				return false;

			return check_label_stacking( );
		}

		// a box's twelve edges and six faces, turned as asked.
		bool check_box_shapes( ) {
			// count the edges of each length: four along each axis.
			vector_t edges[ 12 ][ 2 ];
			box_edges( { { 0, 0, 0 }, { 2, 4, 6 }, 0.0f }, edges );
			int lengths[ 3 ]{ };

			for( const auto& edge : edges ) {
				const float dx = edge[ 1 ].m_x - edge[ 0 ].m_x, dy = edge[ 1 ].m_y - edge[ 0 ].m_y,
				            dz     = edge[ 1 ].m_z - edge[ 0 ].m_z;
				const float length = std::sqrt( dx * dx + dy * dy + dz * dz );
				lengths[ 0 ] += std::fabs( length - 2 ) < 0.001f;
				lengths[ 1 ] += std::fabs( length - 4 ) < 0.001f;
				lengths[ 2 ] += std::fabs( length - 6 ) < 0.001f;
			}

			if( lengths[ 0 ] != 4 || lengths[ 1 ] != 4 || lengths[ 2 ] != 4 )
				return false;

			// a quarter turn swaps the box's x and y extents.
			box_edges( { { 0, 0, 0 }, { 2, 4, 6 }, 90.0f }, edges );
			float largest_x = 0;

			for( const auto& edge : edges )
				largest_x = std::fmax( largest_x, std::fabs( edge[ 0 ].m_x ) );

			if( std::fabs( largest_x - 2 ) > 0.001f )
				return false;

			// each face's corners lie half the box out along its normal.
			vector_t faces[ 6 ][ 4 ], normals[ 6 ];
			box_faces( { { 1, 2, 3 }, { 2, 4, 6 }, 30.0f }, faces, normals );
			const float halves[ 3 ]{ 1, 2, 3 };

			for( int face = 0; face < 6; ++face ) {
				for( const vector_t& corner : faces[ face ] ) {
					const float out = ( corner.m_x - 1 ) * normals[ face ].m_x +
					                  ( corner.m_y - 2 ) * normals[ face ].m_y +
					                  ( corner.m_z - 3 ) * normals[ face ].m_z;
					if( std::fabs( out - halves[ face / 2 ] ) > 0.001f )
						return false;
				}
			}

			return true;
		}

		// three shapes on an empty frame fade in, projected, lit and with a depth.
		bool check_shapes_fade_in( WorldDraw& draw, screen_frame_t& frame ) {
			const view_matrix_t view = test_view( );
			std::size_t         triangles{ };
			std::size_t         labels{ };

			// a box, a line and a label.
			if( !draw.add_box( draw_layer_t::triggers, { { 200, 20, 30 }, { 32, 32, 32 }, 0 }, 0xFF00FFFFu ) ||
			    !draw.add_line( draw_layer_t::triggers, { 100, 0, 30 }, { -100, 0, 30 }, 0xFFFFFFFFu ) ||
			    !draw.add_label( draw_layer_t::triggers, { 200, 20, 46 }, "Portal Entry", 0xFF7FD1B9u ) )
				return false;

			// the first frame starts the fade: nothing shows yet.
			draw.frame( frame, view, 1280, 720, 1.0 );
			triangles = frame.m_triangles;
			if( triangles != 0 || !draw.busy( ) )
				return false;

			// faded in: the box's faces (two triangles each) and twelve edges,
			// the line cut at the near plane, the label above the box.
			draw.frame( frame, view, 1280, 720, 1.2 );
			triangles                   = frame.m_triangles;
			const shape_vertex_t* drawn = frame.m_vertices.data( );
			labels                      = frame.m_label_count;
			const screen_label_t* label = frame.m_labels.data( );

			if( triangles != 6 * 2 + 12 * overlay::line_triangles + overlay::line_triangles || labels != 1 ||
			    std::strcmp( label->m_text, "Portal Entry" ) != 0 || label->m_y > 360 ||
			    std::fabs( label->m_x - 640 ) > 0.01f || label->m_opacity != 1.0f || label->m_key == 0 ||
			    draw.count( ) != 3 )
				return false;

			// faces toward the camera lighter and more opaque than the far ones.
			const std::uint32_t front = drawn[ 0 ].m_colour, back = drawn[ 6 * 3 ].m_colour;
			bool                in_depth = true;  // every corner has a depth in the buffer's range

			for( std::size_t index = 0; index < triangles * 3; ++index )
				in_depth = in_depth && drawn[ index ].m_z >= 0.0f && drawn[ index ].m_z < 1.0f;

			if( front == back || !in_depth )
				return false;

			return true;
		}

		// clearing a layer fades out only its own shapes.
		bool check_layers_clear( WorldDraw& draw, screen_frame_t& frame ) {
			const view_matrix_t   view = test_view( );
			std::size_t           triangles{ };
			const shape_vertex_t* drawn = frame.m_vertices.data( );

			// each layer clears only its own shapes; the cleared layer fades out.
			if( !draw.add_line( draw_layer_t::ghost, { 100, 0, 0 }, { 110, 0, 0 }, 0xFFFFA040u ) )
				return false;

			draw.clear( draw_layer_t::triggers );
			draw.frame( frame, view, 1280, 720, 1.25 );

			triangles = frame.m_triangles;
			if( draw.count( ) != 1 || triangles <= overlay::line_triangles )
				return false;

			draw.frame( frame, view, 1280, 720, 1.45 );
			triangles = frame.m_triangles;
			if( triangles != overlay::line_triangles || drawn[ 1 ].m_colour != 0xFFFFA040u )
				return false;

			draw.clear( draw_layer_t::ghost );
			draw.frame( frame, view, 1280, 720, 1.5 );
			draw.frame( frame, view, 1280, 720, 1.7 );

			triangles = frame.m_triangles;
			if( triangles != 0 || draw.busy( ) )
				return false;

			return true;
		}

		// a keyed shape drawn again tweens; a new key fades in.
		bool check_keyed_shapes( WorldDraw& draw, screen_frame_t& frame ) {
			const view_matrix_t   view = test_view( );
			std::size_t           triangles{ };
			const shape_vertex_t* drawn = frame.m_vertices.data( );

			// keyed: drawn again in another colour, it keeps its fade and
			// tweens; a new key in a layer that shows fades in.
			draw.add_line( draw_layer_t::triggers, { 200, 0, 0 }, { 200, 10, 0 }, 0xFF000000u, 7 );
			draw.frame( frame, view, 1280, 720, 2.0 );
			draw.frame( frame, view, 1280, 720, 2.2 );
			draw.clear( draw_layer_t::triggers );
			draw.add_line( draw_layer_t::triggers, { 200, 0, 0 }, { 200, 10, 0 }, 0xFF0000FFu, 7 );
			draw.add_line( draw_layer_t::triggers, { 200, 0, 0 }, { 200, 10, 0 }, 0xFFFF0000u, 8 );
			draw.frame( frame, view, 1280, 720, 2.26 );
			triangles = frame.m_triangles;

			const std::uint32_t tweening  = drawn[ 1 ].m_colour,
			                    appearing = drawn[ overlay::line_triangles * 3 + 1 ].m_colour;
			if( triangles != 2 * overlay::line_triangles || ( tweening >> 24 ) != 0xFF || ( tweening & 0xFF ) == 0 ||
			    ( tweening & 0xFF ) == 0xFF || ( appearing >> 24 ) == 0 || ( appearing >> 24 ) == 0xFF ||
			    draw.count( ) != 2 )
				return false;

			// clear the layer and let it fade out, for the next check.
			draw.clear( draw_layer_t::triggers );
			draw.frame( frame, view, 1280, 720, 2.5 );
			draw.frame( frame, view, 1280, 720, 2.7 );

			return true;
		}

		// a panel's shade dims the labels under it, and lets them go again.
		bool check_label_shade( WorldDraw& draw, screen_frame_t& frame ) {
			const view_matrix_t view = test_view( );

			// a panel over the screen's right dims the labels under it, fading
			// in; moved to the left, away from the label, it fades out.
			draw.add_label( draw_layer_t::triggers, { 200, 20, 46 }, "Portal Entry", 0xFF7FD1B9u );
			draw.frame( frame, view, 1280, 720, 3.0 );
			draw.frame( frame, view, 1280, 720, 3.2 );
			draw.set_label_shade( shade_side_t::right, 900.0f );
			draw.frame( frame, view, 1280, 720, 3.26 );
			const float dimming = frame.m_labels[ 0 ].m_opacity;
			draw.frame( frame, view, 1280, 720, 3.4 );
			const float dimmed = frame.m_labels[ 0 ].m_opacity;
			draw.set_label_shade( shade_side_t::left, 100.0f );
			draw.frame( frame, view, 1280, 720, 3.6 );

			if( frame.m_label_count != 1 || !( dimming < 1.0f && dimming > dimmed ) ||
			    std::fabs( dimmed - WorldDraw::label_shade_alpha ) > 0.01f || frame.m_labels[ 0 ].m_opacity != 1.0f )
				return false;

			draw.set_label_shade( shade_side_t::none, 0.0f );
			draw.clear( draw_layer_t::triggers );
			draw.frame( frame, view, 1280, 720, 3.8 );
			draw.frame( frame, view, 1280, 720, 4.0 );

			return true;
		}

		// a box's edges and faces; shapes reach the screen through the triple buffer and fade in and out; a keyed shape
		// redrawn keeps its fade and tweens; clearing publishes one empty frame, then frames cost nothing.
		bool test_world_draw( ) {
			// the shapes themselves.
			if( !check_box_shapes( ) )
				return false;

			// an empty drawing gives an empty frame.
			auto frame         = std::make_unique< screen_frame_t >( );
			auto draw          = std::make_unique< WorldDraw >( );
			frame->m_triangles = 99;
			draw->frame( *frame, test_view( ), 1280, 720, 0.0 );

			if( frame->m_triangles != 0 )
				return false;

			// one drawing, frame after frame.
			if( !check_shapes_fade_in( *draw, *frame ) || !check_layers_clear( *draw, *frame ) ||
			    !check_keyed_shapes( *draw, *frame ) || !check_label_shade( *draw, *frame ) )
				return false;

			// a full list refuses more.
			for( std::size_t index = 0; index < WorldDraw::max_shapes; ++index )
				draw->add_line( draw_layer_t::triggers, { 100, 0, 0 }, { 110, 0, 0 }, 0 );

			// and keys differ by text, never zero.
			return !draw->add_line( draw_layer_t::ghost, { 100, 0, 0 }, { 110, 0, 0 }, 0 ) &&
			       text_key( "a" ) != text_key( "b" ) && text_key( "" ) != 0;
		}

		// a published world frame shows at every present until a newer one; one drawn against the scene's depth shows
		// at the next present only, and one that couldn't is drawn over everything; with every frame in use there is
		// none.
		bool test_screen_lines( ) {
			// nothing to show before the first frame.
			auto lines    = std::make_unique< ScreenLines >( );
			bool in_scene = true;
			if( lines->pending( ) || lines->present( in_scene ) || in_scene )
				return false;

			// publish two frames: the newer one is shown, again and again.
			screen_frame_t* first = lines->begin( );
			first->m_triangles    = 1;
			lines->publish( first );

			screen_frame_t* second = lines->begin( );
			if( !second || second == first )
				return false;

			second->m_triangles = 2;
			lines->publish( second );

			if( !lines->pending( ) || lines->present( in_scene ) != second || in_scene ||
			    lines->present( in_scene ) != second || !lines->pending( ) )
				return false;

			// one drawn against the scene's depth shows once.
			screen_frame_t* scene = lines->begin( );
			scene->m_triangles    = 3;
			lines->show( scene, true );

			if( !lines->pending( ) || lines->present( in_scene ) != scene || !in_scene || lines->pending( ) ||
			    lines->present( in_scene ) || in_scene )
				return false;

			// one that couldn't use the depth is drawn over everything.
			screen_frame_t* whole = lines->begin( );
			lines->show( whole, false );

			if( lines->present( in_scene ) != whole || in_scene )
				return false;

			// one published just before the 3D view came back never shows after it.
			screen_frame_t* paused = lines->begin( );
			paused->m_triangles    = 4;
			lines->publish( paused );
			whole = lines->begin( );
			lines->show( whole, true );

			if( lines->present( in_scene ) != whole || !in_scene || lines->pending( ) || lines->present( in_scene ) )
				return false;

			// whole is held; the rest can be filled, then none.
			screen_frame_t* taken[ ScreenLines::frame_count ]{ };
			std::size_t     count = 0;
			while( count < ScreenLines::frame_count && ( taken[ count ] = lines->begin( ) ) != nullptr )
				++count;

			if( count != ScreenLines::frame_count - 1 || lines->begin( ) )
				return false;

			lines->release( taken[ 1 ] );
			return lines->begin( ) == taken[ 1 ] && lines->index_of( whole ) < ScreenLines::frame_count &&
			       lines->index_of( nullptr ) >= ScreenLines::frame_count;
		}

		// the right half of a screen split side by side: projected as a
		// 640 x 720 view, then moved 640 across.
		bool check_right_half( const screen_frame_t& left, const screen_frame_t& right ) {
			const screen_label_t& on_left  = left.m_labels[ 0 ];
			const screen_label_t& on_right = right.m_labels[ 0 ];

			// each frame and label is tagged and placed by its view.
			if( left.m_view != 1 || right.m_view != 2 || left.m_label_count != 1 || right.m_label_count != 1 ||
			    std::fabs( on_left.m_x - 320 ) > 0.01f || std::fabs( on_right.m_x - 960 ) > 0.01f ||
			    on_right.m_view != 2 || on_right.m_area.m_x != 640 || on_left.m_key == on_right.m_key ||
			    right.m_triangles == 0 || right.m_triangles != left.m_triangles )
				return false;

			// the same triangles, 640 pixels across.
			for( std::size_t vertex = 0; vertex < right.m_triangles * 3; ++vertex ) {
				if( std::fabs( right.m_vertices[ vertex ].m_x - left.m_vertices[ vertex ].m_x - 640 ) > 0.01f ||
				    right.m_vertices[ vertex ].m_y != left.m_vertices[ vertex ].m_y )
					return false;
			}

			return true;
		}

		// split screen: each view's frame is projected with its own rect and matrix, labels tagged and keyed per view;
		// the second view's frame joins the first's at the next present, and labels of two views never push each other.
		bool test_world_draw_split( ) {
			auto                draw  = std::make_unique< WorldDraw >( );
			auto                whole = std::make_unique< screen_frame_t >( );
			const view_matrix_t view  = test_view( );

			if( !draw->add_label( draw_layer_t::debug, { 200, 20, 46 }, "Split", 0xFF7FD1B9u ) ||
			    !draw->add_line( draw_layer_t::debug, { 100, 0, 30 }, { -100, 0, 30 }, 0xFFFFFFFFu ) )
				return false;

			// without a split the frame is view 0 over the whole screen.
			draw->frame( *whole, view, 1280, 720, 0.0 );
			draw->frame( *whole, view, 1280, 720, 0.2 );

			if( whole->m_label_count != 1 || whole->m_view != 0 || whole->m_labels[ 0 ].m_view != 0 ||
			    whole->m_area.m_width != 1280 )
				return false;

			// draw the left and the right view.
			auto                lines = std::make_unique< ScreenLines >( );
			screen_frame_t*     left  = lines->begin( );
			screen_frame_t*     right = lines->begin( );
			const screen_view_t right_area{ 640, 0, 640, 720 };
			draw->frame_view( *left, view, { 0, 0, 640, 720 }, 0, 1280, 720, 0.21 );
			draw->frame_view( *right, view, right_area, 1, 1280, 720, 0.21 );

			if( !check_right_half( *left, *right ) )
				return false;

			// the left view drew nothing: the right's frame is kept, with both labels.
			left->m_triangles = 0;
			lines->show( left, true );
			lines->show( right, true );
			bool in_scene = false;

			const screen_frame_t* shown = lines->present( in_scene );
			if( shown != right || !in_scene || shown->m_label_count != 2 || shown->m_labels[ 1 ].m_view != 1 ||
			    lines->pending( ) )
				return false;

			// the left frame went back: every frame but the one held can be filled.
			std::size_t free = 0;
			while( lines->begin( ) )
				++free;

			if( free != ScreenLines::frame_count - 1 )
				return false;

			// two pills at one spot in different views both stay put.
			overlay::label_box_t boxes[ 2 ]{ { 100, 100, 80, 26, 0, false, 1 }, { 100, 100, 80, 26, 0, false, 2 } };
			overlay::layout_labels( boxes, 2, 4, 70 );

			return boxes[ 0 ].m_placed && boxes[ 1 ].m_placed && boxes[ 1 ].m_shift == 0;
		}

		// draws one slot's view: its triangles, and the colour other than white it shows (all ones for two).
		std::size_t draw_slot( WorldDraw& draw, screen_frame_t& frame, std::uint8_t slot, double& now,
		                       std::uint32_t& other ) {
			draw.set_slot( slot );
			draw.frame_view( frame, test_view( ), { 0, 0, 640, 720 }, slot, 1280, 720, now );
			now += 0.2;
			other = 0;

			for( std::size_t vertex = 0; vertex < frame.m_triangles * 3; ++vertex ) {
				const std::uint32_t colour = frame.m_vertices[ vertex ].m_colour & 0xFFFFFFu;
				if( colour != 0xFFFFFFu )
					other = other && other != colour ? 0xFFFFFFFFu : colour;
			}

			return frame.m_triangles;
		}

		// split screen: a screen rect kept to a slot shows in that slot's view only and replaces only its own slot's. a
		// view's slot is the engine's active one while drawing, else slot 0 and the local player.
		bool test_world_draw_slots( ) {
			// a white rect for every slot, and one each in blue and orange for slots 0 and 1.
			auto                    draw  = std::make_unique< WorldDraw >( );
			auto                    frame = std::make_unique< screen_frame_t >( );
			constexpr std::uint32_t white{ 0xFFFFFFu }, blue{ 0x0000FFu }, orange{ 0xFF8000u };

			if( !draw->add_screen_rect( draw_layer_t::crosshair, { -1, -1, 2, 2 }, 0xFF000000u | white, 1 ) ||
			    !draw->add_screen_rect( draw_layer_t::crosshair, { -20, 0, 4, 4 }, 0xFF000000u | blue, 2, 0 ) ||
			    !draw->add_screen_rect( draw_layer_t::crosshair, { 16, 0, 4, 4 }, 0xFF000000u | orange, 2, 1 ) )
				return false;

			// draw until slot 0's rects have faded in; slot 1 then shows its own colour.
			double now = 0.0;

			std::uint32_t other{ };

			for( int fade = 0; fade < 4; ++fade )
				draw_slot( *draw, *frame, 0, now, other );

			if( draw_slot( *draw, *frame, 0, now, other ) != 4 || other != blue ||
			    draw_slot( *draw, *frame, 1, now, other ) != 4 || other != orange )
				return false;

			// built again with slot 1's first: each takes its own slot's place,
			// so neither tweens from the other's colour.
			draw->clear( draw_layer_t::crosshair );

			if( !draw->add_screen_rect( draw_layer_t::crosshair, { -1, -1, 2, 2 }, 0xFF000000u | white, 1 ) ||
			    !draw->add_screen_rect( draw_layer_t::crosshair, { 16, 0, 4, 4 }, 0xFF000000u | orange, 2, 1 ) ||
			    !draw->add_screen_rect( draw_layer_t::crosshair, { -20, 0, 4, 4 }, 0xFF000000u | blue, 2, 0 ) ||
			    draw->count( ) != 3 || draw_slot( *draw, *frame, 0, now, other ) != 4 || other != blue ||
			    draw_slot( *draw, *frame, 1, now, other ) != 4 || other != orange )
				return false;

			// the engine's active slot counts only while drawing, and the player follows the slot.
			if( !( view_slot( true, 0 ) == 0 && view_slot( true, 1 ) == 1 && view_slot( false, 1 ) == 0 &&
			       view_slot( true, -1 ) == 0 && slot_player( true, 0, 7 ) == 1 && slot_player( true, 1, 7 ) == 2 &&
			       slot_player( false, 1, 2 ) == 2 && slot_player( false, 0, 1 ) == 1 ) )
				return false;

			// a view's centre from the screen's, where its crosshair is drawn: split halves, an odd width, the whole
			// screen; the 1 by 1 view past the corner isn't on the screen.
			std::int32_t x{ }, y{ };
			const auto   centre = [ & ]( const screen_view_t& area, float width, float height, std::int32_t want_x,
                                       std::int32_t want_y ) {
                return view_centre( area, width, height, x, y ) && x == want_x && y == want_y;
			};

			return centre( { 0, 0, 1280, 360 }, 1280, 720, 0, -180 ) &&
			       centre( { 0, 360, 1280, 360 }, 1280, 720, 0, 180 ) &&
			       centre( { 0, 0, 640, 720 }, 1281, 720, -320, 0 ) && centre( { 0, 0, 1280, 720 }, 1280, 720, 0, 0 ) &&
			       !view_centre( { 1280, 720, 1, 1 }, 1280, 720, x, y ) &&
			       !view_centre( { 0, 0, 1280, 720 }, 640, 360, x, y );
		}

		// a screen rect's sides between whole pixels: the pixels
		// covered in part get as much as they're covered; whole sides give
		// the one span, as before.
		bool test_cover_spans( ) {
			cover_span_t spans[ 3 ];
			const auto   is = [ & ]( std::size_t index, float from, float to, float cover ) {
                return spans[ index ].m_from == from && spans[ index ].m_to == to && spans[ index ].m_cover == cover;
			};

			// whole sides: one full span.
			if( !( cover_spans( 2.0f, 6.0f, spans ) == 1 && is( 0, 2.0f, 6.0f, 1.0f ) ) )
				return false;

			// part pixels at both ends.
			if( !( cover_spans( 1.5f, 4.25f, spans ) == 3 && is( 0, 1.0f, 2.0f, 0.5f ) && is( 1, 2.0f, 4.0f, 1.0f ) &&
			       is( 2, 4.0f, 5.0f, 0.25f ) ) )
				return false;

			// inside one pixel, and across zero.
			if( !( cover_spans( 0.25f, 0.75f, spans ) == 1 && is( 0, 0.0f, 1.0f, 0.5f ) ) )
				return false;

			if( !( cover_spans( -0.5f, 0.5f, spans ) == 2 && is( 0, -1.0f, 0.0f, 0.5f ) && is( 1, 0.0f, 1.0f, 0.5f ) ) )
				return false;

			// no width, no span.
			return cover_spans( 3.0f, 3.0f, spans ) == 0;
		}

		// circles of 10 and 20 pixels, 100 apart: every point on its circle,
		// the bigger one owning more of the outline, facing outward.
		bool check_capsule_outline( ) {
			outline_point_t outline[ outline_points ];
			capsule_outline( { 100, 100, 10, 0 }, { 200, 100, 20, 0 }, outline );
			std::size_t on_b = 0, switches = 0;
			bool        hugs = true;

			for( std::size_t index = 0; index < outline_points; ++index ) {
				const outline_point_t& point  = outline[ index ];
				const float            cx     = point.m_on_b ? 200.0f : 100.0f;
				const float            radius = point.m_on_b ? 20.0f : 10.0f;
				hugs = hugs && std::fabs( std::hypot( point.m_x - cx, point.m_y - 100.0f ) - radius ) < 0.01f &&
				       ( point.m_x - cx ) * point.m_nx + ( point.m_y - 100.0f ) * point.m_ny > 0;
				on_b += point.m_on_b ? 1 : 0;
				switches += point.m_on_b != outline[ ( index + 1 ) % outline_points ].m_on_b ? 1 : 0;
			}

			return hugs && on_b > outline_points / 2 && switches == 2;
		}

		// 200 units ahead: a capsule, a ribbon, a line, a handle; a capsule
		// around the camera and a ribbon behind it draw nothing.
		bool add_soft_shapes( WorldDraw& draw ) {
			return draw.add_capsule( draw_layer_t::ghost, { 210, 20, 20 }, { 210, 20, 40 }, 10, 0x665B9DFFu,
			                         0xE6ADCEFFu ) &&
			       draw.add_ribbon( draw_layer_t::ghost, { 210, 0, 30 }, { 210, 40, 30 }, 8, 0, 0x805B9DFFu,
			                        0x005B9DFFu ) &&
			       draw.add_line( draw_layer_t::ghost, { 210, 0, 0 }, { 210, 10, 0 }, 0xFFFFFFFFu ) &&
			       draw.add_capsule( draw_layer_t::ghost, { 12, 20, 30 }, { 12, 20, 30 }, 10, 1, 1 ) &&
			       draw.add_ribbon( draw_layer_t::ghost, { -50, 0, 30 }, { 210, 0, 30 }, 8, 8, 1, 1 ) &&
			       !draw.add_capsule( draw_layer_t::ghost, { }, { }, 0.0f, 1, 1 ) &&
			       draw.add_dot( draw_layer_t::ghost, { 210, 20, 30 }, 4.5f, 0xFFECEDEFu, 0xFF5B9DFFu ) &&
			       !draw.add_dot( draw_layer_t::ghost, { }, 0.0f, 1, 1 );
		}

		// the soft shapes: a capsule's outline hugs its two circles; its triangles and a ribbon's reach the screen; one
		// the camera is in or behind draws nothing; clearing fades out, then publishes one empty frame.
		bool test_world_draw_shapes( ) {
			// a point 100 ahead projects with its depth and pixel scale.
			const view_matrix_t view = test_view( );
			screen_point_t      ahead{ };
			const bool          projected = world_to_screen( view, { 110, 20, 30 }, 1280, 720, ahead ) &&
			                       std::fabs( ahead.m_w - 100 ) < 0.01f &&
			                       std::fabs( pixel_scale( view, 1280, 720 ) - 500 ) < 0.01f;

			if( !projected || !check_capsule_outline( ) )
				return false;

			auto frame = std::make_unique< screen_frame_t >( );
			auto draw  = std::make_unique< WorldDraw >( );

			if( !add_soft_shapes( *draw ) )
				return false;

			// faded in: only the visible shapes' triangles, the first one faint.
			draw->frame( *frame, view, 1280, 720, 0.0 );
			draw->frame( *frame, view, 1280, 720, 0.2 );
			std::size_t           triangles = frame->m_triangles;
			const shape_vertex_t* vertices  = frame->m_vertices.data( );
			const bool            drawn     = triangles == outline_points * 7 + 2 + 4 + overlay::line_triangles +
			                                    overlay::shape_triangles( 16, true ) &&
			                   vertices[ 0 ].m_colour == 0x1A5B9DFFu;

			// cleared: still there while fading, then gone.
			draw->clear( draw_layer_t::ghost );
			draw->frame( *frame, view, 1280, 720, 0.25 );
			triangles         = frame->m_triangles;
			const bool fading = triangles != 0 && draw->busy( );
			draw->frame( *frame, view, 1280, 720, 0.45 );
			triangles = frame->m_triangles;

			return drawn && fading && triangles == 0 && !draw->busy( );
		}

		// a batch of user commands: the newest first, then backups; only the
		// newest and the dropped ones count, and none while paused.
		bool test_batch_buttons( ) {
			// four commands, one button each.
			sdk::CUserCmd       commands[ 4 ]{ };
			const std::uint32_t buttons[]{ button_jump, button_duck, button_attack, button_use };

			for( std::size_t index = 0; index < 4; ++index )
				commands[ index ].buttons = buttons[ index ];

			// the new and dropped commands count, never more than the batch holds.
			return batch_buttons( commands, 1, 4, 0, false ) == button_jump &&
			       batch_buttons( commands, 2, 4, 0, false ) == ( button_jump | button_duck ) &&
			       batch_buttons( commands, 2, 4, 1, false ) == ( button_jump | button_duck | button_attack ) &&
			       batch_buttons( commands, 2, 4, 9, false ) ==
			           ( button_jump | button_duck | button_attack | button_use ) &&
			       batch_buttons( commands, 6, 4, 0, false ) ==
			           ( button_jump | button_duck | button_attack | button_use ) &&
			       batch_buttons( commands, 2, 4, 0, true ) == 0 && batch_buttons( commands, 0, 4, 0, false ) == 0 &&
			       batch_buttons( nullptr, 2, 4, 0, false ) == 0;
		}

		// the ticks the command source was asked for.
		struct asked_t {
			std::int32_t m_ticks[ 4 ];
			std::int32_t m_count;
		};

		// a feature's commands: none for tick 49, and a range of its own for tick 50.
		bool give_commands( void* context, std::int32_t tick, player_command_t& command ) {
			auto* seen                           = static_cast< asked_t* >( context );
			seen->m_ticks[ seen->m_count++ & 3 ] = tick;

			if( tick == 49 )
				return false;  // this one keeps its own

			command.m_angles  = { 10.0f, static_cast< float >( tick ), 0.0f };
			command.m_forward = 175.0f;
			command.m_side    = -175.0f;
			command.m_buttons = button_jump;
			command.m_impulse = 101;
			command.m_mouse_x = -4;

			if( tick == 50 ) {
				command.m_used         = 1001;
				command.m_used_through = 124;
			}

			return true;
		}

		// a feature's inputs replace the movement of every command it gives one for, by the tick each was made on;
		// numbers, ticks, seeds and refused commands stay as they were.
		bool test_replace_commands( ) {
			// three commands, newest first, each with inputs of its own.
			sdk::CUserCmd commands[ 3 ]{ };

			for( std::int32_t index = 0; index < 3; ++index ) {
				commands[ index ].command_number = 100 - index;
				commands[ index ].tick_count     = 50 - index;
				commands[ index ].random_seed    = 7;
				commands[ index ].forwardmove    = -1.0f;
				commands[ index ].buttons        = button_duck;
				commands[ index ].weaponselect   = 3;
				commands[ index ].m_used         = 7;
			}

			// hand three commands to the source.
			asked_t asked{ };

			replace_commands( commands, 3, &give_commands, &asked );

			// the inputs are the source's, the rest stays, and tick 49 keeps its own.
			const sdk::CUserCmd& newest   = commands[ 0 ];
			const bool           replaced = newest.viewangles.x == 10.0f && newest.viewangles.y == 50.0f &&
			                      newest.forwardmove == 175.0f && newest.sidemove == -175.0f && newest.upmove == 0.0f &&
			                      newest.buttons == button_jump && newest.impulse == 101 && newest.mousedx == -4 &&
			                      newest.mousedy == 0 && commands[ 2 ].viewangles.y == 48.0f &&
			                      commands[ 2 ].forwardmove == 175.0f && newest.m_used == 1001 &&
			                      newest.m_used_through == 124 && commands[ 2 ].m_used == 0;
			const bool kept = newest.command_number == 100 && newest.tick_count == 50 && newest.random_seed == 7 &&
			                  newest.weaponselect == 3 && commands[ 1 ].forwardmove == -1.0f &&
			                  commands[ 1 ].buttons == button_duck && commands[ 1 ].m_used == 7;
			const bool asked_each = asked.m_count == 3 && asked.m_ticks[ 0 ] == 50 && asked.m_ticks[ 1 ] == 49 &&
			                        asked.m_ticks[ 2 ] == 48;

			// no commands or no source: nothing happens.
			replace_commands( nullptr, 3, &give_commands, &asked );
			replace_commands( commands, 3, nullptr, &asked );

			return replaced && kept && asked_each && asked.m_count == 3;
		}

		// is this one of the buttons let go of?
		bool held_button_listed( const char* name ) {
			return std::any_of( std::begin( held_buttons ), std::end( held_buttons ),
			                    [ name ]( const char* button ) { return std::strcmp( button, name ) == 0; } );
		}

		// the buttons let go of after a demo: movement and action keys, each once, without its '-', and none of the
		// pairs that act on the game's UI as they go up (leaderboard, scoreboard, menus).
		bool test_held_buttons( ) {
			// every name is a bare one that fits a command, and none is listed twice.
			for( std::size_t index = 0; index < held_button_count; ++index ) {
				const char* name = held_buttons[ index ];
				if( !name || !name[ 0 ] || name[ 0 ] == '+' || name[ 0 ] == '-' || std::strlen( name ) + 2 > 32 )
					return false;

				for( std::size_t other = index + 1; other < held_button_count; ++other ) {
					if( std::strcmp( name, held_buttons[ other ] ) == 0 )
						return false;
				}
			}

			// the movement and action keys are in the list, the UI's are not.
			const char* const keys[]{ "moveleft", "moveright", "forward", "back",  "jump", "duck",
			                          "use",      "attack",    "attack2", "speed", "walk", "zoom" };
			const char* const ui[]{
			    "leaderboard", "mouse_menu", "mouse_menu_playtest", "mouse_menu_taunt", "score",
			    "showscores",  "graph",      "quick_ping",          "showportals",      "posedebug",
			    "camin",       "camout",     "camdistance",         "cammousemove",     "demoui2",
			    "showbudget",  "showvprof",  "vgui_drawtree",       "mat_texture_list", "voicerecord" };

			return std::all_of( std::begin( keys ), std::end( keys ), held_button_listed ) &&
			       std::none_of( std::begin( ui ), std::end( ui ), held_button_listed );
		}

		// laid out like the game's: input system bits, the engine's key table and two kbutton_t per player.
		struct held_memory_t {
			std::uint32_t m_bits[ 4 ];
			std::uint8_t  m_keys[ 4 ][ 8 ];
			std::int32_t  m_forward[ 6 ];
			std::int32_t  m_duck[ 6 ];
			std::int32_t  m_tick;  // anything else
		};

		// the two keys the input tests hold.
		constexpr int forward_key{ 2 };  // held now: down in every layer
		constexpr int duck_key{ 3 };     // held at the save only

		// the input as it is now, with one key held.
		held_memory_t input_now( ) {
			held_memory_t now{ };
			now.m_bits[ 0 ]                = 1u << forward_key;
			now.m_keys[ forward_key ][ 0 ] = 0x11;  // the bind pointer's low byte
			now.m_keys[ forward_key ][ 4 ] = 0x08 | 1;
			now.m_forward[ 0 ]             = forward_key;
			now.m_forward[ 2 ]             = 1;
			now.m_tick                     = 500;

			return now;
		}

		// the savestate's memory, with another key held.
		held_memory_t input_saved( ) {
			held_memory_t saved{ };
			saved.m_bits[ 0 ]                = 1u << duck_key;
			saved.m_keys[ duck_key ][ 0 ]    = 0x22;
			saved.m_keys[ duck_key ][ 4 ]    = 0x08 | 1;
			saved.m_keys[ forward_key ][ 0 ] = 0x33;
			saved.m_duck[ 0 ]                = duck_key;
			saved.m_duck[ 2 ]                = 1;
			saved.m_tick                     = 100;

			return saved;
		}

		// a savestate load leaves the held input as it is now and everything else as the savestate has it, laid out
		// like the game's: input system bits, the engine's key table and two kbutton_t per split screen player.
		bool test_held_input_merge( ) {
			const held_memory_t now   = input_now( );
			const held_memory_t saved = input_saved( );

			// keep the held input's spans.
			held_memory_t                 memory = now;
			auto* const                   base   = reinterpret_cast< std::uint8_t* >( &memory );
			savestates::KeptMemory        kept;
			const savestates::kept_span_t spans[]{
			    { base + offsetof( held_memory_t, m_bits ), sizeof( memory.m_bits ), 0, 1 },
			    { base + offsetof( held_memory_t, m_keys ) + 4, 1, 8, 4 },
			    { base + offsetof( held_memory_t, m_forward ), sizeof( memory.m_forward ), 0, 1 },
			    { base + offsetof( held_memory_t, m_duck ), sizeof( memory.m_duck ), 0, 1 },
			};

			for( const savestates::kept_span_t& span : spans ) {
				if( !kept.add( span ) )
					return false;
			}

			// load the savestate over it.
			kept.take( );
			memory = saved;
			kept.put_back( );

			// what is held is as it was before the load.
			const bool held = memory.m_bits[ 0 ] == now.m_bits[ 0 ] && memory.m_keys[ forward_key ][ 4 ] == 9 &&
			                  memory.m_keys[ duck_key ][ 4 ] == 0 && memory.m_forward[ 0 ] == forward_key &&
			                  memory.m_forward[ 2 ] == 1 && memory.m_duck[ 0 ] == 0 && memory.m_duck[ 2 ] == 0;

			// the rest is the savestate's, the binds among it.
			const bool restored = memory.m_tick == 100 && memory.m_keys[ forward_key ][ 0 ] == 0x33 &&
			                      memory.m_keys[ duck_key ][ 0 ] == 0x22;

			// spans that can't be kept are refused; truncate drops the last ones.
			std::uint8_t byte{ };
			const bool   refused = !kept.add( { nullptr, 1, 0, 1 } ) && !kept.add( { &byte, 0, 0, 1 } ) &&
			                     !kept.add( { &byte, 4, 2, 2 } ) &&
			                     !kept.add( { &byte, savestates::KeptMemory::byte_limit, 0, 1 } );
			kept.truncate( 1 );
			memory = saved;
			kept.put_back( );
			const bool truncated = kept.count( ) == 1 && memory.m_bits[ 0 ] == now.m_bits[ 0 ] &&
			                       memory.m_forward[ 0 ] == 0;

			return held && restored && refused && truncated;
		}

		// the engine's block for a loaded map (48 MB on Linux) once missed the
		// arena: it grew by less than its own search asks for.
		bool test_arena_big_blocks( ) {
			namespace arena = savestates::arena;

			if( !arena::initialize( std::size_t{ 256 } << 20 ) )
				return false;

			// blocks of the sizes a map load asks for all come from the arena.
			for( const std::size_t megabytes : { 1u, 16u, 33u, 48u, 65u } ) {
				void* const block = arena::allocate( ( megabytes << 20 ) + 19 );
				if( !block || !arena::contains( block ) )
					return false;

				arena::free( block );
			}

			// and the arena is still sound.
			char error[ 128 ]{ };
			return arena::check( error, sizeof( error ) );
		}

		// after a load the server hears no confirmed tick but the full update's own, once the guest has it, and any
		// request for another one.
		bool test_confirmed_ticks( ) {
			ConfirmedTicks ticks;

			// before any load every tick is heard.
			const bool idle = ticks.accepts( 500, -1, false );

			// after one, only a request or the full update's own tick, once it has arrived.
			ticks.start( );
			const bool before  = !ticks.accepts( 500, -1, true );    // the full update isn't out yet
			const bool stale   = !ticks.accepts( 501, 120, false );  // from before the load
			const bool same    = !ticks.accepts( 120, 120, false );  // the same number, also from before it
			const bool older   = !ticks.accepts( 119, 120, true );
			const bool request = ticks.accepts( -1, 120, false ) && !ticks.accepts( 502, 120, false );
			const bool arrived = ticks.accepts( 120, 120, true ) && ticks.accepts( 121, -1, false );

			// a second load starts over; the level's end stops it.
			ticks.start( );
			const bool again = !ticks.accepts( 121, 90, false );
			ticks.stop( );

			return idle && before && stale && same && older && request && arrived && again &&
			       ticks.accepts( 121, 90, false );
		}

		// a savestate waits while the channel has anything reliable on its way, wherever the engine keeps it.
		bool test_nothing_reliable_waits( ) {
			struct channel_t {
				std::int32_t m_stream;
				std::int32_t m_waiting[ 2 ];
				std::int32_t m_received[ 2 ];
				std::int32_t m_parts[ 8 ][ 3 ];
			};

			// the channel's fields laid out as the engine's.
			game::online_guest_layout_t layout{ };
			layout.m_stream_bits       = offsetof( channel_t, m_stream );
			layout.m_waiting_messages  = offsetof( channel_t, m_waiting );
			layout.m_waiting_files     = layout.m_waiting_messages + 4;
			layout.m_received_messages = offsetof( channel_t, m_received );
			layout.m_received_files    = layout.m_received_messages + 4;
			layout.m_sub_channels      = offsetof( channel_t, m_parts );
			layout.m_sub_channel_size  = sizeof( channel_t::m_parts[ 0 ] );
			layout.m_sub_channel_count = 8;
			layout.m_sub_channel_state = 8;

			channel_t channel{ };

			// a free part keeps what it carried last.
			channel.m_parts[ 7 ][ 0 ] = 4;

			if( !nothing_reliable_waits( &channel, layout ) )
				return false;

			// anything on its way, in any of these fields, means waiting.
			for( std::int32_t* const field :
			     { &channel.m_stream, &channel.m_waiting[ 0 ], &channel.m_waiting[ 1 ], &channel.m_received[ 0 ],
			       &channel.m_received[ 1 ], &channel.m_parts[ 0 ][ 2 ], &channel.m_parts[ 7 ][ 2 ] } ) {
				*field = 1;

				if( nothing_reliable_waits( &channel, layout ) )
					return false;

				*field = 0;
			}

			return true;
		}

		struct entry_t {
			std::string m_name;
			std::string m_data;
			bool        m_sent;
		};

		struct table_t {
			std::vector< entry_t > m_entries;
			std::size_t            m_room{ 8 };

			int GetNumStrings( ) const {
				return static_cast< int >( m_entries.size( ) );
			}

			const char* GetString( int index ) const {
				return m_entries[ static_cast< std::size_t >( index ) ].m_name.c_str( );
			}

			const void* GetStringUserData( int index, int* size ) const {
				const std::string& data = m_entries[ static_cast< std::size_t >( index ) ].m_data;
				*size                   = static_cast< int >( data.size( ) );

				return data.empty( ) ? nullptr : data.data( );
			}

			// as the engine's: an entry is sent only when its data changes.
			void SetStringUserData( int index, int size, const void* data ) {
				entry_t&          entry = m_entries[ static_cast< std::size_t >( index ) ];
				const std::string next  = data ? std::string( static_cast< const char* >( data ),
				                                              static_cast< std::size_t >( size ) )
				                               : std::string{ };
				entry.m_sent            = entry.m_sent || next != entry.m_data;
				entry.m_data            = next;
			}

			int AddString( bool, const char* name, int size, const void* data ) {
				if( m_entries.size( ) >= m_room )
					return 0xffff;

				m_entries.push_back(
				    { name,
				      data ? std::string( static_cast< const char* >( data ), static_cast< std::size_t >( size ) )
				           : std::string{ },
				      true } );

				return GetNumStrings( ) - 1;
			}
		};

		// one entry of the table that was put back.
		bool entry_is( const table_t& loaded, std::size_t index, const char* name, const std::string& data,
		               bool sent ) {
			const entry_t& entry = loaded.m_entries[ index ];
			return entry.m_name == name && entry.m_data == data && entry.m_sent == sent;
		}

		// after a load every index of the server's string tables means
		// what it meant to the guest before it.
		bool test_string_table_copy( ) {
			// the table as it was saved, then changed: two entries differ and two are new.
			const table_t saved{ { { "same", "a", false }, { "changed", "old", false }, { "emptied", "", false } } };
			table_t       before         = saved;
			before.m_entries[ 1 ].m_data = "new";
			before.m_entries[ 2 ].m_data = "x";
			before.m_entries.push_back( { "cube", "", false } );
			before.m_entries.push_back( { "turret", std::string( "\0b", 2 ), false } );
			StringTableCopy copy;
			copy.take( before );

			// put back on the loaded table: only what differs is sent.
			table_t    loaded = saved;
			const auto result = copy.put_back( loaded );

			const bool back = result.m_added == 2 && result.m_moved == 0 && result.m_changed == 2 &&
			                  loaded.m_entries.size( ) == 5 && entry_is( loaded, 0, "same", "a", false ) &&
			                  entry_is( loaded, 1, "changed", "old", true ) &&
			                  entry_is( loaded, 2, "emptied", "", true ) && entry_is( loaded, 3, "cube", "", true ) &&
			                  entry_is( loaded, 4, "turret", std::string( "\0b", 2 ), true );

			// a full table: the entry that finds no room is counted.
			table_t full     = saved;
			full.m_room      = 4;
			const auto moved = copy.put_back( full );

			// nothing new since the save: nothing is sent.
			table_t untouched = saved;
			copy.take( untouched );
			const auto none = copy.put_back( untouched );

			return back && moved.m_added == 2 && moved.m_moved == 1 && !none.m_added && !none.m_changed &&
			       !untouched.m_entries[ 0 ].m_sent;
		}

		// the kbutton_t a "+name" or "-name" callback hands KeyDown or KeyUp, read from code laid out as the game's
		// IN_ForwardDown (docs/re/savestates.md, "Held keys").
		bool test_button_call( ) {
			// push ebp; mov ebp, esp; mov eax, [ebp+8]; cmp [eax], 1; jg +0x15;
			// mov eax, 0x108deb43; push eax; push 0x109e6ba8; call rel32
			std::uint8_t code[ 48 ]{ 0x55, 0x8b, 0xec, 0x8b, 0x45, 0x08, 0x83, 0x38, 0x01, 0x7f, 0x15,
			                         0xb8, 0x43, 0xeb, 0x8d, 0x10, 0x50, 0x68, 0xa8, 0x6b, 0x9e, 0x10,
			                         0xe8, 0x10, 0x00, 0x00, 0x00, 0x83, 0xc4, 0x08, 0x5d, 0xc3 };
			// the button and the called function come out of the code.
			button_call_t call{ };
			const Address start{ code };
			const bool    found = find_button_call( start, sizeof( code ), call ) &&
			                   call.m_button == Address{ std::uintptr_t{ 0x109e6ba8 } } &&
			                   call.m_function == start.add( 27 + 0x10 );

			// a push not followed by a call, or a call past the scanned bytes, isn't one.
			std::uint8_t  push_only[ 16 ]{ 0x68, 1, 2, 3, 4, 0x90, 0x90, 0x90, 0x90, 0x90, 0x68, 1, 2, 3, 4, 0xe8 };
			button_call_t none{ };

			return found && !find_button_call( Address{ push_only }, sizeof( push_only ), none ) &&
			       !find_button_call( start, 26, none ) && !find_button_call( Address{ }, 48, none );
		}

		// a save name that isn't moved leaves the output alone.
		bool name_kept( const char* name, const char* run_saves ) {
			char out[ 260 ];
			copy_text( out, "untouched" );
			return !redirect_save_name( name, run_saves, out, sizeof( out ) ) && std::strcmp( out, "untouched" ) == 0;
		}

		// only the Vault and Container Ride saves move to the run saves' folder, under exactly their names; the game's
		// own saves, level state files and anything else keep theirs.
		bool test_save_redirect_names( ) {
			const char* run_saves = "C:/data/saves";
			char        out[ SaveRedirect::max_path ];
			const auto  moved = [ & ]( const char* name, const char* expected ) {
                return redirect_save_name( name, run_saves, out, sizeof( out ) ) && std::strcmp( out, expected ) == 0;
			};

			// the run saves move, whatever the case, separators and search path prefix.
			const bool run = moved( "SAVE\\76561198000000000\\p2sr_vault.sav", "C:/data/saves/p2sr_vault.sav" ) &&
			                 moved( "save/76561198000000000/P2SR_VAULT.TGA", "C:/data/saves/P2SR_VAULT.TGA" ) &&
			                 moved( "//DEFAULT_WRITE_PATH/SAVE/76561198000000000/p2sr_containerride.sav",
			                        "C:/data/saves/p2sr_containerride.sav" ) &&
			                 moved( "//MOD\\Save\\p2sr_ContainerRide.sav", "C:/data/saves/p2sr_ContainerRide.sav" ) &&
			                 moved( "SAVE/1/p2sr_vault", "C:/data/saves/p2sr_vault" ) &&
			                 moved( "SAVE/p2sr_vault.sav", "C:/data/saves/p2sr_vault.sav" );

			// every other name and place keeps its own.
			const bool others = name_kept( "SAVE\\76561198000000000\\vault.sav", run_saves ) &&
			                    name_kept( "SAVE\\76561198000000000\\containerridesave.sav", run_saves ) &&
			                    name_kept( "SAVE\\76561198000000000\\p2sr_vault2.sav", run_saves ) &&
			                    name_kept( "SAVE\\76561198000000000\\p2sr_vault_old.sav", run_saves ) &&
			                    name_kept( "SAVE\\76561198000000000\\p2sr_savestate_1.sav", run_saves ) &&
			                    name_kept( "SAVE\\76561198000000000\\quick.sav", run_saves ) &&
			                    name_kept( "SAVE\\76561198000000000\\sp_a1_intro1.HL1", run_saves ) &&
			                    name_kept( "SAVE\\76561198000000000\\*.HL?", run_saves ) &&
			                    name_kept( "maps/p2sr_vault.sav", run_saves ) &&
			                    name_kept( "p2sr_vault.sav", run_saves ) &&
			                    name_kept( "SAVE\\1\\2\\p2sr_vault.sav", run_saves ) &&
			                    name_kept( "SAVE\\steam\\p2sr_vault.sav", run_saves ) &&
			                    name_kept( "SAVE\\\\p2sr_vault.sav", run_saves ) &&
			                    name_kept( "SAVEGAME/p2sr_vault.sav", run_saves ) &&
			                    name_kept( "C:/data/saves/p2sr_vault.sav", run_saves ) &&
			                    name_kept( "//DEFAULT_WRITE_PATH", run_saves ) && name_kept( "", run_saves ) &&
			                    name_kept( nullptr, run_saves );

			// a name that wouldn't fit, or no folder, leaves it alone too.
			char       small[ 16 ];
			const bool fits = !redirect_save_name( "SAVE/1/p2sr_vault.sav", run_saves, small, sizeof( small ) );

			return run && others && fits && !redirect_save_name( "SAVE/1/p2sr_vault.sav", "", out, sizeof( out ) ) &&
			       !redirect_save_name( "SAVE/1/p2sr_vault.sav", nullptr, out, sizeof( out ) );
		}

		// the redirect's slots: known on Windows (docs/re/practice.md), and
		// all of them or none on an OS.
		bool test_save_redirect_slots( ) {
			const game::engine_signatures_t& engine = *game::portal2( ).engine;

			// without the first slot the OS has none of them.
			if( !engine.file_system_open_ex_slot )
				return !engine.file_system_remove_file_slot && !engine.file_system_rename_file_slot &&
				       !engine.file_system_async_write_slot && !engine.base_file_system_size_slot &&
				       !engine.base_file_system_file_exists_slot;

			// the file system's four slots are all different.
			const std::size_t own[]{ engine.file_system_open_ex_slot, engine.file_system_remove_file_slot,
			                         engine.file_system_rename_file_slot, engine.file_system_async_write_slot };
			for( std::size_t first = 0; first < 4; ++first ) {
				for( std::size_t second = first + 1; second < 4; ++second ) {
					if( own[ first ] == own[ second ] )
						return false;
				}
			}

			// and the base file system's are filled in.
			return engine.file_system_base_offset == 4 &&
			       engine.base_file_system_size_slot != engine.base_file_system_file_exists_slot &&
			       engine.base_file_system_size_slot && engine.base_file_system_file_exists_slot &&
			       engine.file_system_module;
		}

		// a chamber asked for while a map runs starts on the second frame in
		// a row at the menu, once, and is dropped when the menu never comes.
		bool test_challenge_start( ) {
			ChallengeStart start;

			// nothing waits, and an empty name isn't taken.
			const bool idle    = start.frame( true ) == challenge_step_t::wait && !start.pending( );
			const bool refused = !start.queue( "" ) && !start.queue( nullptr ) && !start.pending( );

			if( !start.queue( "sp_a1_intro4" ) )
				return false;

			// the map is still there for a frame, then the menu flickers once.
			const bool in_map  = start.frame( false ) == challenge_step_t::wait;
			const bool flicker = start.frame( true ) == challenge_step_t::wait &&
			                     start.frame( false ) == challenge_step_t::wait;
			const bool first   = start.frame( true ) == challenge_step_t::wait;
			const bool started = start.frame( true ) == challenge_step_t::start && !start.pending( ) &&
			                     std::strcmp( start.map( ), "sp_a1_intro4" ) == 0;
			const bool once = start.frame( true ) == challenge_step_t::wait;

			// a newer start replaces the one that waits.
			const bool replaced = start.queue( "sp_a1_intro3" ) && start.queue( "sp_a1_intro5" ) &&
			                      start.frame( true ) == challenge_step_t::wait &&
			                      start.frame( true ) == challenge_step_t::start &&
			                      std::strcmp( start.map( ), "sp_a1_intro5" ) == 0;

			// the menu never comes.
			bool expired = start.queue( "sp_a1_intro4" );
			for( std::uint32_t frame = 1; expired && frame < ChallengeStart::max_wait_frames; ++frame )
				expired = start.frame( false ) == challenge_step_t::wait;

			expired = expired && start.frame( false ) == challenge_step_t::expired && !start.pending( );

			// cleared, nothing starts.
			const bool queued = start.queue( "sp_a1_intro4" );
			start.clear( );
			const bool cleared = queued && start.frame( true ) == challenge_step_t::wait &&
			                     start.frame( true ) == challenge_step_t::wait;

			// a name too long to keep is refused.
			std::string long_name( max_map_name, 'a' );
			const bool  too_long = !start.queue( long_name.c_str( ) );

			return idle && refused && in_map && flicker && first && started && once && replaced && expired && cleared &&
			       too_long;
		}

		template < typename value_t >
		void put( std::uint8_t* base, std::ptrdiff_t offset, value_t value ) {
			std::memcpy( base + offset, &value, sizeof( value ) );
		}

		sdk::typedescription_t data_field( const char* name, sdk::fieldtype_t type, std::int32_t offset,
		                                   const sdk::datamap_t* embedded   = nullptr,
		                                   const void*           operations = nullptr ) {
			sdk::typedescription_t field{ };
			field.fieldType       = type;
			field.fieldName       = name;
			field.fieldOffset     = offset;
			field.pSaveRestoreOps = operations;
			field.td              = embedded;

			return field;
		}

		// a field found by name in a data map or its base maps, only with the type asked for.
		bool test_field_offset( ) {
			using sdk::fieldtype_t;

			// a class with one field and two more in its base.
			const sdk::typedescription_t root_fields[]{
			    data_field( "m_takedamage", fieldtype_t::character_type, 0x23e ),
			    data_field( "m_flGravity", fieldtype_t::float_type, 0x318 ) };
			const sdk::datamap_t         root{ root_fields, 2, "CBaseEntity", nullptr };
			const sdk::typedescription_t own_fields[]{ data_field( "m_iHealth", fieldtype_t::integer_type, 0 ) };
			const sdk::datamap_t         own{ own_fields, 1, "CPortal_Player", &root };

			// both base fields are found; another type, name or no map gives -1.
			const bool found = field_offset( &own, "m_takedamage", fieldtype_t::character_type ) == 0x23e &&
			                   field_offset( &own, "m_flGravity", fieldtype_t::float_type ) == 0x318;
			const bool typed   = field_offset( &own, "m_flGravity", fieldtype_t::character_type ) == -1;
			const bool missing = field_offset( &own, "m_nope", fieldtype_t::float_type ) == -1 &&
			                     field_offset( nullptr, "m_flGravity", fieldtype_t::float_type ) == -1;

			return found && typed && missing;
		}

		// finds a field by name and reads it from the entity.
		bool read_field( entity_field_cache_t& cache, const sdk::datamap_t& own, const void* from, const char* name,
		                 std::int64_t& value ) {
			sdk::fieldtype_t type{ };
			std::ptrdiff_t   offset{ };

			return cache.find( &own, name, type, offset ) && entity_field_value( from, type, offset, value );
		}

		// a server entity's field by name, from a fake data map: int, bool, rounded float and handles, from the class
		// or its base; false for an unknown field, another type and a null entity.
		bool test_entity_field( ) {
			using sdk::fieldtype_t;

			// a data map with a base map, and an entity laid out to match.
			const sdk::typedescription_t root_fields[]{
			    data_field( "m_bDisabled", fieldtype_t::boolean_type, 0x10 ),
			    data_field( "m_vecOrigin", fieldtype_t::vector_type, 0x20 ),
			    data_field( "m_nNextThinkTick", fieldtype_t::tick_type, 0x30 ) };
			const sdk::datamap_t         root{ root_fields, 3, "CBaseEntity", nullptr };
			const sdk::typedescription_t own_fields[]{
			    data_field( "m_nSequence", fieldtype_t::integer_type, 0x40 ),
			    data_field( "m_flPlaybackRate", fieldtype_t::float_type, 0x44 ),
			    data_field( "m_hGroundEntity", fieldtype_t::ehandle_type, 0x48 ),
			    data_field( "m_hSourcePortal", fieldtype_t::ehandle_type, 0x4c ) };
			const sdk::datamap_t own{ own_fields, 4, "CBaseAnimating", &root };
			std::uint8_t         entity[ 0x60 ]{ };
			put( entity, 0x10, std::uint8_t{ 1 } );
			put( entity, 0x30, std::int32_t{ 647 } );
			put( entity, 0x40, std::int32_t{ -7 } );
			put( entity, 0x44, 2.6f );
			put( entity, 0x48, std::uint32_t{ 0x0003012a } );  // serial 3, entity 298
			put( entity, 0x4c, std::uint32_t{ 0xffffffff } );  // none

			// read each supported type by name.
			entity_field_cache_t cache;

			std::int64_t sequence = 0, disabled = 0, rate = 0, again = 0, other = 0;
			const bool   found = read_field( cache, own, entity, "m_nSequence", sequence ) && sequence == -7 &&
			                   read_field( cache, own, entity, "m_bDisabled", disabled ) && disabled == 1 &&
			                   read_field( cache, own, entity, "m_flPlaybackRate", rate ) && rate == 3;

			// a handle gives its entity index, or -1 for none.
			std::int64_t ground = 0, source = 0;
			const bool   handles = read_field( cache, own, entity, "m_hGroundEntity", ground ) && ground == 298 &&
			                     read_field( cache, own, entity, "m_hSourcePortal", source ) && source == -1;

			// a tick from the base map, and a second read from the cache.
			std::int64_t think = 0;
			const bool   tick  = read_field( cache, own, entity, "m_nNextThinkTick", think ) && think == 647;
			const bool   kept  = read_field( cache, own, entity, "m_nSequence", again ) && again == -7;

			// an unknown name (twice), another type, a null entity, map or name.
			const bool refused = !read_field( cache, own, entity, "m_nope", other ) &&
			                     !read_field( cache, own, entity, "m_nope", other ) &&
			                     !read_field( cache, own, entity, "m_vecOrigin", other ) &&
			                     !read_field( cache, own, nullptr, "m_nSequence", other );
			fieldtype_t    type{ };
			std::ptrdiff_t offset{ };
			const bool     empty = !cache.find( nullptr, "m_nSequence", type, offset ) &&
			                   !cache.find( &own, nullptr, type, offset );

			return found && handles && tick && kept && refused && empty;
		}

		// a dotted name goes through embedded structures, their base maps included; the value is read from the entity's
		// start.
		bool test_embedded_field( ) {
			using sdk::fieldtype_t;

			// data maps two structures deep, the middle one reached through a base map.
			const sdk::typedescription_t deep_fields[]{ data_field( "m_nCount", fieldtype_t::integer_type, 0x4 ) };
			const sdk::datamap_t         deep{ deep_fields, 1, "deep", nullptr };
			const sdk::typedescription_t inner_fields[]{
			    data_field( "m_hTractorBeam", fieldtype_t::ehandle_type, 0x18 ),
			    data_field( "m_Deep", fieldtype_t::embedded_type, 0x20, &deep ) };
			const sdk::datamap_t         inner{ inner_fields, 2, "CPortalPlayerLocalData", nullptr };
			const sdk::typedescription_t root_fields[]{
			    data_field( "m_PortalLocal", fieldtype_t::embedded_type, 0x40, &inner ) };
			const sdk::datamap_t         root{ root_fields, 1, "CPortal_Player", nullptr };
			const sdk::typedescription_t own_fields[]{ data_field( "m_iHealth", fieldtype_t::integer_type, 0x8 ) };
			const sdk::datamap_t         own{ own_fields, 1, "own", &root };

			const auto offset = [ & ]( const char* name, fieldtype_t type ) {
				return field_offset( &own, name, type );
			};

			// nested names resolve; a wrong type, part or separator doesn't.
			const bool found = offset( "m_PortalLocal.m_hTractorBeam", fieldtype_t::ehandle_type ) == 0x58 &&
			                   offset( "m_PortalLocal.m_Deep.m_nCount", fieldtype_t::integer_type ) == 0x64;
			const bool refused = offset( "m_PortalLocal.m_hTractorBeam", fieldtype_t::float_type ) == -1 &&
			                     offset( "m_PortalLocal.m_nope", fieldtype_t::ehandle_type ) == -1 &&
			                     offset( "m_nope.m_hTractorBeam", fieldtype_t::ehandle_type ) == -1 &&
			                     offset( "m_iHealth.m_nCount", fieldtype_t::integer_type ) == -1 &&
			                     offset( "m_PortalLocal.", fieldtype_t::ehandle_type ) == -1 &&
			                     offset( "m_Portal.m_hTractorBeam", fieldtype_t::ehandle_type ) == -1;

			// an entity with a handle where the embedded field lands.
			std::uint8_t entity[ 0x80 ]{ };
			put( entity, 0x58, std::uint32_t{ 0x0003012a } );
			entity_field_cache_t cache;
			fieldtype_t          type{ };
			std::ptrdiff_t       at{ };
			std::int64_t         beam = 0;

			// the offsets add up, bad paths are refused and the value reads from the entity.
			return found && refused && cache.find( &own, "m_PortalLocal.m_hTractorBeam", type, at ) &&
			       entity_field_value( entity, type, at, beam ) && beam == 298;
		}

		// a sweep meets only the entities listed, or everything but one.
		bool test_sweep_filter( ) {
			// a list of two, an empty list, everything but one, and a list with no entities given.
			const std::int32_t only[]{ 2, 298 };
			const SweepFilter  listed{ only, 2, 298 };
			const SweepFilter  none{ only, 0, -1 };
			const SweepFilter  all{ nullptr, 0, 2 };
			const SweepFilter  entities{ nullptr, 1, 2 };

			// each hits what it should and asks for the matching kind of trace.
			return listed.hits( 2 ) && listed.hits( 298 ) && !listed.hits( 0 ) && !listed.hits( 3 ) &&
			       listed.GetTraceType( ) == sdk::TraceType_t::TRACE_ENTITIES_ONLY && !none.hits( 2 ) &&
			       !none.hits( 0 ) && none.GetTraceType( ) == sdk::TraceType_t::TRACE_ENTITIES_ONLY && all.hits( 0 ) &&
			       all.hits( 298 ) && !all.hits( 2 ) && all.GetTraceType( ) == sdk::TraceType_t::TRACE_EVERYTHING &&
			       entities.hits( 298 ) && !entities.hits( 2 ) &&
			       entities.GetTraceType( ) == sdk::TraceType_t::TRACE_ENTITIES_ONLY;
		}

		// the ray is the box's centre and half size, and leads back to the place it was asked for.
		bool test_sweep_ray( ) {
			// a swept player box, and a point that doesn't move.
			const sdk::Ray_t box   = sweep_ray( { 10, 20, 30 }, { 14, 20, 30 }, { -16, -16, 0 }, { 16, 16, 72 } );
			const sdk::Ray_t still = sweep_ray( { 10, 20, 30 }, { 10, 20, 30 }, { }, { } );

			// the box starts at its centre with half extents; only the point is a ray.
			return box.m_Start.m_x == 10 && box.m_Start.m_y == 20 && box.m_Start.m_z == 66 &&
			       box.m_StartOffset.m_z == -36 && box.m_Delta.m_x == 4 && box.m_Delta.m_z == 0 &&
			       box.m_Extents.m_x == 16 && box.m_Extents.m_y == 16 && box.m_Extents.m_z == 36 && box.m_IsSwept &&
			       !box.m_IsRay && !still.m_IsSwept && still.m_IsRay;
		}

		bool near_value( float a, float b ) {
			return std::fabs( a - b ) < 0.01f;
		}

		// the trigger's names, its box and the embedded output before the base map's two.
		bool trigger_was_read( const map_entities_t& entities ) {
			const map_entity_t& read = entities.m_entities[ 0 ];

			// its names, and a box of the right size, turn and centre.
			if( std::strcmp( read.m_class_name, "trigger_once" ) != 0 ||
			    std::strcmp( read.m_target_name, "door_trigger" ) != 0 || !read.m_bounds ||
			    !near_value( read.m_size.m_x, 20.0f ) || !near_value( read.m_size.m_y, 40.0f ) ||
			    !near_value( read.m_size.m_z, 40.0f ) || !near_value( read.m_yaw, 90.0f ) ||
			    !near_value( read.m_center.m_x, 100.0f ) || !near_value( read.m_center.m_y, 10.0f ) ||
			    !near_value( read.m_center.m_z, 20.0f ) )
				return false;

			// the three outputs, in the order the maps give them.
			return read.m_first_output == 0 && read.m_output_count == 3 &&
			       std::strcmp( entities.m_outputs[ 0 ].m_target, "lift" ) == 0 &&
			       std::strcmp( entities.m_outputs[ 1 ].m_target, "door_0" ) == 0 &&
			       std::strcmp( entities.m_outputs[ 1 ].m_input, "Open" ) == 0 &&
			       std::strcmp( entities.m_outputs[ 2 ].m_input, "Trigger" ) == 0;
		}

		// an entity's names, box and outputs, read through its data maps as the server lays them out.
		bool test_map_entities( ) {
			using sdk::fieldtype_t;
			const int                        ops{ };  // the output fields' save/restore ops
			const game::engine_signatures_t& names = game::portal2_engine_signatures( );

			// the actions: door_0.Open then relay.Trigger; an embedded output's lift.Enable.
			sdk::CEventAction relay{ "relay", "Trigger", nullptr, 0.0f, 0, 0, nullptr };
			sdk::CEventAction door{ "door_0", "Open", nullptr, 0.0f, 0, 0, &relay };
			sdk::CEventAction lift{ "lift", "Enable", nullptr, 0.0f, 0, 0, nullptr };

			// the maps: CBaseEntity's with m_OnUser1; an embedded struct's with
			// an output; the entity's own, embedding that struct, based on the first.
			const sdk::typedescription_t root_fields[]{
			    data_field( "m_iName", fieldtype_t::void_type, 0 ),
			    data_field( known_output, fieldtype_t::void_type, 0x800, nullptr, &ops ) };
			const sdk::datamap_t         root{ root_fields, 2, "CBaseEntity", nullptr };
			const sdk::typedescription_t inner_fields[]{
			    data_field( nullptr, fieldtype_t::void_type, 0x20, nullptr, &ops ) };
			const sdk::datamap_t         inner{ inner_fields, 1, "inner", nullptr };
			const sdk::typedescription_t own_fields[]{
			    data_field( nullptr, fieldtype_t::float_type, 0 ),
			    data_field( nullptr, fieldtype_t::embedded_type, 0x900, &inner ) };
			const sdk::datamap_t own{ own_fields, 2, "CTriggerOnce", &root };

			// a trigger 20 x 40 x 40 at 100 0 0, its box off its origin and turned a quarter.
			alignas( 4 ) std::uint8_t entity[ 0x1000 ]{ };
			auto*                     trigger = reinterpret_cast< sdk::CBaseEntity* >( entity );
			put( entity, names.entity_class_name, "trigger_once" );
			put( entity, names.entity_target_name, "door_trigger" );
			put( entity, names.entity_abs_origin, vector_t{ 100.0f, 0.0f, 0.0f } );
			put( entity, names.entity_abs_angles, vector_t{ 0.0f, 90.0f, 0.0f } );
			put( entity, names.entity_collision_mins, vector_t{ 0.0f, -20.0f, 0.0f } );
			put( entity, names.entity_collision_maxs, vector_t{ 20.0f, 20.0f, 40.0f } );
			reinterpret_cast< sdk::CBaseEntityOutput* >( entity + 0x800 )->m_ActionList        = &door;
			reinterpret_cast< sdk::CBaseEntityOutput* >( entity + 0x900 + 0x20 )->m_ActionList = &lift;

			// read it as the game would.
			const void*    outputs = output_operations( &own );
			map_entities_t entities;
			read_map_entity( trigger, &own, outputs, entities );

			// one entity, with its names, turned box and three outputs.
			const bool read = outputs == &ops && entities.m_entities.size( ) == 1 && trigger_was_read( entities );

			// flat, without outputs: nothing to draw or follow, so not kept.
			put( entity, names.entity_collision_maxs, vector_t{ 20.0f, 20.0f, 0.0f } );
			read_map_entity( trigger, &own, nullptr, entities );

			return read && entities.m_entities.size( ) == 1;
		}

		// dialogue_mute: the mixer signatures match the functions
		// they name in each OS's build (docs/re/dialogue_mute.md), and their
		// detours move whole, position-free instructions.
		bool test_mixgroup_mute_signatures( ) {
			const game::engine_signatures_t& engine = game::portal2_engine_signatures( );
			const auto matches = []( const char* signature, const std::uint8_t* bytes, std::size_t size ) {
				return signature && pattern::find( Address( bytes ), size, pattern::parse( signature ) )
				                            .as< const std::uint8_t* >( ) == bytes;
			};

			// engine.dll: MIX_PaintChannels' list paint 0x100313c0, the duck
			// update 0x100333c0 and S_GetMixGroupIndex 0x10033be0.
			static constexpr std::uint8_t windows_mix[]{ 0x55, 0x8b, 0xec, 0x83, 0xec, 0x10, 0xb8, 0x44, 0xac, 0x00,
			                                             0x00, 0x99, 0xf7, 0x7d, 0x1c, 0x8b, 0x4d, 0x0c, 0x2b, 0x0d,
			                                             0xe8, 0xf1, 0x44, 0x10, 0x56, 0x8b, 0x75, 0x10, 0x1b, 0x35,
			                                             0xec, 0xf1, 0x44, 0x10, 0x99, 0x52, 0x50, 0x56, 0x51, 0xe8 };
			static constexpr std::uint8_t windows_duck[]{ 0x55, 0x8b, 0xec, 0xa1, 0x4c, 0xd8, 0x4c, 0x10, 0x81, 0xec,
			                                              0x98, 0x01, 0x00, 0x00, 0x83, 0x78, 0x30, 0x00, 0x0f, 0x85 };
			static constexpr std::uint8_t windows_index[]{ 0x55, 0x8b, 0xec, 0x56, 0x8b, 0x75, 0x08, 0x56,
			                                               0xe8, 0x13, 0xee, 0xff, 0xff, 0x83, 0xc4, 0x04,
			                                               0x83, 0xf8, 0x7f, 0x76, 0x12, 0x56, 0x68 };

			// engine.so: 0x2fd100, 0x300a20 and 0x301ba0.
			static constexpr std::uint8_t linux_mix[]{
			    0x55, 0x89, 0xe5, 0x57, 0x56, 0x53, 0x83, 0xec, 0x2c, 0xa1, 0xb8, 0x91, 0xc7, 0x00, 0xf3, 0x0f,
			    0x7e, 0x45, 0x0c, 0x89, 0x45, 0xcc, 0x85, 0xc0, 0x0f, 0x85, 0x9a, 0x03, 0x00, 0x00, 0xf3, 0x0f,
			    0x7e, 0x0d, 0x10, 0x0a, 0x9f, 0x00, 0xb8, 0x44, 0xac, 0x00, 0x00, 0x99, 0xf7, 0x7d, 0x1c };
			static constexpr std::uint8_t linux_duck[]{ 0xa1, 0xbc, 0x84, 0xa3, 0x00, 0x8b, 0x40, 0x30, 0x85,
			                                            0xc0, 0x0f, 0x85, 0x56, 0x03, 0x00, 0x00, 0x55, 0x57,
			                                            0x56, 0x53, 0x81, 0xec, 0xb8, 0x01, 0x00, 0x00 };
			static constexpr std::uint8_t linux_index[]{ 0x53, 0x83, 0xec, 0x14, 0x8b, 0x5c, 0x24, 0x1c, 0x53,
			                                             0xe8, 0x82, 0xff, 0xff, 0xff, 0x83, 0xc4, 0x10, 0x83,
			                                             0xf8, 0x7f, 0x77, 0x05, 0x83, 0xc4, 0x08, 0x5b, 0xc3 };

			// every signature finds its own build's bytes, with its prologue length and the call the xref points at.
			const bool on_windows = matches( engine.sound_mix_channels, windows_mix, sizeof( windows_mix ) ) &&
			                        engine.sound_mix_channels_prologue == 6 &&
			                        matches( engine.sound_duck_update, windows_duck, sizeof( windows_duck ) ) &&
			                        engine.sound_duck_update_prologue == 8 &&
			                        matches( engine.sound_mixgroup_index, windows_index, sizeof( windows_index ) ) &&
			                        windows_index[ engine.xref_sound_mixgroup_index_find ] == 0xe8;
			const bool on_linux = matches( engine.sound_mix_channels, linux_mix, sizeof( linux_mix ) ) &&
			                      engine.sound_mix_channels_prologue == 9 &&
			                      matches( engine.sound_duck_update, linux_duck, sizeof( linux_duck ) ) &&
			                      engine.sound_duck_update_prologue == 8 &&
			                      matches( engine.sound_mixgroup_index, linux_index, sizeof( linux_index ) ) &&
			                      linux_index[ engine.xref_sound_mixgroup_index_find ] == 0xe8;

			// the channel layout is the same on both: 24 volumes at 0x18, 8
			// mix group ids at 0xbc, the summed volume at 0xe0.
			return on_windows != on_linux && engine.channel_volumes == 0x18 &&
			       engine.channel_volume_count == SilencedChannels::max_values && engine.channel_mixgroups == 0xbc &&
			       engine.channel_mixgroup_count == 8 && engine.channel_duck_volume == 0xe0;
		}

		// the set of mix group ids: only 0 to 127, and empty again when cleared.
		bool test_mixgroup_set( ) {
			MixgroupSet set;

			// a new set is empty, and ids outside 0 to 127 stay out.
			if( !set.empty( ) )
				return false;

			set.add( -1 );
			set.add( 128 );

			if( !set.empty( ) )
				return false;

			// ids at the ends and across the 32-bit words.
			set.add( 0 );
			set.add( 31 );
			set.add( 32 );
			set.add( 127 );

			// only those are in it.
			if( set.empty( ) || !set.contains( 0 ) || !set.contains( 31 ) || !set.contains( 32 ) ||
			    !set.contains( 127 ) || set.contains( 1 ) || set.contains( 33 ) || set.contains( -1 ) ||
			    set.contains( 128 ) )
				return false;

			// cleared, it is empty again.
			set.clear( );
			return set.empty( ) && !set.contains( 0 );
		}

		// the alias's value, for expand_aliases.
		const char* alias_value( void* context, std::string_view name ) {
			return static_cast< const Aliases* >( context )->value( name );
		}

		// joins the commands expand_aliases hands over with a bar.
		void join_command( void* context, std::string_view part ) {
			auto& text = *static_cast< std::string* >( context );
			text += ( text.empty( ) ? "" : "|" ) + std::string{ part };
		}

		// the commands a line runs, through its aliases.
		std::string expanded_commands( Aliases& aliases, std::string_view command ) {
			std::string text;
			expand_aliases( command, &alias_value, &aliases, &join_command, &text );

			return text;
		}

		// the game's alias list, and a bind's commands through the aliases they run.
		bool test_aliases( ) {
			// a list of four aliases, one of them running itself and one with a quoted semicolon.
			char        both_text[]  = "+jump; +use\n";
			char        loop_text[]  = "loop; +duck\n";
			char        quote_text[] = "say \"a;b\"; outer\n";
			char        outer_text[] = "+both\n";
			cmdalias_t  both{ nullptr, "+both", both_text };
			cmdalias_t  loop{ &both, "loop", loop_text };
			cmdalias_t  quote{ &loop, "Quote", quote_text };
			cmdalias_t  outer{ &quote, "outer", outer_text };
			cmdalias_t* head{ &outer };

			// nothing is found before the list is attached; then names are found in any case.
			Aliases    aliases;
			const bool none = !aliases.value( "outer" );
			aliases.attach( &head );
			const bool found = aliases.value( "OUTER" ) == outer_text && aliases.value( "+both" ) == both_text &&
			                   !aliases.value( "-both" ) && !aliases.value( "" ) &&
			                   !aliases.value( "a_name_far_longer_than_any_alias_name" );

			// a command expands through its aliases, and one that runs itself stops at the depth limit.
			const std::string looped   = expanded_commands( aliases, "loop" );
			const bool        expanded = expanded_commands( aliases, "+both 57" ) == "+jump|+use" &&
			                      expanded_commands( aliases, "quote" ) == "say \"a;b\"|+jump|+use" &&
			                      expanded_commands( aliases, " +forward " ) == "+forward" &&
			                      looped.size( ) == std::string{ "|+duck" }.size( ) * max_alias_depth +
			                                            std::string{ "loop" }.size( ) &&
			                      looped.rfind( "loop|+duck", 0 ) == 0;

			// removed, the list is no longer read.
			aliases.remove( );

			return none && found && expanded && !aliases.value( "outer" );
		}

		// one of a channel's volumes.
		float channel_volume( const std::uint8_t* channel, const channel_layout_t& layout, std::size_t which ) {
			float value;
			std::memcpy( &value, channel + layout.m_volumes + which * sizeof( float ), sizeof( value ) );

			return value;
		}

		// four channels in two group slots each, the second one its own index; the first volume tells them apart.
		void fill_channels( std::uint8_t* channels, const channel_layout_t& layout, const int* sounds,
		                    std::size_t count ) {
			for( std::size_t index = 0; index < count; ++index ) {
				std::uint8_t* const channel = channels + index * layout.m_size;
				const void*         sfx     = &sounds[ index ];
				const std::int32_t  groups[]{ -1, static_cast< std::int32_t >( index ) };
				const float         volumes[]{ 1.0f + index, 2.0f, 3.0f };

				std::memcpy( channel + layout.m_sfx, &sfx, sizeof( sfx ) );
				std::memcpy( channel + layout.m_mixgroups, groups, sizeof( groups ) );
				std::memcpy( channel + layout.m_volumes, volumes, sizeof( volumes ) );
			}
		}

		constexpr std::size_t channel_size{ 0x40 };
		constexpr std::size_t channel_count{ 4 };

		// four small channels: three volumes, two mix group ids.
		channel_layout_t small_channel_layout( ) {
			channel_layout_t layout{ };
			layout.m_size           = channel_size;
			layout.m_sfx            = 0x0;
			layout.m_volumes        = 0x10;
			layout.m_volume_count   = 3;
			layout.m_mixgroups      = 0x20;
			layout.m_mixgroup_count = 2;
			layout.m_duck_volume    = 0x30;

			return layout;
		}

		// a muted group's channels are zeroed for one call and then restored; others, free and out of range ones are
		// left alone.
		bool test_silenced_channels( ) {
			const channel_layout_t layout = small_channel_layout( );

			alignas( 8 ) std::uint8_t channels[ channel_size * channel_count ]{ };
			int                       sounds[ channel_count ]{ };
			fill_channels( channels, layout, sounds, channel_count );

			std::uint8_t* const first  = channels;
			std::uint8_t* const second = channels + channel_size;
			std::uint8_t* const third  = channels + 2 * channel_size;
			std::uint8_t* const fourth = channels + 3 * channel_size;

			// channel 3 is free (no sound) though in a muted group.
			const void* none = nullptr;
			std::memcpy( fourth + layout.m_sfx, &none, sizeof( none ) );

			// groups 1 and 3 are muted: only channel 1 of the first three is in one.
			MixgroupSet muted;
			muted.add( 1 );
			muted.add( 3 );

			if( !channel_in_groups( second, layout, muted ) || channel_in_groups( first, layout, muted ) ||
			    channel_in_groups( third, layout, muted ) )
				return false;

			// silence a list with an empty and an out of range entry in it: only channel 1 counts.
			const std::int16_t   indices[]{ 0, 1, 2, 3, -1, 9 };
			const channel_list_t list{ channels, channel_count, indices, 6 };
			SilencedChannels     silenced;

			if( silenced.silence( list, layout, muted, layout.m_volumes, layout.m_volume_count ) != 1 )
				return false;

			// all its volumes are zero, the others keep theirs.
			if( channel_volume( second, layout, 0 ) != 0.0f || channel_volume( second, layout, 1 ) != 0.0f ||
			    channel_volume( second, layout, 2 ) != 0.0f || channel_volume( first, layout, 0 ) != 1.0f ||
			    channel_volume( third, layout, 0 ) != 3.0f )
				return false;

			// restoring brings them back.
			silenced.restore( layout );

			if( channel_volume( second, layout, 0 ) != 2.0f || channel_volume( second, layout, 1 ) != 2.0f ||
			    channel_volume( second, layout, 2 ) != 3.0f )
				return false;

			// the engine frees channel 1 during the call: its zeroes stay.
			if( silenced.silence( list, layout, muted, layout.m_volumes, layout.m_volume_count ) != 1 )
				return false;

			std::memcpy( second + layout.m_sfx, &none, sizeof( none ) );
			silenced.restore( layout );

			if( channel_volume( second, layout, 0 ) != 0.0f )
				return false;

			// nothing muted, or no list: nothing silenced.
			const channel_list_t unlisted{ channels, channel_count, nullptr, 6 };

			return silenced.silence( list, layout, MixgroupSet{ }, layout.m_volumes, layout.m_volume_count ) == 0 &&
			       silenced.silence( unlisted, layout, muted, layout.m_volumes, layout.m_volume_count ) == 0;
		}

		constexpr test_t tests[]{
		    { "interface_abi", test_interface_abi_contract },
		    { "save_redirect_names", test_save_redirect_names },
		    { "save_redirect_slots", test_save_redirect_slots },
		    { "functor_abi", test_functor_abi },
		    { "bridge_slots", test_bridge_slots },
		    { "bridge_signatures", test_bridge_signatures },
		    { "ticks_from_seconds", test_ticks_from_seconds },
		    { "ticks_from_centiseconds", test_ticks_from_centiseconds },
		    { "cm_end_flags", test_cm_end_flags },
		    { "client_buttons", test_client_buttons },
		    { "recv_prop_offset", test_recv_prop_offset },
		    { "find_client_class", test_find_client_class },
		    { "coop_text", test_coop_text },
		    { "coop_partner_host", test_coop_partner_host },
		    { "coop_partner_reads", test_coop_partner_reads },
		    { "coop_partner_guest", test_coop_partner_guest },
		    { "coop_connection", test_coop_connection },
		    { "coop_loading_videos", test_coop_loading_videos },
		    { "coop_level_tracker", test_coop_level_tracker },
		    { "map_names", test_map_names },
		    { "variant_text", test_variant_text },
		    { "cm_timer", test_cm_timer },
		    { "cm_timer_reset", test_cm_timer_reset },
		    { "cm_timer_finish_ticks", test_cm_timer_finish_ticks },
		    { "level_tracker", test_level_tracker },
		    { "challenge_start", test_challenge_start },
		    { "detour", test_detour },
		    { "player_info_and_demos", test_player_info_and_demos },
		    { "steam_id_conversion", test_steam_id_conversion },
		    { "steam_id_fallback", test_steam_id_fallback },
		    { "mod_console", test_mod_console },
		    { "command_wrap_missing", test_command_wrap_missing },
		    { "game_config", test_game_config },
		    { "world_view", test_world_view },
		    { "world_depth", test_world_depth },
		    { "overlay_shapes", test_overlay_shapes },
		    { "screen_lines", test_screen_lines },
		    { "world_draw", test_world_draw },
		    { "world_draw_split", test_world_draw_split },
		    { "world_draw_slots", test_world_draw_slots },
		    { "world_draw_cover_spans", test_cover_spans },
		    { "world_draw shapes", test_world_draw_shapes },
		    { "map_entities", test_map_entities },
		    { "field_offset", test_field_offset },
		    { "entity_field", test_entity_field },
		    { "embedded_field", test_embedded_field },
		    { "sweep_filter", test_sweep_filter },
		    { "sweep_ray", test_sweep_ray },
		    { "crouch_fly_tracker", test_crouch_fly_tracker },
		    { "run_start_hold", test_run_start_hold },
		    { "batch_buttons", test_batch_buttons },
		    { "replace_commands", test_replace_commands },
		    { "video_mode_from_config", test_video_mode_from_config },
		    { "held_buttons", test_held_buttons },
		    { "held_input_merge", test_held_input_merge },
		    { "button_call", test_button_call },
		    { "arena_big_blocks", test_arena_big_blocks },
		    { "confirmed_ticks", test_confirmed_ticks },
		    { "nothing_reliable_waits", test_nothing_reliable_waits },
		    { "string_table_copy", test_string_table_copy },
		    { "mixgroup_mute_signatures", test_mixgroup_mute_signatures },
		    { "mixgroup_set", test_mixgroup_set },
		    { "silenced_channels", test_silenced_channels },
		    { "aliases", test_aliases },
		};
	}

	test_table_t engine_tests( ) noexcept {
		return make_table( tests );
	}
}
