#include "tests.h"
#include "bridge/bridge_logic.h"
#include "bridge/engine_threads.h"
#include "console_commands.h"
#include "fake_cvars.h"
#include "menu_start.h"
#include "bridge/coop_logic.h"
#include "ticks.h"
#include "detour.h"
#include "fixes_test_support.h"
#include "engine/demo.h"
#include "engine/host.h"
#include "bridge/held_buttons.h"
#include "bridge/held_input.h"
#include "opcodes.h"
#include "report.h"
#include "savestates/arena.h"
#include "savestates/kept_memory.h"
#include "pattern.h"
#include "server/challenge_mode.h"
#include "server/entities.h"
#include "server/game_rules.h"
#include "server/global_state.h"
#include "server/global_vars.h"
#include "server/variant.h"
#include "client/globals.h"
#include "tier1/utl_containers.h"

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
		// what the bridge reads in the game's own objects (docs/re/engine_events.md).
		bool test_bridge_layouts( ) {
			static_assert( sizeof( sdk::variant_t ) == 20 );
			static_assert( offsetof( sdk::variant_t, fieldType ) == 16 );
			static_assert( offsetof( sdk::CGlobalVars, interval_per_tick ) == 0x1c );

			return true;
		}

		// one whose function is detoured: enough of its first bytes move for a jump, and not too many.
		bool detour_fits( const Signature& signature ) {
			const std::size_t prologue = parse_marks( signature.text( ) ).m_prologue;
			return holds( signature ) && prologue >= Detour::min_prologue && prologue <= Detour::max_prologue;
		}

		// one that names a 4-byte value inside it.
		bool value_marked( const Signature& signature ) {
			return holds( signature ) && parse_marks( signature.text( ) ).m_numbered[ 0 ].m_size == 4;
		}

		// one that leads to a variable of the game, by the 4 bytes of its address.
		bool address_marked( const Signature& signature ) {
			return holds( signature ) && parse_marks( signature.text( ) ).m_lead.m_size == 4;
		}

		// what the bridge finds by signature, on this OS.
		bool test_bridge_signatures( ) {
			const bool detours = detour_fits( sdk::CBaseEntity::AcceptInput.signature( ) ) &&
			                     detour_fits( sdk::CProp_Portal::PlaceAfterShot.signature( ) ) &&
			                     detour_fits( sdk::CPortalMPGameRules::StartRun.signature( ) ) &&
			                     detour_fits( sdk::CBasePlayer::ProcessUsercmds.signature( ) ) &&
			                     detour_fits( sdk::Host_WriteConfiguration.signature( ) );

			const bool values = address_marked( sdk::gpGlobals.signature( ) ) &&
			                    value_marked( sdk::CChallengeModeEndNode::Touch.signature( ) ) &&
			                    value_marked( sdk::CBasePlayer::UpdateSecondsTaken );

			const bool calls = holds( sdk::CBaseEntity::SetAbsOrigin.signature( ) ) &&
			                   holds( sdk::CBaseEntity::SetAbsVelocity.signature( ) ) &&
			                   holds( sdk::GlobalEntity_GetIndex.signature( ) ) &&
			                   holds( sdk::GlobalEntity_SetCounter.signature( ) ) &&
			                   holds( sdk::CDemoFile::IsOpen.signature( ) );

			return detours && values && calls;
		}

		bool test_ticks_from_seconds( ) {
			constexpr float interval = default_interval_per_tick;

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
			constexpr float interval = default_interval_per_tick;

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
			const bool  names = parse_button_command( "+jump", jump, down ) && down &&
			                   parse_button_command( "-forward", forward, up ) && !up &&
			                   client_buttons[ jump ].m_bit == sdk::IN_JUMP &&
			                   client_buttons[ forward ].m_bit == sdk::IN_FORWARD &&
			                   !parse_button_command( "+jumpy", jump, down ) &&
			                   !parse_button_command( "jump", jump, down ) &&
			                   !parse_button_command( nullptr, jump, down );

			ClientButtons buttons;

			// W and Up both on +forward: held until both are up.
			buttons.command( 0, forward, true, "87" );
			buttons.command( 0, forward, true, "88" );
			buttons.command( 0, forward, false, "87" );
			const bool two_keys = buttons.held( 0 ) == sdk::IN_FORWARD;
			buttons.command( 0, forward, false, "88" );
			const bool released = buttons.held( 0 ) == 0 && buttons.take_seen( 0 ) == sdk::IN_FORWARD &&
			                      buttons.take_seen( 0 ) == 0;

			// a scroll-wheel jump: down and up between two frames.
			buttons.command( 0, jump, true, "112" );
			buttons.command( 0, jump, false, "112" );
			const bool scroll = buttons.held( 0 ) == 0 && buttons.take_seen( 0 ) == sdk::IN_JUMP &&
			                    buttons.take_seen( 0 ) == 0;

			// typed: "+jump" then "-jump" with no key; a typed release lets go of a key too.
			buttons.command( 0, jump, true, nullptr );
			const bool typed = buttons.held( 0 ) == sdk::IN_JUMP;
			buttons.command( 0, forward, true, "87" );
			buttons.command( 0, forward, false, "" );
			buttons.command( 0, jump, false, "" );
			const bool unstuck = buttons.held( 0 ) == 0;

			// slot 1 (cmd2) apart from slot 0; a bad slot or button changes nothing.
			buttons.take_seen( 0 );
			buttons.command( 1, jump, true, "5" );
			buttons.command( 2, jump, true, "5" );
			buttons.command( 0, client_button_count, true, "5" );
			const bool slots = buttons.held( 1 ) == sdk::IN_JUMP && buttons.held( 0 ) == 0 &&
			                   buttons.take_seen( 0 ) == 0 && buttons.take_seen( 1 ) == sdk::IN_JUMP;

			// opposite buttons give a move of one way, the other or none.
			const bool move = button_move( sdk::IN_FORWARD, sdk::IN_FORWARD, sdk::IN_BACK ) == 1.0f &&
			                  button_move( sdk::IN_BACK, sdk::IN_FORWARD, sdk::IN_BACK ) == -1.0f &&
			                  button_move( sdk::IN_FORWARD | sdk::IN_BACK, sdk::IN_FORWARD, sdk::IN_BACK ) == 0.0f;
			if( !( names && two_keys && released && scroll && typed && unstuck && slots && move ) )
				std::printf( "  names=%d two_keys=%d released=%d scroll=%d typed=%d unstuck=%d slots=%d move=%d\n",
				             names, two_keys, released, scroll, typed, unstuck, slots, move );

			return names && two_keys && released && scroll && typed && unstuck && slots && move;
		}

		// a run from the first counted tick to the flags, then the level end.
		bool test_cm_timer( ) {
			constexpr float interval = default_interval_per_tick;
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
			constexpr float interval = default_interval_per_tick;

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
			constexpr float interval = default_interval_per_tick;

			for( const bool flags_first : { false, true } ) {
				CmTimerTracker timer;
				timer.sample( true, interval, 71, interval );

				// the run's end, then the exit where the flags were first.
				const bool finished = flags_first ? timer.finish( 874.0f * interval, 944, interval ).m_finished
				                                  : timer.exit( 874.0f * interval, 944, interval ).m_finished;
				const bool twice    = flags_first && timer.exit( 874.0f * interval, 944, interval ).m_stopped;
				if( !finished || twice )
					return false;

				// neither a small drop nor a reset on the way out can start another attempt.
				if( timer.sample( true, 873.9f * interval, 945, interval ).m_started ||
				    timer.sample( true, interval, 946, interval ).m_started || timer.level_end( 947 ).m_stopped )
					return false;

				// the next level.
				if( !timer.sample( true, interval, 73, interval ).m_started )
					return false;
			}

			return true;
		}

		// on Linux the count can slip back a tick after the flags, before the level's exit.
		bool test_cm_timer_after_flags( ) {
			constexpr float interval = default_interval_per_tick;
			CmTimerTracker  timer;

			timer.sample( true, interval, 114, interval );
			timer.finish( 1902.0f * interval, 2015, interval );
			if( timer.sample( true, 1901.0f * interval, 2016, interval ).m_started ||
			    timer.sample( true, 1903.0f * interval, 2017, interval ).m_started || timer.running( ) )
				return false;

			// a reset to zero still lets the next count start.
			if( timer.sample( true, 0.0f, 2018, interval ).m_started )
				return false;

			const cm_timer_change_t again = timer.sample( true, interval, 2019, interval );
			return again.m_started && again.m_start_tick == 2018;
		}

		// a reset counts the same attempt again. a level end mid-attempt stops it unfinished.
		bool test_cm_timer_reset( ) {
			constexpr float interval = default_interval_per_tick;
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

			// a guest may first see the new count a few ticks in.
			timer.sample( true, 6.0f * interval, 17, interval );
			const cm_timer_change_t late = timer.sample( true, 3.0f * interval, 20, interval );
			if( !late.m_started || late.m_start_tick != 17 || late.m_stopped )
				return false;

			// the level ends mid-attempt.
			const cm_timer_change_t end = timer.level_end( 21 );
			if( !end.m_stopped || end.m_finished || end.m_stop_tick != 21 || timer.running( ) )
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
			constexpr float interval = default_interval_per_tick;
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
			constexpr float interval = default_interval_per_tick;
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
			constexpr std::uint32_t none{ sdk::INVALID_EHANDLE_INDEX };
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
			const bool at_once = !start.waits( ) && !start.asked_for( ) && !start.keep( &rules, 104 ) &&
			                     start.asked_for( ) && !start.due( 105 );

			// a partner whose run's tick isn't known yet holds the start.
			start.level_end( );
			start.want( std::numeric_limits< std::int32_t >::max( ) );  // its demo is being read
			const bool unknown = start.waits( ) && !start.asked_for( ) && start.keep( &rules, 104 ) && start.asked_for( ) &&
			                     !start.due( 105 ) && !start.hurries( 105 );

			// known: it goes on at that tick, once, and waits again in the next level.
			start.want( 298 );
			const bool kept = start.waits( ) && start.hurries( 200 ) && !start.hurries( 270 ) &&
			                  !start.due( 297 ) && start.due( 298 ) == &rules && !start.waits( ) && !start.due( 299 );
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
			const LevelTracker arrival = level;

			if( !level.frame( true, true, false, restart ) || restart )
				return false;

			// a savestate from before that start brings it back: a restart.
			level = arrival;
			level.restarted( );

			return level.frame( true, true, false, restart ) && restart;
		}

		// a batch of user commands: the newest first, then backups; only the
		// newest and the dropped ones count, and none while paused.
		bool test_batch_buttons( ) {
			// four commands, one button each.
			sdk::CUserCmd       commands[ 4 ]{ };
			const std::uint32_t buttons[]{ sdk::IN_JUMP, sdk::IN_DUCK, sdk::IN_ATTACK, sdk::IN_USE };

			for( std::size_t index = 0; index < 4; ++index )
				commands[ index ].buttons = buttons[ index ];

			// the new and dropped commands count, never more than the batch holds.
			return batch_buttons( commands, 1, 4, 0, false ) == sdk::IN_JUMP &&
			       batch_buttons( commands, 2, 4, 0, false ) == ( sdk::IN_JUMP | sdk::IN_DUCK ) &&
			       batch_buttons( commands, 2, 4, 1, false ) == ( sdk::IN_JUMP | sdk::IN_DUCK | sdk::IN_ATTACK ) &&
			       batch_buttons( commands, 2, 4, 9, false ) ==
			           ( sdk::IN_JUMP | sdk::IN_DUCK | sdk::IN_ATTACK | sdk::IN_USE ) &&
			       batch_buttons( commands, 6, 4, 0, false ) ==
			           ( sdk::IN_JUMP | sdk::IN_DUCK | sdk::IN_ATTACK | sdk::IN_USE ) &&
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
			command.m_buttons = sdk::IN_JUMP;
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
				commands[ index ].buttons        = sdk::IN_DUCK;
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
			                      newest.buttons == sdk::IN_JUMP && newest.impulse == 101 && newest.mousedx == -4 &&
			                      newest.mousedy == 0 && commands[ 2 ].viewangles.y == 48.0f &&
			                      commands[ 2 ].forwardmove == 175.0f && newest.m_used == 1001 &&
			                      newest.m_used_through == 124 && commands[ 2 ].m_used == 0;
			const bool kept = newest.command_number == 100 && newest.tick_count == 50 && newest.random_seed == 7 &&
			                  newest.weaponselect == 3 && commands[ 1 ].forwardmove == -1.0f &&
			                  commands[ 1 ].buttons == sdk::IN_DUCK && commands[ 1 ].m_used == 7;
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
			const char* const keys[]{ "moveleft", "moveright", "forward", "back", "jump", "duck",
			                          "use", "attack", "attack2", "speed", "walk", "zoom" };
			const char* const ui[]{
			    "leaderboard", "mouse_menu", "mouse_menu_playtest", "mouse_menu_taunt", "score",
			    "showscores", "graph", "quick_ping", "showportals", "posedebug",
			    "camin", "camout", "camdistance", "cammousemove", "demoui2",
			    "showbudget", "showvprof", "vgui_drawtree", "mat_texture_list", "voicerecord" };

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
			std::uint8_t push_only[ 16 ]{
			    x86::push_imm32, 1, 2, 3, 4, x86::nop, x86::nop, x86::nop, x86::nop, x86::nop,
			    x86::push_imm32, 1, 2, 3, 4, x86::call_rel32 };
			button_call_t none{ };

			return found && !find_button_call( Address{ push_only }, sizeof( push_only ), none ) &&
			       !find_button_call( start, 26, none ) && !find_button_call( Address{ }, 48, none );
		}

		// a chamber or a demo asked for while a map runs starts on the second frame in
		// a row at the menu, once, and is dropped when the menu never comes.
		bool test_menu_start( ) {
			MenuStart start;

			// nothing waits, and an empty name isn't taken.
			const bool idle    = start.frame( true ) == menu_step_t::wait && !start.pending( );
			const bool refused = !start.queue( "" ) && !start.queue( nullptr ) && !start.pending( );

			if( !start.queue( "sp_a1_intro4" ) )
				return false;

			// the map is still there for a frame, then the menu flickers once.
			const bool in_map  = start.frame( false ) == menu_step_t::wait;
			const bool flicker = start.frame( true ) == menu_step_t::wait && start.frame( false ) == menu_step_t::wait;
			const bool first   = start.frame( true ) == menu_step_t::wait;
			const bool started = start.frame( true ) == menu_step_t::start && !start.pending( ) &&
			                     std::strcmp( start.name( ), "sp_a1_intro4" ) == 0;
			const bool once = start.frame( true ) == menu_step_t::wait;

			// a newer start replaces the one that waits.
			const bool replaced = start.queue( "sp_a1_intro3" ) && start.queue( "sp_a1_intro5" ) &&
			                      start.frame( true ) == menu_step_t::wait &&
			                      start.frame( true ) == menu_step_t::start &&
			                      std::strcmp( start.name( ), "sp_a1_intro5" ) == 0;

			// the menu never comes.
			bool expired = start.queue( "sp_a1_intro4" );
			for( std::uint32_t frame = 1; expired && frame < MenuStart::max_wait_frames; ++frame )
				expired = start.frame( false ) == menu_step_t::wait;

			expired = expired && start.frame( false ) == menu_step_t::expired && !start.pending( );

			// cleared, nothing starts.
			const bool queued = start.queue( "sp_a1_intro4" );
			start.clear( );
			const bool cleared = queued && start.frame( true ) == menu_step_t::wait &&
			                     start.frame( true ) == menu_step_t::wait;

			return idle && refused && in_map && flicker && first && started && once && replaced && expired && cleared;
		}

		// a savestate that is asked for while the level still comes in leaves the threads on until it is in: the engine
		// asks once, right then, whether it may draw the level on two.
		bool test_engine_threads( ) {
			ConsoleCommandRegistry commands;
			sdk::ICvar* const      engine     = fake_cvar_t::start( );
			sdk::ConVar            queue_mode = fake_variable( "mat_queue_mode", 2.0f, 0 );
			fake_cvar_t::m_registered         = { &queue_mode };
			commands.connect( engine );

			EngineThreads threads;
			threads.connect( commands );
			const auto on = [ & ]( ) { return queue_mode.m_nValue == 2 && queue_mode.m_fValue == 2.0f && !threads.off( ); };

			// nothing to put back yet, and nothing to hold.
			threads.back_on( );
			threads.keep_off( );
			bool loads = on( );

			threads.go_idle( false );
			for( int frame = 0; frame < 10; ++frame )
				loads = loads && !threads.next_frame( false ) && on( );

			// in the level they get four frames, whatever sets the variable meanwhile.
			bool waits = true;
			for( int frame = 0; frame < 4; ++frame ) {
				waits               = waits && !threads.next_frame( true ) && queue_mode.m_nValue == 0;
				queue_mode.m_nValue = 1;
				threads.keep_off( );
				waits = waits && queue_mode.m_nValue == 0;
			}

			const bool idle = threads.nearly_idle( ) && threads.next_frame( true );
			threads.back_on( );
			const bool back = on( );

			// one that is asked for in the level has them off at once, for as many frames.
			threads.go_idle( true );
			bool at_once = queue_mode.m_nValue == 0;
			for( int frame = 0; frame < 3; ++frame )
				at_once = at_once && !threads.next_frame( true );

			at_once = at_once && threads.next_frame( true );
			threads.back_on( );

			fake_cvar_t::m_registered.clear( );
			return loads && waits && idle && back && at_once && on( );
		}

		void keep_told( void* context, const char*, const char* now ) {
			*static_cast< std::string* >( context ) = now;
		}

		// what a demo has of the engine's threads.
		std::string told( const EngineThreads& threads ) {
			Report      report;
			std::string text;

			report.start( &keep_told, &text );
			report.state( "threads", "now" );
			threads.report( report );
			report.finish( );

			return text;
		}

		// a demo says what the engine reads, not only that the threads were asked to be off. a variable that isn't there is
		// no 0.
		bool test_engine_threads_told( ) {
			ConsoleCommandRegistry commands;
			sdk::ICvar* const      engine = fake_cvar_t::start( );
			sdk::ConVar            queue  = fake_variable( "mat_queue_mode", 2.0f, 0 );
			sdk::ConVar            host   = fake_variable( "host_thread_mode", 1.0f, 0 );
			sdk::ConVar            sound  = fake_variable( "snd_mix_async", 1.0f, 0 );
			sdk::ConVar            net    = fake_variable( "net_queued_packet_thread", 1.0f, 0 );

			const std::string stays = "now threads_off=off mat_queue_mode=2 host_thread_mode=1 snd_mix_async=1 "
			                          "net_queued_packet_thread=1";

			// all four: before, while a savestate waits, and after it. their texts don't change.
			fake_cvar_t::m_registered = { &queue, &host, &sound, &net };
			commands.connect( engine );
			EngineThreads all;
			all.connect( commands );

			bool passed = told( all ) == stays;
			all.go_idle( true );
			passed = passed && told( all ) == "now threads_off=on mat_queue_mode=0 host_thread_mode=0 snd_mix_async=0 "
			                                  "net_queued_packet_thread=0";
			all.back_on( );
			passed = passed && told( all ) == stays;

			// without one of them, and without any.
			fake_cvar_t::m_registered = { &queue, &sound, &net };
			ConsoleCommandRegistry fewer;
			fewer.connect( engine );
			EngineThreads some;
			some.connect( fewer );
			some.go_idle( true );
			passed = passed && told( some ) == "now threads_off=on mat_queue_mode=0 host_thread_mode=missing snd_mix_async=0 "
			                                   "net_queued_packet_thread=0";
			some.back_on( );

			EngineThreads none;
			none.go_idle( true );
			passed = passed && told( none ) == "now threads_off=on mat_queue_mode=missing host_thread_mode=missing "
			                                   "snd_mix_async=missing net_queued_packet_thread=missing";

			fake_cvar_t::m_registered.clear( );
			return passed;
		}

		constexpr test_t tests[]{
		    { "bridge_layouts", test_bridge_layouts },
		    { "bridge_signatures", test_bridge_signatures },
		    { "ticks_from_seconds", test_ticks_from_seconds },
		    { "ticks_from_centiseconds", test_ticks_from_centiseconds },
		    { "cm_end_flags", test_cm_end_flags },
		    { "client_buttons", test_client_buttons },
		    { "cm_timer", test_cm_timer },
		    { "cm_timer_exit", test_cm_timer_exit },
		    { "cm_timer_after_exit", test_cm_timer_after_exit },
		    { "cm_timer_after_flags", test_cm_timer_after_flags },
		    { "cm_timer_reset", test_cm_timer_reset },
		    { "cm timer host load", test_cm_timer_host_load },
		    { "cm_timer_finish_ticks", test_cm_timer_finish_ticks },
		    { "level_tracker", test_level_tracker },
		    { "menu_start", test_menu_start },
		    { "crouch_fly_tracker", test_crouch_fly_tracker },
		    { "run_start_hold", test_run_start_hold },
		    { "batch_buttons", test_batch_buttons },
		    { "replace_commands", test_replace_commands },
		    { "held_buttons", test_held_buttons },
		    { "held_input_merge", test_held_input_merge },
		    { "button_call", test_button_call },
		    { "engine_threads", test_engine_threads },
		    { "engine_threads_told", test_engine_threads_told },
		};
	}

	const add_tests_t add{ tests };
}
