#include "tests.h"
#include "abi.h"
#include "bridge/bridge_logic.h"
#include "console_commands.h"
#include "bridge/coop_logic.h"
#include "ticks.h"
#include "detour.h"
#include "engine_signatures.h"
#include "bridge/held_buttons.h"
#include "bridge/held_input.h"
#include "savestates/arena.h"
#include "savestates/kept_memory.h"
#include "game_profile.h"
#include "pattern.h"
#include "tier1.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <limits>
#include <string>

namespace p2sr::tests {
	namespace {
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

		// a chamber ends at its flags or at the level's exit, whichever comes first, and only once.
		bool test_cm_timer_exit( ) {
			constexpr float interval = 1.0f / 60.0f;

			// only the exit's own input ends a level.
			const bool exit   = ends_level( "portal_stats_controller", "OnLevelEnd" );
			const bool start  = ends_level( "portal_stats_controller", "OnLevelStart" );
			const bool relay  = ends_level( "logic_relay", "OnLevelEnd" );
			const bool no_one = ends_level( nullptr, "OnLevelEnd" ) || ends_level( "portal_stats_controller", nullptr );
			if( !exit || start || relay || no_one )
				return false;

			// a hundred ticks to the first end, sixty more to the second.
			CmTimerTracker timer;
			timer.sample( true, interval, 201, interval );
			const cm_timer_change_t first = timer.finish( 100.0f * interval, 300, interval );
			timer.sample( true, 160.0f * interval, 360, interval );
			const cm_timer_change_t second = timer.exit( 160.0f * interval, 360, interval );
			const cm_timer_change_t left   = timer.level_end( 660 );
			if( !first.m_finished || first.m_ticks != 100 || second.m_stopped || left.m_stopped )
				return false;

			// a level left before either end isn't finished, and an end that comes after that changes nothing.
			timer.sample( true, interval, 701, interval );
			const cm_timer_change_t quit = timer.level_end( 750 );
			const cm_timer_change_t late = timer.finish( 50.0f * interval, 751, interval );

			return quit.m_stopped && !quit.m_finished && !late.m_stopped;
		}

		// the game's count can drop on the way out of the level: no attempt starts from that, whether the
		// exit or the flags before it ended the run. the next level's attempt starts as ever.
		bool test_cm_timer_after_exit( ) {
			constexpr float interval = 1.0f / 60.0f;

			for( const bool flags_first : { false, true } ) {
				CmTimerTracker timer;
				timer.sample( true, interval, 71, interval );

				// the run's end, then the exit where the flags were first.
				const bool finished = flags_first ? timer.finish( 874.0f * interval, 944, interval ).m_finished
				                                  : timer.exit( 874.0f * interval, 944, interval ).m_finished;
				const bool twice    = flags_first && timer.exit( 874.0f * interval, 944, interval ).m_stopped;
				if( !finished || twice )
					return false;

				// a smaller count in the next tick, and the level's end.
				const bool started = timer.sample( true, 873.9f * interval, 945, interval ).m_started;
				const bool stopped = timer.level_end( 945 ).m_stopped;
				if( started || stopped )
					return false;

				// the next level.
				if( !timer.sample( true, interval, 73, interval ).m_started )
					return false;
			}

			return true;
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

		// a guest's time that drops because its host loaded a savestate goes on in the same attempt: no new
		// start, also after a finish or when the time jumps up. only the first jump, and only for some seconds.
		bool test_cm_timer_host_load( ) {
			constexpr float interval = 1.0f / 60.0f;
			CmTimerTracker  timer;

			// two hundred ticks in, back to a hundred.
			timer.sample( true, interval, 100, interval );
			timer.sample( true, 200.0f * interval, 299, interval );
			timer.expect_load( );
			const cm_timer_change_t loaded = timer.sample( true, 100.0f * interval, 330, interval );
			if( loaded.m_started || loaded.m_stopped || timer.ticks( ) != 100 )
				return false;

			// it counts on, finishes, and a load of that savestate runs it again.
			timer.sample( true, 101.0f * interval, 331, interval );
			if( timer.ticks( ) != 101 || !timer.finish( 150.0f * interval, 380, interval ).m_finished )
				return false;

			timer.expect_load( );
			const cm_timer_change_t again = timer.sample( true, 100.0f * interval, 420, interval );
			if( again.m_started || timer.ticks( ) != 100 )
				return false;

			// the next drop is the game's own reset.
			if( !timer.sample( true, interval, 500, interval ).m_started || timer.ticks( ) != 1 )
				return false;

			// a savestate from later in the level, loaded soon after its restart: the time jumps up.
			timer.expect_load( );
			const cm_timer_change_t later = timer.sample( true, 200.0f * interval, 505, interval );
			if( later.m_started || timer.ticks( ) != 200 )
				return false;

			// at a high frame rate: a thousand frames pass in the second before the jump.
			timer.expect_load( );
			for( std::int32_t frame = 0; frame < 1000; ++frame ) {
				timer.time_passed( 0.001f );
				timer.sample( true, 201.0f * interval, 506, interval );
			}

			const cm_timer_change_t late = timer.sample( true, 100.0f * interval, 520, interval );
			if( late.m_started || timer.ticks( ) != 100 )
				return false;

			// a load that changed nothing: seconds later a drop is a reset again.
			timer.expect_load( );
			timer.time_passed( 6.0f );

			return timer.sample( true, interval, 1000, interval ).m_started;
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
			                     !start.hurries( 105, 12 );

			// known: it goes on at that tick, once, and waits again in the next level.
			start.want( 298 );
			const bool kept = start.waits( ) && start.hurries( 200, 12 ) && !start.hurries( 270, 12 ) &&
			                  !start.due( 297 ) && start.due( 298 ) == &rules && !start.waits( ) && !start.due( 299 );
			start.level_end( );
			const bool again = start.waits( ) && start.keep( &rules, 104 );

			// a slow computer runs more ticks in a frame, so it slows down earlier.
			const bool slower = start.hurries( 200, 97 ) && !start.hurries( 200, 98 );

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

			return at_once && unknown && kept && again && slower && back && let_go && !start.keep( &rules, 104 ) &&
			       !start.waits( );
		}

		// a level's kept start leaves the rest of the wait to the player, at normal speed: in the level it was kept
		// in and after each load of it, but not in the next level.
		bool test_run_start_rest( ) {
			int          rules{ };
			RunStartHold start;
			start.want( 298 );
			start.keep( &rules, 104 );
			if( !start.hurries( 118, 12 ) )
				return false;

			start.play_rest( );
			const RunStartHold saved = start;
			if( start.hurries( 118, 12 ) || !start.waits( ) )
				return false;

			start.level_end( );
			start.keep( &rules, 104 );
			if( !start.hurries( 118, 12 ) )
				return false;

			start.restore( saved );

			return !start.hurries( 118, 12 ) && start.due( 298 ) == &rules;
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

		constexpr test_t tests[]{
		    { "bridge_slots", test_bridge_slots },
		    { "bridge_signatures", test_bridge_signatures },
		    { "ticks_from_seconds", test_ticks_from_seconds },
		    { "ticks_from_centiseconds", test_ticks_from_centiseconds },
		    { "cm_end_flags", test_cm_end_flags },
		    { "client_buttons", test_client_buttons },
		    { "cm_timer", test_cm_timer },
		    { "cm_timer_exit", test_cm_timer_exit },
		    { "cm_timer_after_exit", test_cm_timer_after_exit },
		    { "cm_timer_reset", test_cm_timer_reset },
		    { "cm timer host load", test_cm_timer_host_load },
		    { "cm_timer_finish_ticks", test_cm_timer_finish_ticks },
		    { "level_tracker", test_level_tracker },
		    { "challenge_start", test_challenge_start },
		    { "crouch_fly_tracker", test_crouch_fly_tracker },
		    { "run_start_hold", test_run_start_hold },
		    { "run_start_rest", test_run_start_rest },
		    { "batch_buttons", test_batch_buttons },
		    { "replace_commands", test_replace_commands },
		    { "held_buttons", test_held_buttons },
		    { "held_input_merge", test_held_input_merge },
		    { "button_call", test_button_call },
		};
	}

	test_table_t bridge_tests( ) noexcept {
		return make_table( tests );
	}
}
