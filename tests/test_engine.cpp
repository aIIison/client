#include "tests.h"
#include <memory>
#include <cmath>
#include <vector>
#include <string>
#include <initializer_list>
#include <algorithm>

#include "abi.h"
#include "bridge_logic.h"
#include "console_commands.h"
#include "coop_logic.h"
#include "ticks.h"
#include "detour.h"
#include "engine_signatures.h"
#include "functor.h"
#include "held_buttons.h"
#include "mod_console.h"
#include "save_redirect.h"
#include "text.h"
#include "world_draw.h"
#include "world_view.h"
#include "game_profile.h"
#include "interfaces.h"
#include "os.h"
#include "pattern.h"
#include "tier1.h"
#include "vmt.h"

#include <cstdint>
#include <cstring>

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
			static_assert( sdk::ICvar::register_command_slot == 9 );
			static_assert( sdk::ICvar::unregister_command_slot == 10 );
			static_assert( sdk::ICvar::find_command_slot == 13 );
			static_assert( sizeof( utl_list_node_t< int > ) == 8 );

			const auto& portal2 = game::portal2( );
			if( !portal2.name || !portal2.name[ 0 ] || !portal2.engine || !portal2.platform || !portal2.fixes || !portal2.frontend )
				return false;

			const game::engine_signatures_t& engine = *portal2.engine;
			const char* const                names[]{ engine.engine_module, engine.input_system_module, engine.client_module,
			                                          engine.material_system_module, engine.surface_module, engine.vgui_module,
			                                          engine.shader_api_module, engine.dxvk_d3d9_module, engine.vulkan_module,
			                                          engine.vstdlib_module, engine.tier0_module, engine.con_color_msg_export };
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
				probe_t( int* runs, int* destroyed ) noexcept
				    : m_runs{ runs }, m_destroyed{ destroyed } {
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

			int   runs = 0, destroyed = 0;
			auto* probe = new probe_t( &runs, &destroyed );
			if( call_virtual< int >( probe, 0 ) != 2 )
				return false;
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
			static_assert( sdk::IClientEntityList::networkable_get_client_class_slot == 2 );
			static_assert( sdk::IVEngineServer::client_command_slot == 39 );
			static_assert( sdk::IVEngineServer::get_client_convar_value_slot == 55 );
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
			static_assert( offsetof( sdk::variant_t, m_type ) == 16 );
			static_assert( offsetof( sdk::server_globals_t, m_interval_per_tick ) == 0x1c );
			return true;
		}

		// a signature parses, and every byte the code reads at an offset
		// into it lies inside it: an operand is 4 bytes, and a detour moves
		// only bytes the signature covers. those may hold wildcards: an
		// absolute address the loader relocated is copied as it is.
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

		// the shape of every bridge signature: a null one is unavailable on
		// this OS, and a filled one must be usable.
		bool test_bridge_signatures( ) {
			const game::engine_signatures_t& engine = *game::portal2( ).engine;
			if( !signature_holds( engine.client_state_disconnect, engine.xref_client_state_disconnect_demo_recorder, 0 ) ||
			    !signature_holds( engine.client_hud_update, engine.xref_client_hud_update_globals, 0 ) ||
			    !signature_holds( engine.cm_end_touch, engine.xref_cm_end_touch_sad_horn, 0 ) ||
			    !signature_holds( engine.update_seconds_taken, engine.xref_update_seconds_taken_seconds, 0 ) ||
			    !signature_holds( engine.accept_input, 0, engine.accept_input_prologue ) ||
			    !signature_holds( engine.portal_placement, 0, engine.portal_placement_prologue ) ||
			    !signature_holds( engine.player_process_usercmds, 0, engine.player_process_usercmds_prologue ) )
				return false;

			// the recorder's load right before the operand: `mov ecx, [imm32]`
			// (8B 0D, MSVC) or `mov eax, [imm32]` (A1, GCC).
			if( engine.client_state_disconnect ) {
				const pattern::bytes_t bytes   = pattern::parse( engine.client_state_disconnect );
				const auto             operand = static_cast< std::size_t >( engine.xref_client_state_disconnect_demo_recorder );
				const bool             mov_ecx = operand >= 2 && !bytes[ operand - 2 ].m_wildcard && bytes[ operand - 2 ].m_value == 0x8b && bytes[ operand - 1 ].m_value == 0x0d;
				const bool             mov_eax = operand >= 1 && !bytes[ operand - 1 ].m_wildcard && bytes[ operand - 1 ].m_value == 0xa1;
				if( !mov_ecx && !mov_eax )
					return false;
				const std::size_t slots[]{ engine.demo_recorder_get_recording_tick_slot, engine.demo_recorder_start_recording_slot,
				                           engine.demo_recorder_is_recording_slot, engine.demo_recorder_stop_recording_slot };
				for( std::size_t first = 0; first < 4; ++first ) {
					for( std::size_t second = first + 1; second < 4; ++second ) {
						if( slots[ first ] == slots[ second ] )
							return false;
					}
				}
			}

			// a detour moves whole bytes the signature fixes, and enough for a jump.
			const std::size_t prologues[]{ engine.accept_input ? engine.accept_input_prologue : Detour::min_prologue,
			                               engine.portal_placement ? engine.portal_placement_prologue : Detour::min_prologue,
			                               engine.player_process_usercmds ? engine.player_process_usercmds_prologue : Detour::min_prologue };
			for( const std::size_t prologue : prologues ) {
				if( prologue < Detour::min_prologue || prologue > Detour::max_prologue )
					return false;
			}

			// the entity offsets go with the server signatures.
			if( engine.accept_input ) {
				const std::ptrdiff_t offsets[]{ engine.entity_class_name, engine.entity_flags, engine.entity_target_name, engine.entity_abs_velocity,
				                                engine.entity_abs_origin, engine.player_life_state, engine.player_last_command, engine.player_portals_placed,
				                                engine.portal_is_secondary, engine.portal_placed_position };
				for( const std::ptrdiff_t offset : offsets ) {
					if( offset <= 0 )
						return false;
				}
			}

			return !engine.accept_input || ( engine.server_module && engine.server_module[ 0 ] );
		}

		bool test_ticks_from_seconds( ) {
			constexpr float interval = 1.0f / 60.0f;

			// the game adds one interval per tick to a float. over a minute
			// the sum still rounds back to the tick; longer runs drift (ten
			// minutes lose about six ticks), and the event then reports the
			// game's own count, which is what it submits.
			float seconds = 0.0f;
			for( int tick = 0; tick < 60 * 60; ++tick )
				seconds += interval;
			return ticks_from_seconds( seconds, interval ) == 60 * 60 && ticks_from_seconds( 0.0f, interval ) == 0 &&
			       ticks_from_seconds( interval * 0.4f, interval ) == 0 && ticks_from_seconds( interval * 0.6f, interval ) == 1 &&
			       ticks_from_seconds( 1.0f, 0.0f ) == 0 && ticks_from_seconds( -1.0f, interval ) == 0;
		}

		// a ScoreboardTempUpdate time back to ticks: the server truncates the
		// seconds * 100, and the float sum of the intervals may sit just under
		// a whole cent, one cent short.
		bool test_ticks_from_centiseconds( ) {
			constexpr float interval = 1.0f / 60.0f;
			for( std::int32_t ticks = 0; ticks <= 1000000; ++ticks ) {
				const auto centiseconds = static_cast< std::int32_t >( static_cast< std::int64_t >( ticks ) * 100 / 60 );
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

		// networked fields from synthetic receive tables: own fields first,
		// nested offsets add up, a path walks into an embedded table.
		bool test_recv_prop_offset( ) {
			sdk::recv_prop_t stats_props[ 2 ]{ };
			stats_props[ 0 ].m_name   = "iNumPortalsPlaced";
			stats_props[ 0 ].m_offset = 4;
			stats_props[ 1 ].m_name   = "fNumSecondsTaken";
			stats_props[ 1 ].m_offset = 0xc;
			sdk::recv_table_t stats{ stats_props, 2, nullptr, "DT_PortalPlayerStatistics", false, false };

			sdk::recv_prop_t base_props[ 2 ]{ };
			base_props[ 0 ].m_name   = "m_iTeamNum";
			base_props[ 0 ].m_offset = 0xf0;
			base_props[ 1 ].m_name   = "m_nSkin";
			base_props[ 1 ].m_offset = 0x200;
			sdk::recv_table_t base{ base_props, 2, nullptr, "DT_BaseEntity", false, false };

			sdk::recv_prop_t player_props[ 3 ]{ };
			player_props[ 0 ].m_name       = "baseclass";
			player_props[ 0 ].m_data_table = &base;
			player_props[ 1 ].m_name       = "m_StatsThisLevel";
			player_props[ 1 ].m_data_table = &stats;
			player_props[ 1 ].m_offset     = 0x23c8;
			player_props[ 2 ].m_name       = "m_nSkin";
			player_props[ 2 ].m_offset     = 0x300;
			sdk::recv_table_t player{ player_props, 3, nullptr, "DT_Portal_Player", false, false };

			return recv_prop_offset( &player, "m_StatsThisLevel.fNumSecondsTaken" ) == 0x23c8 + 0xc &&
			       recv_prop_offset( &player, "m_StatsThisLevel.iNumPortalsPlaced" ) == 0x23c8 + 4 && recv_prop_offset( &player, "m_iTeamNum" ) == 0xf0 &&
			       recv_prop_offset( &player, "m_nSkin" ) == 0x300 && recv_prop_offset( &player, "m_StatsThisLevel" ) == 0x23c8 &&
			       recv_prop_offset( &player, "m_StatsThisLevel.m_iTeamNum" ) == -1 && recv_prop_offset( &player, "m_nSkin.x" ) == -1 &&
			       recv_prop_offset( &player, "m_iTeam" ) == -1 && recv_prop_offset( &player, ".m_nSkin" ) == -1 && recv_prop_offset( &player, "" ) == -1 &&
			       recv_prop_offset( nullptr, "m_nSkin" ) == -1;
		}

		bool test_find_client_class( ) {
			sdk::client_class_t portal{ nullptr, nullptr, "CProp_Portal", nullptr, nullptr, 2 };
			sdk::client_class_t animating{ nullptr, nullptr, "CBaseAnimating", nullptr, &portal, 1 };
			sdk::client_class_t player{ nullptr, nullptr, "CPortal_Player", nullptr, &animating, 0 };
			return find_client_class( &player, "CProp_Portal" ) == &portal && find_client_class( &player, "CPortal_Player" ) == &player &&
			       !find_client_class( &player, "CProp_Portal2" ) && !find_client_class( nullptr, "CProp_Portal" ) && !find_client_class( &player, nullptr );
		}

		// the setting's value and the host's sync lines.
		bool test_coop_text( ) {
			std::int32_t protocol{ };
			if( !parse_coop_protocol( "1", protocol ) || protocol != 1 || !parse_coop_protocol( "12", protocol ) || protocol != 12 )
				return false;
			for( const char* bad : { "", "0", "01", "-1", "1a", " 1", "99999999999" } ) {
				if( parse_coop_protocol( bad, protocol ) )
					return false;
			}
			if( parse_coop_protocol( nullptr, protocol ) )
				return false;

			if( !coop_line_safe( "start 120 sp_a1_intro1" ) )
				return false;
			for( const char* bad : { "", "a;quit", "a\"b", "a\nb", "a\tb" } ) {
				if( coop_line_safe( bad ) )
					return false;
			}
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
			coop.frame( coop_role_t::none, false, false, 0.0f );
			if( coop.partner( ) != coop_partner_t::none )
				return false;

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
			if( !coop.host_setting( "1" ) || coop.partner( ) != coop_partner_t::p2sr || coop.protocol( ) != 1 || coop.host_setting( "1" ) )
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
			return coop.partner( ) == coop_partner_t::splitscreen && !coop.host_setting( "1" ) && !coop.guest_hello( 1 ) && coop.protocol( ) == 0;
		}

		// the guest counts only the time it plays, and the hello wins.
		bool test_coop_partner_guest( ) {
			CoopPartnerTracker coop;
			coop.frame( coop_role_t::guest, false, false, 0.0f );
			if( coop.partner( ) != coop_partner_t::unknown || coop.host_setting( "1" ) )
				return false;
			coop.frame( coop_role_t::guest, false, true, 30.0f );
			coop.frame( coop_role_t::guest, false, false, 35.0f );
			coop.frame( coop_role_t::guest, false, true, 50.0f );
			coop.frame( coop_role_t::guest, false, true, 59.0f );
			if( coop.partner( ) != coop_partner_t::unknown )
				return false;
			if( coop.guest_hello( 0 ) || !coop.guest_hello( 1 ) || coop.partner( ) != coop_partner_t::p2sr || coop.protocol( ) != 1 )
				return false;
			coop.frame( coop_role_t::guest, false, true, 70.0f );
			if( coop.partner( ) != coop_partner_t::p2sr )
				return false;

			// a new connection starts over, and a silent host is stock.
			coop.frame( coop_role_t::none, false, false, 71.0f );
			coop.frame( coop_role_t::guest, false, true, 72.0f );
			coop.frame( coop_role_t::guest, false, true, 82.0f );
			return coop.partner( ) == coop_partner_t::stock && std::strcmp( coop_partner_name( coop_partner_t::stock ), "stock" ) == 0;
		}

		bool test_map_names( ) {
			char name[ max_map_name ];
			copy_map_name( "maps/sp_a1_intro1.bsp", name, sizeof( name ) );
			if( std::strcmp( name, "sp_a1_intro1" ) != 0 )
				return false;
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

			value.m_type   = sdk::field_type_t::string_type;
			value.m_string = "!player";
			format_variant( value, text, sizeof( text ) );
			if( std::strcmp( text, "!player" ) != 0 )
				return false;

			value.m_string = nullptr;
			format_variant( value, text, sizeof( text ) );
			if( text[ 0 ] )
				return false;

			value.m_type  = sdk::field_type_t::float_type;
			value.m_float = 0.5f;
			format_variant( value, text, sizeof( text ) );
			if( std::strcmp( text, "0.5" ) != 0 )
				return false;

			value.m_type    = sdk::field_type_t::integer_type;
			value.m_integer = -3;
			format_variant( value, text, sizeof( text ) );
			if( std::strcmp( text, "-3" ) != 0 )
				return false;

			value.m_type        = sdk::field_type_t::vector_type;
			value.m_vector[ 0 ] = 1.0f;
			value.m_vector[ 1 ] = 2.5f;
			value.m_vector[ 2 ] = -4.0f;
			format_variant( value, text, sizeof( text ) );
			if( std::strcmp( text, "1 2.5 -4" ) != 0 )
				return false;

			value.m_type = sdk::field_type_t::void_type;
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

			float seconds = 3.0f * interval;
			for( std::int32_t tick = 204; tick < 204 + 600; ++tick ) {
				seconds += interval;
				const cm_timer_change_t change = timer.sample( true, seconds, tick, interval );
				if( change.m_started || change.m_stopped )
					return false;
			}

			// 603 ticks counted by the flags, and the time keeps counting after.
			const cm_timer_change_t stop = timer.finish( seconds, 803, interval );
			if( !stop.m_stopped || !stop.m_finished || stop.m_ticks != 603 || stop.m_stop_tick != 803 || timer.running( ) )
				return false;
			if( timer.finish( seconds, 804, interval ).m_stopped || timer.sample( true, seconds + interval, 804, interval ).m_started )
				return false;

			// the level end after a finish stops nothing more.
			return !timer.level_end( 900 ).m_stopped;
		}

		// a reset stops the attempt unfinished and starts the next; a level
		// end mid-attempt stops it unfinished.
		bool test_cm_timer_reset( ) {
			constexpr float interval = 1.0f / 60.0f;
			CmTimerTracker  timer;
			timer.sample( true, interval, 10, interval );
			timer.sample( true, 2.0f * interval, 11, interval );

			const cm_timer_change_t reset = timer.sample( true, interval, 12, interval );
			if( !reset.m_stopped || reset.m_finished || reset.m_ticks != 2 || reset.m_stop_tick != 12 || !reset.m_started || reset.m_start_tick != 11 )
				return false;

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
			if( timer.finish_ticks( 10, 5 ).m_stopped )
				return false;

			timer.sample( true, interval, 100, interval );
			const cm_timer_change_t stop = timer.finish_ticks( 1234, 1300 );
			return stop.m_stopped && stop.m_finished && stop.m_ticks == 1234 && stop.m_stop_tick == 1300 && !timer.running( ) && !timer.finish_ticks( 1, 1301 ).m_stopped;
		}

		// every level event fires exactly once, and restart only for the same
		// map without the menu in between.
		bool test_level_tracker( ) {
			LevelTracker level;
			bool         restart{ };
			if( level.frame( false, false, false, restart ) || level.level_shutdown( ) )
				return false;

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
			auto*              page = static_cast< std::uint8_t* >( os::allocate_pages( size, os::protection_t::read_write_execute ) );
			if( !page )
				return false;
			std::memcpy( page, code, sizeof( code ) );
			os::flush_instruction_cache( page, sizeof( code ) );
			const auto add = reinterpret_cast< add_fn_t >( page );

			bool passed = false;
			{
				Detour detour;
				if( detour.install( page, 6, reinterpret_cast< void* >( &detoured_add ) ) ) {
					g_add_original = reinterpret_cast< add_fn_t >( detour.trampoline( ) );
					passed         = add( 2, 3 ) == 105 && g_add_original( 2, 3 ) == 5 && !detour.install( page, 6, reinterpret_cast< void* >( &detoured_add ) );
					passed         = detour.remove( ) && passed;
				}
				passed = passed && std::memcmp( page, code, sizeof( code ) ) == 0 && add( 2, 3 ) == 5;

				// too few bytes for the jump: refused, nothing changed.
				passed = passed && !detour.install( page, 4, reinterpret_cast< void* >( &detoured_add ) ) && std::memcmp( page, code, sizeof( code ) ) == 0;
			}

			os::free_pages( page, size );
			return passed;
		}

		// the Steam ID from player_info_t's account id, and the playdemo line
		// for a demo path (#91).
		bool test_player_info_and_demos( ) {
			std::uint8_t        info[ player_info_size ]{ };
			const std::uint32_t account = 12345678;
			std::memcpy( info + player_info_friends_id, &account, sizeof( account ) );
			if( steam_id_from_player_info( info ) != 76561197972611406ull || steam_id_from_player_info( nullptr ) != 0 )
				return false;
			std::uint8_t empty[ player_info_size ]{ };
			if( steam_id_from_player_info( empty ) != 0 )
				return false;

			char command[ 128 ];
			if( !play_demo_command( "C:/Users/a b/p2sr/demos/run.dem", command, sizeof( command ) ) || std::strcmp( command, "playdemo \"C:/Users/a b/p2sr/demos/run.dem\"" ) != 0 )
				return false;
			// a name with another dot keeps its .dem, or playdemo would take ".83" as the extension.
			if( !play_demo_command( "C:/p2sr/demos/sp_a1_intro3_20261201-002053_2.83.dem", command, sizeof( command ) ) ||
			    std::strcmp( command, "playdemo \"C:/p2sr/demos/sp_a1_intro3_20261201-002053_2.83.dem\"" ) != 0 )
				return false;
			if( !play_demo_command( "/home/a/.local/share/p2sr-client/demos/RUN.DEM", command, sizeof( command ) ) )
				return false;
			char tiny[ 8 ];
			for( const char* bad : { "", ".dem", "run.txt", "run", "a;quit.dem", "a\"b.dem", "a\nb.dem" } ) {
				if( play_demo_command( bad, command, sizeof( command ) ) )
					return false;
			}
			return !play_demo_command( nullptr, command, sizeof( command ) ) && !play_demo_command( "long_name.dem", tiny, sizeof( tiny ) );
		}

		void set_config_word( std::uint8_t* config, std::size_t offset, std::uint32_t value ) {
			std::memcpy( config + offset, &value, sizeof( value ) );
		}

		// the video mode from a material system config: the size at 0 and 4,
		// windowed (bit 0) and no border (bit 17) in the flags at 0x34 (#154).
		bool test_video_mode_from_config( ) {
			alignas( 4 ) std::uint8_t config[ 0x64 ]{ };
			const auto&               view = *reinterpret_cast< const sdk::MaterialSystemConfig* >( config );

			std::int32_t width{ };
			std::int32_t height{ };
			bool         windowed{ };
			bool         borderless{ };
			if( video_mode_from_config( view, width, height, windowed, borderless ) )
				return false;

			set_config_word( config, sdk::MaterialSystemConfig::width_offset, 1280 );
			set_config_word( config, sdk::MaterialSystemConfig::height_offset, 720 );
			set_config_word( config, sdk::MaterialSystemConfig::flags_offset, 0x10 );
			if( !video_mode_from_config( view, width, height, windowed, borderless ) || width != 1280 || height != 720 || windowed || borderless )
				return false;

			set_config_word( config, sdk::MaterialSystemConfig::flags_offset, 0x11 );
			if( !video_mode_from_config( view, width, height, windowed, borderless ) || !windowed || borderless )
				return false;

			set_config_word( config, sdk::MaterialSystemConfig::flags_offset, 0x20011 );
			if( !video_mode_from_config( view, width, height, windowed, borderless ) || !windowed || !borderless )
				return false;

			// fullscreen keeps a no-border flag from before; it means nothing there.
			set_config_word( config, sdk::MaterialSystemConfig::flags_offset, 0x20010 );
			return video_mode_from_config( view, width, height, windowed, borderless ) && !windowed && !borderless;
		}

		// a stand-in for the engine's ICvar: slots 9, 10 and 13 (RegisterCommand,
		// UnregisterCommand, FindCommand) over a list, and listdemo, whose
		// command VMT the registry borrows.
		struct fake_cvar_t {
			void**                                           m_vmt;
			static inline std::vector< con_command_base_t* > registered;
			static inline con_command_base_t                 listdemo{ "listdemo", "", 0 };
			static inline void*                              fake_vmt[ 1 ]{ };

			static void P2SR_THISCALL_HOOK Register( void* P2SR_EDX, void* command ) {
				registered.push_back( static_cast< con_command_base_t* >( command ) );
			}
			static void P2SR_THISCALL_HOOK Unregister( void* P2SR_EDX, void* command ) {
				registered.erase( std::remove( registered.begin( ), registered.end( ), command ), registered.end( ) );
			}
			static void* P2SR_THISCALL_HOOK Find( void* P2SR_EDX, const char* name ) {
				if( std::strcmp( name, "listdemo" ) == 0 )
					return &listdemo;
				for( con_command_base_t* command : registered ) {
					if( std::strcmp( command->m_name, name ) == 0 )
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

		// a mod's command and cvar go through the registry and come out by
		// name; duplicates and engine names are refused; removing unregisters.
		bool test_mod_console( ) {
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
			mod_calls_t calls;
			bool        ok = false;
			{
				EngineModConsole console{ registry };
				const auto       callback = []( void* context, std::int32_t count, const char* const* arguments ) {
                    auto* seen = static_cast< mod_calls_t* >( context );
                    ++seen->m_calls;
                    seen->m_count  = count;
                    seen->m_second = count > 1 ? arguments[ 1 ] : "";
				};
				ok = console.add_command( "mymod_hello", "says hello", callback, &calls ) && !console.add_command( "MYMOD_HELLO", "", callback, &calls ) &&
				     !console.add_command( "listdemo", "", callback, &calls ) && !console.add_command( "", "", callback, &calls ) &&
				     console.add_cvar( "mymod_speed", "how fast", "1" ) && !console.add_cvar( "mymod_hello", "", "0" ) && fake_cvar_t::registered.size( ) == 2;

				// the engine calls the command's callback with its arguments.
				const fake_command_t hello{ "mymod_hello", "world" };
				static_cast< con_command_t* >( fake_cvar_t::registered[ 0 ] )->m_callback( hello.command( ) );
				ok = ok && calls.m_calls == 1 && calls.m_count == 2 && calls.m_second == "world";

				// the cvar's command sets it; the API reads and sets it too.
				const fake_command_t speed{ "mymod_speed", "5" };
				static_cast< con_command_t* >( fake_cvar_t::registered[ 1 ] )->m_callback( speed.command( ) );
				ok = ok && console.cvar_text( "mymod_speed" ) && std::strcmp( console.cvar_text( "mymod_speed" ), "5" ) == 0 && console.set_cvar_text( "mymod_speed", "7" ) &&
				     std::strcmp( console.cvar_text( "MYMOD_SPEED" ), "7" ) == 0 && !console.cvar_text( "mymod_hello" ) && !console.set_cvar_text( "nothing", "1" );

				console.remove_command( "mymod_hello" );
				ok = ok && fake_cvar_t::registered.size( ) == 1;
			}
			// the console going away takes the rest with it.
			ok = ok && fake_cvar_t::registered.empty( );
			registry.disconnect( );
			return ok;
		}

		// a camera at (10, 20, 30) looking along +x with a 90 degree field of
		// view: Source's view axes (x forward, y left, z up) to the device's
		// (x right, y up), then a perspective with near 4 and far 4096.
		view_matrix_t test_view( ) {
			const float near_plane = 4.0f, far_plane = 4096.0f;
			const float a = far_plane / ( far_plane - near_plane ), b = -near_plane * far_plane / ( far_plane - near_plane );
			// rows: right = -y, up = z, depth = x; translated by -camera.
			return { { { 0, -1, 0, 20 }, { 0, 0, 1, -30 }, { a, 0, 0, -10 * a + b }, { 1, 0, 0, -10 } } };
		}

		// projecting and casting back agree; the centre looks straight ahead;
		// behind the camera there is no screen point.
		bool test_world_view( ) {
			const view_matrix_t view = test_view( );
			float               x = 0, y = 0;
			if( !world_to_screen( view, { 110, 20, 30 }, 1280, 720, x, y ) || std::fabs( x - 640 ) > 0.01f || std::fabs( y - 360 ) > 0.01f )
				return false;
			if( world_to_screen( view, { -50, 20, 30 }, 1280, 720, x, y ) )
				return false;

			const vector_t point{ 300, -40, 75 };
			if( !world_to_screen( view, point, 1280, 720, x, y ) )
				return false;
			vector_t origin{ }, direction{ };
			if( !screen_ray( view, x, y, 1280, 720, origin, direction ) )
				return false;
			// the point lies on the ray: its offset from the origin is parallel to the direction.
			const vector_t offset{ point.m_x - origin.m_x, point.m_y - origin.m_y, point.m_z - origin.m_z };
			const float    along = offset.m_x * direction.m_x + offset.m_y * direction.m_y + offset.m_z * direction.m_z;
			const vector_t miss{ offset.m_x - along * direction.m_x, offset.m_y - along * direction.m_y, offset.m_z - along * direction.m_z };
			const float    distance = std::sqrt( miss.m_x * miss.m_x + miss.m_y * miss.m_y + miss.m_z * miss.m_z );
			// and the centre's ray starts near the camera, along +x.
			vector_t      centre_origin{ }, centre_direction{ };
			const bool    centre = screen_ray( view, 640, 360, 1280, 720, centre_origin, centre_direction );
			view_matrix_t singular{ };
			view_matrix_t inverse{ };
			return along > 0 && distance < 0.05f && centre && std::fabs( centre_origin.m_x - 14 ) < 0.01f && std::fabs( centre_origin.m_y - 20 ) < 0.01f &&
			       std::fabs( centre_direction.m_x - 1 ) < 0.0001f && !invert( singular, inverse ) && !screen_ray( singular, 1, 1, 2, 2, centre_origin, centre_direction );
		}

		// a box has twelve edges of its three lengths; the shapes reach the
		// screen through the triple buffer; clearing publishes one empty frame,
		// then frames cost nothing.
		bool test_world_draw( ) {
			vector_t edges[ 12 ][ 2 ];
			box_edges( { 0, 0, 0 }, { 2, 4, 6 }, 0.0f, edges );
			int lengths[ 3 ]{ };
			for( const auto& edge : edges ) {
				const float dx = edge[ 1 ].m_x - edge[ 0 ].m_x, dy = edge[ 1 ].m_y - edge[ 0 ].m_y, dz = edge[ 1 ].m_z - edge[ 0 ].m_z;
				const float length = std::sqrt( dx * dx + dy * dy + dz * dz );
				lengths[ 0 ] += std::fabs( length - 2 ) < 0.001f;
				lengths[ 1 ] += std::fabs( length - 4 ) < 0.001f;
				lengths[ 2 ] += std::fabs( length - 6 ) < 0.001f;
			}
			if( lengths[ 0 ] != 4 || lengths[ 1 ] != 4 || lengths[ 2 ] != 4 )
				return false;
			// a quarter turn swaps the box's x and y extents.
			box_edges( { 0, 0, 0 }, { 2, 4, 6 }, 90.0f, edges );
			float largest_x = 0;
			for( const auto& edge : edges )
				largest_x = std::fmax( largest_x, std::fabs( edge[ 0 ].m_x ) );
			if( std::fabs( largest_x - 2 ) > 0.001f )
				return false;

			auto        lines = std::make_unique< ScreenLines >( );
			std::size_t count = 99;
			lines->read( count );
			if( count != 0 )
				return false;

			WorldDraw           draw;
			const view_matrix_t view = test_view( );
			draw.frame( lines.get( ), view, 1280, 720 );  // nothing to draw: nothing published
			lines->read( count );
			if( count != 0 || !draw.add_box( draw_layer_t::triggers, { 200, 20, 30 }, { 32, 32, 32 }, 0, 0xFF00FFFFu ) ||
			    !draw.add_line( draw_layer_t::triggers, { 100, 20, 30 }, { -100, 20, 30 }, 0xFFFFFFFFu ) )
				return false;
			// the box's 12 edges are in front; the line passes behind the camera and is cut there.
			draw.frame( lines.get( ), view, 1280, 720 );
			const screen_line_t* drawn = lines->read( count );
			if( count != 13 || drawn[ 0 ].m_colour != 0xFF00FFFFu || drawn[ 12 ].m_colour != 0xFFFFFFFFu )
				return false;
			// all of a segment behind: nothing; across: one cut end, the other where it projects.
			float x0, y0, x1, y1;
			if( segment_to_screen( view, { -10, 20, 30 }, { 0, 20, 30 }, 1280, 720, x0, y0, x1, y1 ) || !segment_to_screen( view, { 0, 20, 30 }, { 110, 20, 30 }, 1280, 720, x0, y0, x1, y1 ) ||
			    std::fabs( x1 - 640 ) > 0.01f || std::fabs( y1 - 360 ) > 0.01f )
				return false;
			// each layer clears only its own shapes; the others keep their order.
			if( !draw.add_line( draw_layer_t::ghost, { 100, 0, 0 }, { 110, 0, 0 }, 0xFFFFA040u ) )
				return false;
			draw.clear( draw_layer_t::triggers );
			draw.frame( lines.get( ), view, 1280, 720 );
			drawn = lines->read( count );
			if( draw.count( ) != 1 || count != 1 || drawn[ 0 ].m_colour != 0xFFFFA040u )
				return false;
			draw.clear( draw_layer_t::ghost );
			draw.frame( lines.get( ), view, 1280, 720 );
			lines->read( count );
			if( count != 0 || draw.busy( ) )
				return false;
			// a label: each character's strokes, above its point; blanks draw nothing.
			if( glyph_segments( '0' ) == 0 || glyph_segments( ' ' ) != 0 || glyph_segments( 'a' ) != glyph_segments( 'A' ) || glyph_segments( '~' ) != 0 )
				return false;
			int strokes = 0;
			for( const char character : { 'H', 'I' } ) {
				for( std::uint16_t bits = glyph_segments( character ); bits; bits &= static_cast< std::uint16_t >( bits - 1 ) )
					++strokes;
			}
			if( !draw.add_text( draw_layer_t::debug, { 200, 20, 30 }, "H I", 0xFFFFFFFFu ) )
				return false;
			draw.frame( lines.get( ), view, 1280, 720 );
			drawn = lines->read( count );
			if( count != static_cast< std::size_t >( strokes ) || drawn[ 0 ].m_y0 > 360 || drawn[ 0 ].m_y1 > 360 )
				return false;
			draw.clear( draw_layer_t::debug );
			for( std::size_t index = 0; index < WorldDraw::max_shapes; ++index )
				draw.add_line( draw_layer_t::triggers, { 100, 0, 0 }, { 110, 0, 0 }, 0 );
			return !draw.add_line( draw_layer_t::ghost, { 100, 0, 0 }, { 110, 0, 0 }, 0 );
		}

		// the soft shapes (#371): a capsule's outline hugs its two circles and
		// turns once around them; its triangles and a ribbon's reach the
		// screen beside the lines; a capsule the camera is in, or a ribbon
		// behind it, draws nothing; clearing publishes one empty frame.
		bool test_world_draw_shapes( ) {
			const view_matrix_t view = test_view( );
			float               x = 0, y = 0, depth = 0;
			const bool          projected = world_to_screen( view, { 110, 20, 30 }, 1280, 720, x, y, depth ) && std::fabs( depth - 100 ) < 0.01f &&
			                       std::fabs( pixel_scale( view, 1280, 720 ) - 500 ) < 0.01f && scale_alpha( 0x80FF0000u, 0.5f ) == 0x40FF0000u &&
			                       scale_alpha( 0x80FF0000u, 2.0f ) == 0x80FF0000u && scale_alpha( 0x80FF0000u, -1.0f ) == 0x00FF0000u;

			// circles of 10 and 20 pixels, 100 apart: every point on its circle,
			// the bigger one owning more of the outline, facing outward.
			outline_point_t outline[ outline_points ];
			capsule_outline( { 100, 100, 10 }, { 200, 100, 20 }, outline );
			std::size_t on_b = 0, switches = 0;
			bool        hugs = true;
			for( std::size_t index = 0; index < outline_points; ++index ) {
				const outline_point_t& point  = outline[ index ];
				const float            cx     = point.m_on_b ? 200.0f : 100.0f;
				const float            radius = point.m_on_b ? 20.0f : 10.0f;
				hugs                          = hugs && std::fabs( std::hypot( point.m_x - cx, point.m_y - 100.0f ) - radius ) < 0.01f && ( point.m_x - cx ) * point.m_nx + ( point.m_y - 100.0f ) * point.m_ny > 0;
				on_b += point.m_on_b ? 1 : 0;
				switches += point.m_on_b != outline[ ( index + 1 ) % outline_points ].m_on_b ? 1 : 0;
			}
			if( !projected || !hugs || on_b <= outline_points / 2 || switches != 2 )
				return false;

			auto      lines = std::make_unique< ScreenLines >( );
			WorldDraw draw;
			// 200 units ahead: a capsule, a ribbon, a line; a capsule around
			// the camera and a ribbon behind it draw nothing.
			if( !draw.add_capsule( draw_layer_t::ghost, { 210, 20, 20 }, { 210, 20, 40 }, 10, 0x665B9DFFu, 0xE6ADCEFFu ) ||
			    !draw.add_ribbon( draw_layer_t::ghost, { 210, 0, 30 }, { 210, 40, 30 }, 8, 0, 0x805B9DFFu, 0x005B9DFFu ) ||
			    !draw.add_line( draw_layer_t::ghost, { 210, 0, 0 }, { 210, 10, 0 }, 0xFFFFFFFFu ) || !draw.add_capsule( draw_layer_t::ghost, { 12, 20, 30 }, { 12, 20, 30 }, 10, 1, 1 ) ||
			    !draw.add_ribbon( draw_layer_t::ghost, { -50, 0, 30 }, { 210, 0, 30 }, 8, 8, 1, 1 ) || draw.add_capsule( draw_layer_t::ghost, { }, { }, 0.0f, 1, 1 ) )
				return false;
			draw.frame( lines.get( ), view, 1280, 720 );
			std::size_t count = 0, triangles = 0;
			lines->read( count );
			const shape_vertex_t* vertices = lines->triangles( triangles );
			const bool            drawn    = count == 1 && triangles == outline_points * 7 + 2 + 4 && vertices[ 0 ].m_colour == 0x1A5B9DFFu;
			draw.clear( draw_layer_t::ghost );
			draw.frame( lines.get( ), view, 1280, 720 );
			lines->read( count );
			lines->triangles( triangles );
			return drawn && count == 0 && triangles == 0 && !draw.busy( );
		}

		// a batch of user commands: the newest first, then backups; only the
		// newest and the dropped ones count, and none while paused.
		bool test_batch_buttons( ) {
			std::uint8_t        commands[ 4 * sdk::user_command_size ]{ };
			const std::uint32_t buttons[]{ button_jump, button_duck, button_attack, button_use };
			for( std::size_t index = 0; index < 4; ++index )
				std::memcpy( commands + index * sdk::user_command_size + sdk::user_command_buttons, &buttons[ index ], sizeof( buttons[ index ] ) );

			return batch_buttons( commands, 1, 4, 0, false ) == button_jump && batch_buttons( commands, 2, 4, 0, false ) == ( button_jump | button_duck ) &&
			       batch_buttons( commands, 2, 4, 1, false ) == ( button_jump | button_duck | button_attack ) &&
			       batch_buttons( commands, 2, 4, 9, false ) == ( button_jump | button_duck | button_attack | button_use ) && batch_buttons( commands, 6, 4, 0, false ) == ( button_jump | button_duck | button_attack | button_use ) &&
			       batch_buttons( commands, 2, 4, 0, true ) == 0 && batch_buttons( commands, 0, 4, 0, false ) == 0 && batch_buttons( nullptr, 2, 4, 0, false ) == 0;
		}

		// the release lines after a demo (#334): "-name" for each '+' command
		// with a '-' twin, once and sorted; variables, a '+' alone, a '+'
		// without its '-', a cheat '-' and names added after finish() give nothing.
		bool test_held_buttons( ) {
			HeldButtons       buttons;
			const char* const names[]{ "-moveleft", "+moveleft", "sv_cheats", "+jump", "+", "-forward", "+forward", "+leaderboard", "-jump", "+jump", "-only_release", "+showbudget", nullptr };
			for( const char* name : names )
				buttons.add_name( name, 0 );
			buttons.add_name( "-showbudget", cvar_flag_cheat );
			if( buttons.ready( ) )
				return false;

			buttons.finish( );
			buttons.add_name( "+late", 0 );
			buttons.add_name( "-late", 0 );
			const std::vector< std::string > expected{ "-forward", "-jump", "-moveleft" };
			return buttons.ready( ) && buttons.releases( ) == expected;
		}

		// #208, #393: only a savestate's or a run save's files in the game's
		// save folder move to the client's folders; the game's own saves, the
		// level state files and anything else keep their names.
		bool test_save_redirect_names( ) {
			const char* folder    = "C:/data/savestates";
			const char* run_saves = "C:/data/saves";
			char        out[ SaveRedirect::max_path ];
			const auto  moved = [ & ]( const char* name, const char* expected ) {
                return redirect_save_name( name, folder, run_saves, out, sizeof( out ) ) && std::strcmp( out, expected ) == 0;
			};
			const auto kept = [ & ]( const char* name ) {
				copy_text( out, "untouched" );
				return !redirect_save_name( name, folder, run_saves, out, sizeof( out ) ) && std::strcmp( out, "untouched" ) == 0;
			};
			const bool savestates = moved( "SAVE\\76561198000000000\\p2sr_savestate_1.sav", "C:/data/savestates/p2sr_savestate_1.sav" ) &&
			                        moved( "save/76561198000000000/P2SR_SAVESTATE_9.tga", "C:/data/savestates/P2SR_SAVESTATE_9.tga" ) &&
			                        moved( "//DEFAULT_WRITE_PATH/SAVE/76561198000000000/p2sr_savestate_2.sav", "C:/data/savestates/p2sr_savestate_2.sav" ) &&
			                        moved( "SAVE/p2sr_savestate_3.sav", "C:/data/savestates/p2sr_savestate_3.sav" );
			const bool others = kept( "SAVE\\76561198000000000\\quick.sav" ) && kept( "SAVE\\76561198000000000\\sp_a1_intro3.HL1" ) && kept( "SAVE\\76561198000000000\\*.HL?" ) &&
			                    kept( "maps/p2sr_savestate_1.bsp" ) && kept( "p2sr_savestate_1.sav" ) && kept( "SAVE\\steam\\p2sr_savestate_1.sav" ) &&
			                    kept( "SAVE\\1\\2\\p2sr_savestate_1.sav" ) && kept( "SAVE\\\\p2sr_savestate_1.sav" ) && kept( "SAVEGAME/p2sr_savestate_1.sav" ) &&
			                    kept( "C:/data/savestates/p2sr_savestate_1.sav" ) && kept( "//DEFAULT_WRITE_PATH" ) && kept( "" ) && kept( nullptr );
			// a name that wouldn't fit is left alone too.
			char       small[ 16 ];
			const bool fits = !redirect_save_name( "SAVE/1/p2sr_savestate_1.sav", folder, run_saves, small, sizeof( small ) );
			return savestates && others && fits && !redirect_save_name( "SAVE/1/p2sr_savestate_1.sav", "", "", out, sizeof( out ) );
		}

		// #393: the Vault and Container Ride saves go to the run saves'
		// folder, also while savestates are off (no savestates folder), and
		// only under exactly their names.
		bool test_run_save_redirect_names( ) {
			const char* run_saves = "C:/data/saves";
			char        out[ SaveRedirect::max_path ];
			const auto  moved = [ & ]( const char* name, const char* expected ) {
                return redirect_save_name( name, nullptr, run_saves, out, sizeof( out ) ) && std::strcmp( out, expected ) == 0;
			};
			const auto kept = [ & ]( const char* name ) {
				copy_text( out, "untouched" );
				return !redirect_save_name( name, nullptr, run_saves, out, sizeof( out ) ) && std::strcmp( out, "untouched" ) == 0;
			};
			const bool run = moved( "SAVE\\76561198000000000\\p2sr_vault.sav", "C:/data/saves/p2sr_vault.sav" ) &&
			                 moved( "save/76561198000000000/P2SR_VAULT.TGA", "C:/data/saves/P2SR_VAULT.TGA" ) &&
			                 moved( "//DEFAULT_WRITE_PATH/SAVE/76561198000000000/p2sr_containerride.sav", "C:/data/saves/p2sr_containerride.sav" ) &&
			                 moved( "//MOD\\Save\\p2sr_ContainerRide.sav", "C:/data/saves/p2sr_ContainerRide.sav" ) && moved( "SAVE/1/p2sr_vault", "C:/data/saves/p2sr_vault" );
			const bool others = kept( "SAVE\\76561198000000000\\vault.sav" ) && kept( "SAVE\\76561198000000000\\containerridesave.sav" ) &&
			                    kept( "SAVE\\76561198000000000\\p2sr_vault2.sav" ) && kept( "SAVE\\76561198000000000\\p2sr_vault_old.sav" ) &&
			                    kept( "SAVE\\76561198000000000\\p2sr_savestate_1.sav" ) && kept( "SAVE\\76561198000000000\\sp_a1_intro1.HL1" ) && kept( "maps/p2sr_vault.sav" ) &&
			                    kept( "p2sr_vault.sav" ) && kept( "SAVE\\1\\2\\p2sr_vault.sav" );
			// with no run saves' folder only savestates move.
			const bool savestates_only = !redirect_save_name( "SAVE/1/p2sr_vault.sav", "C:/data/savestates", nullptr, out, sizeof( out ) ) &&
			                             redirect_save_name( "SAVE/1/p2sr_savestate_1.sav", "C:/data/savestates", nullptr, out, sizeof( out ) );
			return run && others && savestates_only;
		}

		// the redirect's slots: known on Windows (docs/re/practice.md), and
		// all of them or none on an OS (Linux until #351).
		bool test_save_redirect_slots( ) {
			const game::engine_signatures_t& engine = *game::portal2( ).engine;
			if( !engine.file_system_open_ex_slot )
				return !engine.file_system_remove_file_slot && !engine.file_system_rename_file_slot && !engine.file_system_async_write_slot && !engine.base_file_system_size_slot &&
				       !engine.base_file_system_file_exists_slot;

			const std::size_t own[]{ engine.file_system_open_ex_slot, engine.file_system_remove_file_slot, engine.file_system_rename_file_slot, engine.file_system_async_write_slot };
			for( std::size_t first = 0; first < 4; ++first ) {
				for( std::size_t second = first + 1; second < 4; ++second ) {
					if( own[ first ] == own[ second ] )
						return false;
				}
			}
			return engine.file_system_base_offset == 4 && engine.base_file_system_size_slot != engine.base_file_system_file_exists_slot && engine.base_file_system_size_slot &&
			       engine.base_file_system_file_exists_slot && engine.file_system_module;
		}

		// a chamber asked for while a map runs starts on the second frame in
		// a row at the menu, once, and is dropped when the menu never comes (#343).
		bool test_challenge_start( ) {
			ChallengeStart start;
			const bool     idle    = start.frame( true ) == challenge_step_t::wait && !start.pending( );
			const bool     refused = !start.queue( "" ) && !start.queue( nullptr ) && !start.pending( );
			if( !start.queue( "sp_a1_intro4" ) )
				return false;

			// the map is still there for a frame, then the menu flickers once.
			const bool in_map  = start.frame( false ) == challenge_step_t::wait;
			const bool flicker = start.frame( true ) == challenge_step_t::wait && start.frame( false ) == challenge_step_t::wait;
			const bool first   = start.frame( true ) == challenge_step_t::wait;
			const bool started = start.frame( true ) == challenge_step_t::start && !start.pending( ) && std::strcmp( start.map( ), "sp_a1_intro4" ) == 0;
			const bool once    = start.frame( true ) == challenge_step_t::wait;

			// a newer start replaces the one that waits.
			const bool replaced = start.queue( "sp_a1_intro3" ) && start.queue( "sp_a1_intro5" ) && start.frame( true ) == challenge_step_t::wait &&
			                      start.frame( true ) == challenge_step_t::start && std::strcmp( start.map( ), "sp_a1_intro5" ) == 0;

			// the menu never comes.
			bool expired = start.queue( "sp_a1_intro4" );
			for( std::uint32_t frame = 1; expired && frame < ChallengeStart::max_wait_frames; ++frame )
				expired = start.frame( false ) == challenge_step_t::wait;
			expired = expired && start.frame( false ) == challenge_step_t::expired && !start.pending( );

			// cleared, nothing starts.
			const bool queued = start.queue( "sp_a1_intro4" );
			start.clear( );
			const bool cleared = queued && start.frame( true ) == challenge_step_t::wait && start.frame( true ) == challenge_step_t::wait;

			std::string long_name( max_map_name, 'a' );
			const bool  too_long = !start.queue( long_name.c_str( ) );
			return idle && refused && in_map && flicker && first && started && once && replaced && expired && cleared && too_long;
		}

		constexpr test_t tests[]{
		    { "interface_abi", test_interface_abi_contract },
		    { "save_redirect_names", test_save_redirect_names },
		    { "run_save_redirect_names", test_run_save_redirect_names },
		    { "save_redirect_slots", test_save_redirect_slots },
		    { "functor_abi", test_functor_abi },
		    { "bridge_slots", test_bridge_slots },
		    { "bridge_signatures", test_bridge_signatures },
		    { "ticks_from_seconds", test_ticks_from_seconds },
		    { "ticks_from_centiseconds", test_ticks_from_centiseconds },
		    { "cm_end_flags", test_cm_end_flags },
		    { "recv_prop_offset", test_recv_prop_offset },
		    { "find_client_class", test_find_client_class },
		    { "coop_text", test_coop_text },
		    { "coop_partner_host", test_coop_partner_host },
		    { "coop_partner_guest", test_coop_partner_guest },
		    { "map_names", test_map_names },
		    { "variant_text", test_variant_text },
		    { "cm_timer", test_cm_timer },
		    { "cm_timer_reset", test_cm_timer_reset },
		    { "cm_timer_finish_ticks", test_cm_timer_finish_ticks },
		    { "level_tracker", test_level_tracker },
		    { "challenge_start", test_challenge_start },
		    { "detour", test_detour },
		    { "player_info_and_demos", test_player_info_and_demos },
		    { "mod_console", test_mod_console },
		    { "world_view", test_world_view },
		    { "world_draw", test_world_draw },
		    { "world_draw shapes", test_world_draw_shapes },
		    { "batch_buttons", test_batch_buttons },
		    { "video_mode_from_config", test_video_mode_from_config },
		    { "held_buttons", test_held_buttons },
		};
	}

	test_table_t engine_tests( ) noexcept {
		return make_table( tests );
	}
}
