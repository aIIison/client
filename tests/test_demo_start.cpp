#include "blake3.h"
#include "boards/board_runs.h"
#include "config.h"
#include "demo_files/demo_carried.h"
#include "demo_files/demo_entities.h"
#include "demo_files/demo_lag.h"
#include "demo_files/demo_positions.h"
#include "demo_files/demo_reader.h"
#include "demo_files/demo_runner.h"
#include "demo_files/demo_signals.h"
#include "demo_files/demo_usercmds.h"
#include "demos/demo_commands.h"
#include "demos/demo_signature.h"
#include "demos/demo_stamps.h"
#include "demos/demo_start.h"
#include "demos/demo_timing.h"
#include "demos/demo_values.h"
#include "demos/demos.h"
#include "demos/engine_demo_recorder.h"
#include "demos/stamp_summary.h"
#include "demos/watched_run.h"
#include "fake_game/fake_demo_player.h"
#include "fake_game/test_client.h"
#include "private_member.h"
#include "run/rules.h"
#include "settings/settings_model.h"
#include "store.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ticks.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		// where the run starts on a demo's ticks, from the run's timer and the server's ticks.
		bool run_start_tick_found( ) {
			// the timer, and the server's ticks beside the demo's.
			const float                                interval = default_interval_per_tick;
			const std::vector< demos::runner_state_t > timer{ { 100, 4.0f / 60.0f, false, true },
			                                                  { 102, 6.0f / 60.0f, false, true },
			                                                  { 129, 33.0f / 60.0f, false, true } };
			std::vector< demos::server_tick_t >        ticks;

			for( std::int32_t tick = 0; tick < 30; ++tick )
				ticks.push_back( { tick, tick + 100, 0 } );

			// the server's ticks start after the timer's (a single player demo's
			// first packets open with sounds), or before it; a restart counts
			// from the last start; without a timer or ticks after it, none.
			std::int32_t start{ };
			const bool   before = demos::run_start_tick( timer, ticks, interval, start ) && start == -4;
			const bool   later  = demos::run_start_tick( timer, { { 40, 150, 0 }, { 42, 152, 0 } }, interval, start ) &&
			                   start == -14;
			const bool inside = demos::run_start_tick( timer,
			                                           { { 0, 50, 0 }, { 2, 52, 0 }, { 46, 96, 0 }, { 48, 98, 0 } },
			                                           interval, start ) &&
			                    start == 46;
			const bool restart =
			    demos::run_start_tick( { { 100, 4.0f / 60.0f, false, true }, { 120, 1.0f / 60.0f, false, true } },
			                           ticks, interval, start ) &&
			    start == 19;
			const bool none = !demos::run_start_tick( { { 100, -1.0f, false, true } }, ticks, interval, start ) &&
			                  !demos::run_start_tick( timer, { { 0, 20, 0 } }, interval, start );

			if( !( before && later && inside && restart && none ) )
				std::printf( "    run start: before %d later %d inside %d restart %d none %d\n", before, later, inside,
				             restart, none );

			return before && later && inside && restart && none;
		}

		// the player walks 10 units a tick from x 5 for 30 ticks.
		std::vector< demos::demo_position_t > walked_positions( ) {
			std::vector< demos::demo_position_t > positions;

			for( std::int32_t tick = 0; tick < 30; ++tick )
				positions.push_back( { tick, { static_cast< float >( tick ) * 10.0f + 5.0f, 0.0f, 0.0f } } );

			return positions;
		}

		// positions placed from the run's start find its splits.
		bool run_positions_split( ) {
			// in the Door zone (x 90 to 110) from the demo's tick 9, Exit (190 to 210) from 19; the run starts at -4.
			const std::vector< demos::demo_position_t > positions = walked_positions( );
			std::vector< demos::demo_position_t >       placed    = positions;
			demos::keep_run_from( placed, -4 );
			const bool kept = placed.size( ) == 31 && placed.front( ).m_tick == -4 &&
			                  placed.front( ).m_origin.m_x == 5.0f && placed[ 1 ].m_tick == 0;

			// replay the zones over them.
			const TempFolder        folder{ "demos_run_start" };
			const std::string       root = folder.path( );
			triggers::trigger_set_t set;
			std::string             error;

			if( !write_walk_set( root.c_str( ), "sp_a1_intro3" ) ||
			    !triggers::load_for_map( root.c_str( ), "sp_a1_intro3", set, error ) )
				return false;

			std::vector< triggers::replay_point_t > points;

			for( const demos::demo_position_t& position : placed )
				points.push_back( { position.m_tick, position.m_origin } );

			split_t           splits[ 4 ]{ };
			const std::size_t count = triggers::replay_splits( set, timer::cm_category,
			                                                   { points.data( ), points.size( ) }, splits, 4 );
			const bool        zones = count == 2 && std::strcmp( splits[ 0 ].m_name, "Door" ) == 0 &&
			                   splits[ 0 ].m_ticks == 13 && splits[ 1 ].m_ticks == 23;

			if( !( kept && zones ) )
				std::printf( "    run start: kept %d zones %d (%u: %d %d)\n", kept, zones,
				             static_cast< unsigned >( count ), splits[ 0 ].m_ticks, splits[ 1 ].m_ticks );

			return kept && zones;
		}

		// positions before the run's start are dropped, and a demo without the timer is placed by the run's time.
		bool run_positions_trimmed( ) {
			const std::vector< demos::demo_position_t > positions = walked_positions( );

			// one starting later than its run's start loses what came before.
			std::vector< demos::demo_position_t > trimmed = positions;
			demos::keep_run_from( trimmed, 5 );
			std::vector< demos::demo_position_t > after = positions;
			demos::keep_run_from( after, 40 );
			const bool cut = trimmed.size( ) == 25 && trimmed.front( ).m_tick == 5 && trimmed[ 1 ].m_tick == 6 &&
			                 after.size( ) == 30 && after.front( ).m_tick == 0;

			// a demo without the timer is placed by the run's time: walking_demo
			// ends at 29, so 40 ticks start 11 before its first.
			const TempFolder                      folder{ "demos_run_trim" };
			const std::string                     root = folder.path( );
			const std::string                     file = root + "/walk.dem";
			std::vector< demos::demo_position_t > read;
			const bool                            untimed = write_file( file, walking_demo( "sp_a1_intro3" ) ) &&
			                     demos::read_run_positions_file( file, true, 40, read ) && read.size( ) == 31 &&
			                     read.front( ).m_tick == -11 &&
			                     demos::read_run_positions_file( file, true, no_time, read ) && read.size( ) == 30 &&
			                     read.front( ).m_tick == 0 &&
			                     !demos::read_run_positions_file( root + "/missing.dem", true, 40, read ) &&
			                     read.empty( );

			if( !( cut && untimed ) )
				std::printf( "    run start: cut %d untimed %d\n", cut, untimed );

			return cut && untimed;
		}

		// a single player run's splits count from its timer's start, placed on the demo's ticks by server ticks.
		// the timer started 4 ticks before the first (as Propulsion Intro's #1 run), so a zone reached at demo
		// tick 9 is run tick 13.
		bool test_run_start( ) {
			return run_start_tick_found( ) && run_positions_split( ) && run_positions_trimmed( );
		}

		// the first packet after the sync tick whose tick is above 0;
		// sign-on frames, packets before the sync and tick 0 don't count.
		bool test_first_packet_tick( ) {
			std::vector< std::uint8_t > bytes = demo_bytes( "sp_a1_intro3", 30 );
			add_packet( bytes, sdk::dem_signon, 0, { }, 8 );
			add_packet( bytes, sdk::dem_packet, 4, { }, 0 );  // before the sync tick
			add_frame( bytes, sdk::dem_synctick, 0 );
			add_packet( bytes, sdk::dem_packet, 0, { }, 0 );
			add_frame( bytes, sdk::dem_consolecmd, 1 );
			add_int( bytes, 4 );
			bytes.insert( bytes.end( ), { 'j', 'u', 'm', 0 } );
			add_packet( bytes, sdk::dem_packet, 3, { }, 0 );
			add_packet( bytes, sdk::dem_packet, 5, { }, 0 );

			std::int32_t tick{ };
			const bool   found = demos::first_packet_tick( bytes.data( ), bytes.size( ), tick ) && tick == 3;

			std::vector< std::uint8_t > none = demo_bytes( "sp_a1_intro3", 30 );
			add_frame( none, sdk::dem_synctick, 0 );
			add_packet( none, sdk::dem_packet, 0, { }, 0 );
			const bool missing = !demos::first_packet_tick( none.data( ), none.size( ), tick ) && tick == -1 &&
			                     !demos::first_packet_tick( nullptr, 0, tick );

			return found && missing;
		}

		// one frame of the fix: playing (with the tick), or not.
		demos::start_action_t fix_frame( demos::start_fix_t& fix, bool playing, std::int32_t tick,
		                                 bool skipping = false, bool loading = false ) {
			return demos::start_fix_step( fix, { playing, loading, skipping, tick } );
		}

		// the demo loads, plays its first ticks, asks for the skip back at
		// first + 3, and reloads: the fix's way to its parity check.
		bool fix_to_check( demos::start_fix_t& fix, std::int32_t first ) {
			// load.
			using action_t = demos::start_action_t;
			demos::begin_start_fix( fix, first );
			if( !( fix_frame( fix, false, 0, false, true ) == action_t::none &&
			       fix_frame( fix, false, 0 ) == action_t::none ) )
				return false;

			// play up to first + 3, where it asks for the skip.

			for( std::int32_t tick = 0; tick < first + 3; ++tick )
				if( fix_frame( fix, true, tick ) != action_t::none )
					return false;

			if( !( fix_frame( fix, true, first + 3 ) == action_t::skip &&
			       fix.m_phase == demos::start_phase_t::skipping ) )
				return false;

			// the command runs next frame; then the reload.
			if( !( fix_frame( fix, true, first + 4 ) == action_t::none &&
			       fix_frame( fix, false, 0 ) == action_t::none &&
			       fix_frame( fix, false, 0, false, true ) == action_t::none &&
			       fix.m_phase == demos::start_phase_t::settling ) )
				return false;

			// skipping to tick 1 holds the check.
			return fix_frame( fix, true, 0, true ) == action_t::none &&
			       fix.m_phase == demos::start_phase_t::settling;
		}

		// do frames of a demo paused at tick 1 do nothing for one short of this count?
		bool stays_still( demos::start_fix_t& fix, std::uint32_t from, std::uint32_t to, std::int32_t tick ) {
			bool still = true;

			for( std::uint32_t frame = from; frame < to; ++frame )
				still = still && fix_frame( fix, true, tick ) == demos::start_action_t::none;

			return still;
		}

		// a start on either parity, and what a held tick does.
		bool fix_holds_parity( ) {
			using action_t = demos::start_action_t;
			demos::start_fix_t fix{ };
			const bool         off = fix_frame( fix, true, 5 ) == action_t::none;

			bool held = fix_to_check( fix, 2 ) && fix_frame( fix, true, 2 ) == action_t::hold &&
			            fix.m_phase == demos::start_phase_t::aligning;

			// two ticks a frame keep the parity; the held tick flips it.
			held = held && fix_frame( fix, true, 2 ) == action_t::none && fix_frame( fix, true, 4 ) == action_t::none &&
			       fix_frame( fix, true, 5 ) == action_t::finish && fix.m_phase == demos::start_phase_t::playing &&
			       fix_frame( fix, true, 6 ) == action_t::none;

			const bool aligned = fix_to_check( fix, 2 ) && fix_frame( fix, true, 3 ) == action_t::finish;
			const bool odd     = fix_to_check( fix, 7 ) && fix_frame( fix, true, 1 ) == action_t::hold &&
			                 fix_frame( fix, true, 2 ) == action_t::finish;
			const bool odd_holds = fix_to_check( fix, 7 ) && fix_frame( fix, true, 4 ) == action_t::finish;

			if( !( off && held && aligned && odd && odd_holds ) )
				std::printf( "  off=%d held=%d aligned=%d odd=%d odd_holds=%d\n", off, held, aligned, odd, odd_holds );

			return off && held && aligned && odd && odd_holds;
		}

		// a paused demo, and one that never shows the held tick.
		bool fix_gives_up( ) {
			using action_t = demos::start_action_t;
			demos::start_fix_t fix{ };

			// a demo paused before its third tick still gets its skip back;
			// one paused while held is left as it is.
			demos::begin_start_fix( fix, 1 );
			bool paused = stays_still( fix, 0, demos::start_still_frames, 1 );
			paused      = paused && fix_frame( fix, true, 1 ) == action_t::skip;
			bool still  = fix_to_check( fix, 1 ) && fix_frame( fix, true, 1 ) == action_t::hold;
			still       = still && stays_still( fix, 1, demos::start_still_frames, 1 );
			still       = still && fix_frame( fix, true, 1 ) == action_t::finish;

			// frames that each run an even number of ticks never show
			// the held tick: after start_hold_frames the fix lets go.
			bool even = fix_to_check( fix, 2 ) && fix_frame( fix, true, 20 ) == action_t::hold;

			for( std::uint32_t frame = 1; frame < demos::start_hold_frames; ++frame )
				even = even && fix_frame( fix, true, 20 + static_cast< std::int32_t >( frame ) * 12 ) == action_t::none;

			even = even &&
			       fix_frame( fix, true, 20 + static_cast< std::int32_t >( demos::start_hold_frames ) * 12 ) ==
			           action_t::unaligned &&
			       fix.m_phase == demos::start_phase_t::playing && fix_frame( fix, true, 1000 ) == action_t::none;

			if( !( paused && still && even ) )
				std::printf( "  paused=%d still=%d even=%d\n", paused, still, even );

			return paused && still && even;
		}

		// a start on the first packet's parity holds sv_alternateticks
		// for one tick; one on the other parity is aligned already. even and
		// odd first ticks alike.
		bool test_start_fix_parity( ) {
			return fix_holds_parity( ) && fix_gives_up( );
		}

		// a demo stopped during the fix: held, sv_alternateticks goes
		// back at once and the fix ends after the gap; a demo that never
		// plays ends it after the longer wait; loading frames don't count.
		bool test_start_fix_stop( ) {
			using action_t = demos::start_action_t;
			demos::start_fix_t fix{ };
			bool               held = fix_to_check( fix, 2 ) && fix_frame( fix, true, 2 ) == action_t::hold &&
			            fix_frame( fix, false, 0 ) == action_t::release;

			for( std::uint32_t frame = 1; frame < demos::start_gap_frames; ++frame )
				held = held && fix_frame( fix, false, 0 ) == action_t::none &&
				       fix_frame( fix, false, 0, false, true ) == action_t::none;

			held = held && fix_frame( fix, false, 0 ) == action_t::abandon && fix.m_phase == demos::start_phase_t::off;

			demos::begin_start_fix( fix, 2 );
			bool never = true;

			for( std::uint32_t frame = 0; frame < demos::start_wait_frames; ++frame )
				never = never && fix_frame( fix, false, 0 ) == action_t::none;

			never = never && fix_frame( fix, false, 0 ) == action_t::abandon;

			// stopped while waiting for its third tick.
			demos::begin_start_fix( fix, 2 );
			bool early = fix_frame( fix, true, 1 ) == action_t::none;

			for( std::uint32_t frame = 0; frame < demos::start_gap_frames; ++frame )
				early = early && fix_frame( fix, false, 0 ) == action_t::none;

			early = early && fix_frame( fix, false, 0 ) == action_t::abandon;

			if( !( held && never && early ) )
				std::printf( "  held=%d never=%d early=%d\n", held, never, early );

			return held && never && early;
		}

		// a seek before the skip back takes its place (a seek ahead skips, one back reloads).
		bool seek_replaces_skip( ) {
			using action_t = demos::start_action_t;
			demos::start_fix_t fix{ };
			demos::begin_start_fix( fix, 2 );
			const bool ahead = fix_frame( fix, true, 1 ) == action_t::none &&
			                   fix_frame( fix, true, 1, true ) == action_t::none &&
			                   fix.m_phase == demos::start_phase_t::settling &&
			                   fix_frame( fix, true, 400, true ) == action_t::none &&
			                   fix_frame( fix, true, 401 ) == action_t::finish;

			demos::begin_start_fix( fix, 2 );
			const bool back = fix_frame( fix, true, 1 ) == action_t::none &&
			                  fix_frame( fix, false, 0, false, true ) == action_t::none &&
			                  fix.m_phase == demos::start_phase_t::settling &&
			                  fix_frame( fix, true, 0, true ) == action_t::none &&
			                  fix_frame( fix, true, 0 ) == action_t::hold;

			if( !( ahead && back ) )
				std::printf( "  ahead=%d back=%d\n", ahead, back );

			return ahead && back;
		}

		// a seek while held releases, and the parity is checked again where it lands.
		bool seek_releases_hold( ) {
			using action_t = demos::start_action_t;
			demos::start_fix_t fix{ };

			// a seek ahead while held.
			bool held = fix_to_check( fix, 2 ) && fix_frame( fix, true, 2 ) == action_t::hold &&
			            fix_frame( fix, true, 2, true ) == action_t::release &&
			            fix.m_phase == demos::start_phase_t::settling &&
			            fix_frame( fix, true, 600, true ) == action_t::none &&
			            fix_frame( fix, true, 600 ) == action_t::hold &&
			            fix_frame( fix, true, 601 ) == action_t::finish;

			// a seek back while held: the reload releases.
			held = held && fix_to_check( fix, 2 ) && fix_frame( fix, true, 4 ) == action_t::hold &&
			       fix_frame( fix, false, 0, false, true ) == action_t::release &&
			       fix_frame( fix, true, 10 ) == action_t::hold;

			if( !held )
				std::printf( "  held=%d\n", held );

			return held;
		}

		// a fix whose demo has started: aligned at tick 3, playing.
		bool start_aligned( demos::start_fix_t& fix ) {
			using action_t = demos::start_action_t;

			return fix_to_check( fix, 2 ) && fix_frame( fix, true, 3 ) == action_t::finish &&
			       fix_frame( fix, true, 5 ) == action_t::none;
		}

		// seeks of a started demo: aligned landings hold nothing, others hold in pairs.
		bool seek_after_start( ) {
			using action_t = demos::start_action_t;
			demos::start_fix_t fix{ };

			// landing aligned holds nothing; landing on the other tick holds once the demo runs on.
			bool later = start_aligned( fix ) && fix_frame( fix, true, 5, true ) == action_t::none &&
			             fix_frame( fix, true, 301 ) == action_t::none && fix_frame( fix, true, 303 ) == action_t::none;
			later = later && fix_frame( fix, true, 600 ) == action_t::none &&
			        fix_frame( fix, true, 600 ) == action_t::none && fix_frame( fix, true, 602 ) == action_t::hold &&
			        fix_frame( fix, true, 604 ) == action_t::none && fix_frame( fix, true, 605 ) == action_t::release &&
			        fix_frame( fix, true, 607 ) == action_t::realigned;

			// back: the demo loads again. a hold that lasted two ticks changed
			// nothing, so the next one lets go after two frames.
			later = later && fix_frame( fix, false, 0, false, true ) == action_t::none &&
			        fix_frame( fix, true, 40 ) == action_t::none && fix_frame( fix, true, 42 ) == action_t::hold &&
			        fix_frame( fix, true, 43 ) == action_t::release && fix_frame( fix, true, 44 ) == action_t::none &&
			        fix_frame( fix, true, 46 ) == action_t::hold && fix_frame( fix, true, 46 ) == action_t::none &&
			        fix_frame( fix, true, 48 ) == action_t::release && fix_frame( fix, true, 49 ) == action_t::none &&
			        fix_frame( fix, true, 51 ) == action_t::realigned;

			// another seek while held lets go and checks again; one that never helps gives up.
			later = later && fix_frame( fix, true, 100 ) == action_t::none &&
			        fix_frame( fix, true, 102 ) == action_t::hold &&
			        fix_frame( fix, true, 102, true ) == action_t::release;
			std::size_t tries = 0;

			for( std::int32_t tick = 200; tick < 1600; tick += 2 )
				tries += fix_frame( fix, true, tick ) == action_t::hold ? 1 : 0;

			later = later && tries == demos::start_tries && fix.m_phase == demos::start_phase_t::playing;

			if( !later )
				std::printf( "  later=%d\n", later );

			return later;
		}

		// pausing or stopping a started demo.
		bool paused_or_stopped_after_start( ) {
			using action_t = demos::start_action_t;
			demos::start_fix_t fix{ };

			// paused: frame steps and any wait hold nothing until it runs on.
			bool paused = start_aligned( fix );
			for( std::int32_t step = 6; step < 11; ++step ) {
				for( std::uint32_t wait = 0; wait < 2 * demos::start_still_frames; ++wait )
					paused = paused && fix_frame( fix, true, step ) == action_t::none;
			}

			paused = paused && fix_frame( fix, true, 12 ) == action_t::hold;

			// paused while held: normal ticks until it runs on again.
			for( std::uint32_t wait = 1; wait < demos::start_still_frames; ++wait )
				paused = paused && fix_frame( fix, true, 12 ) == action_t::none;

			paused = paused && fix_frame( fix, true, 12 ) == action_t::release &&
			         fix_frame( fix, true, 12 ) == action_t::none && fix_frame( fix, true, 14 ) == action_t::hold;

			// stopped: nothing left to watch.
			bool stopped = start_aligned( fix );
			for( std::uint32_t frame = 0; frame <= demos::start_gap_frames; ++frame )
				stopped = stopped && fix_frame( fix, false, 0 ) == action_t::none;

			stopped = stopped && fix.m_phase == demos::start_phase_t::off;

			if( !( paused && stopped ) )
				std::printf( "  paused=%d stopped=%d\n", paused, stopped );

			return paused && stopped;
		}

		// a seek before the skip back takes its place, one while held releases, and a started
		// demo's seeks, pauses and stop are followed.
		bool test_start_fix_seek( ) {
			return seek_replaces_skip( ) && seek_releases_hold( ) && seek_after_start( ) &&
			       paused_or_stopped_after_start( );
		}

		// a jump in a demo that plays its ticks in pairs lands on the
		// first packet tick's parity, rounded in its direction and kept inside
		// the demo; without pairs only the demo's bounds count.
		bool test_aligned_tick( ) {
			const bool parity = demos::aligned_parity( 2 ) == 0 && demos::aligned_parity( 3 ) == 1 &&
			                    demos::aligned_parity( 0 ) == 0;

			// no pairs: the target, inside the demo (total 0: no end known).
			const bool any = demos::aligned_tick( 301, 1, -1, 600 ) == 301 &&
			                 demos::aligned_tick( 301, -1, -1, 600 ) == 301 &&
			                 demos::aligned_tick( -5, -1, -1, 600 ) == 0 &&
			                 demos::aligned_tick( 700, 1, -1, 600 ) == 600 &&
			                 demos::aligned_tick( 9000, 1, -1, 0 ) == 9000;

			// even ticks: forward up, back (or nowhere) down; one already on it stays.
			const bool even = demos::aligned_tick( 301, 1, 0, 600 ) == 302 &&
			                  demos::aligned_tick( 301, -1, 0, 600 ) == 300 &&
			                  demos::aligned_tick( 301, 0, 0, 600 ) == 300 &&
			                  demos::aligned_tick( 300, 1, 0, 600 ) == 300 &&
			                  demos::aligned_tick( 300, -1, 0, 600 ) == 300;

			// odd ticks the same way round.
			const bool odd = demos::aligned_tick( 300, 1, 1, 600 ) == 301 &&
			                 demos::aligned_tick( 300, -1, 1, 600 ) == 299 &&
			                 demos::aligned_tick( 301, 1, 1, 600 ) == 301;

			// the start: back to 0 on odd ticks is 1; before it, the same.
			const bool start = demos::aligned_tick( 0, -1, 0, 600 ) == 0 && demos::aligned_tick( 0, -1, 1, 600 ) == 1 &&
			                   demos::aligned_tick( -40, -1, 1, 600 ) == 1 &&
			                   demos::aligned_tick( -40, -1, 0, 600 ) == 0;

			// the end: forward past it is the last tick of the parity inside.
			const bool end = demos::aligned_tick( 600, 1, 1, 600 ) == 599 &&
			                 demos::aligned_tick( 900, 1, 1, 600 ) == 599 &&
			                 demos::aligned_tick( 601, 1, 0, 601 ) == 600 &&
			                 demos::aligned_tick( 600, 1, 0, 600 ) == 600 && demos::aligned_tick( 5, 1, 1, 0 ) == 5 &&
			                 demos::aligned_tick( 0, 1, 1, 0 ) == 1;
			if( !( parity && any && even && odd && start && end ) )
				std::printf( "  parity=%d any=%d even=%d odd=%d start=%d end=%d\n", parity, any, even, odd, start,
				             end );

			return parity && any && even && odd && start && end;
		}

		// the demo that counts as started, and its tick on that frame: the watched run has both.
		std::string demos::WatchedRun::* g_started_path{ };
		std::int32_t demos::WatchedRun::* g_started_tick{ };

		struct started_demo_t {
			std::string&  m_path;
			std::int32_t& m_tick;

			void forget( ) {
				m_path.clear( );
				m_tick = -1;
			}
		};

		// a 30 tick demo of the map, one of the player's own; its path, empty when it can't be written.
		std::string write_started_demo( const TempFolder& folder, const char* map ) {
			std::vector< std::uint8_t > bytes = demo_bytes( map, 30 );
			add_frame( bytes, sdk::dem_synctick, 0 );

			for( std::int32_t tick = 2; tick < 30; ++tick )
				add_packet( bytes, sdk::dem_packet, tick, { }, 0 );

			const std::string demos = ( std::filesystem::u8path( folder.path( ) ) / "demos" ).u8string( );
			const std::string path  = demos + "/" + map + ".dem";

			return put_file( path, std::string( bytes.begin( ), bytes.end( ) ) ) ? path : std::string( );
		}

		// the start fix in a game that runs its ticks in pairs, and the player's own demos it plays.
		struct demo_start_rig_t {
			TempFolder        m_folder{ "demo_start" };
			std::string       m_single{ write_started_demo( m_folder, "sp_a1_intro3" ) };
			std::string       m_coop{ write_started_demo( m_folder, "mp_coop_doors" ) };
			TestClient        m_client;
			FakeGame&         m_game{ m_client.game( ) };
			FakeDemoPlayer    m_player{ m_game };
			demos::DemoStart& m_start{ m_client.get< demos::DemoStart >( ) };
			started_demo_t    m_started{ m_client.get< demos::WatchedRun >( ).*g_started_path,
                                      m_client.get< demos::WatchedRun >( ).*g_started_tick };

			bool install( ) {
				m_client.set_user_data( m_folder.path( ) );
				set_alternate( "1" );
				m_started.forget( );

				return !m_single.empty( ) && !m_coop.empty( ) &&
				       m_client.start< demos::EngineDemoRecorder, demos::Demos, demos::DemoStart, timer::Timer,
				                       demos::WatchedRun >( );
			}

			// one frame: the demo playing at tick, not playing, or loading.
			void play( bool playing, std::int32_t tick, bool loading = false ) {
				m_game.m_state.m_demo_playback = playing;
				m_game.m_state.m_loading       = loading;
				m_player.m_tick                = tick;
				m_client.frame( );
			}

			// plays the single player demo until the fix holds its tick at 2.
			void play_to_hold( ) {
				m_start.play( m_single.c_str( ) );
				play( true, 9 );
				play( false, 0, true );
				play( true, 2 );
			}

			// sv_alternateticks, once the console ran the lines it got.
			const std::string& alternate( ) {
				m_game.run_commands( );
				return m_game.m_variables[ "sv_alternateticks" ];
			}

			void set_alternate( const char* value ) {
				alternate( );
				m_game.m_variables[ "sv_alternateticks" ] = value;
			}
		};

		// a demo's start: commands held, the skip back, one tick without pairs, then started.
		bool start_aligns( demo_start_rig_t& rig ) {
			demos::DemoStart&  start   = rig.m_start;
			FakeDemoPlayer&    player  = rig.m_player;
			started_demo_t&    started = rig.m_started;
			const std::string& single  = rig.m_single;
			const auto         play    = [ & ]( bool playing, std::int32_t tick, bool loading = false ) {
                rig.play( playing, tick, loading );
			};

			// play: held until the demo runs, then the skip back.
			start.play( single.c_str( ) );
			bool aligned = start.starting( ) && player.blocked( ) && rig.m_game.m_commands.empty( ) && started.m_tick == -1;
			play( false, 0, true );
			play( true, 3 );
			play( true, 5 );
			aligned = aligned && rig.m_game.m_commands.size( ) == 1 &&
			          rig.m_game.m_commands[ 0 ] == "demo_resume; demo_gototick 1";

			// after the reload, sv_alternateticks 0 until the next tick.
			play( true, 7 );
			play( false, 0, true );
			player.m_skipping = true;
			play( true, 0 );
			player.m_skipping = false;
			play( true, 2 );
			aligned = aligned && rig.m_game.m_commands.size( ) == 2 && rig.m_game.m_commands[ 1 ] == "sv_alternateticks 0" &&
			          player.blocked( ) && start.starting( );
			play( true, 3 );
			aligned = aligned && rig.m_game.m_commands.size( ) == 3 && rig.m_game.m_commands[ 2 ] == "sv_alternateticks 1" &&
			          !player.blocked( ) && !start.starting( ) && started.m_path == single && started.m_tick == 3;

			// its jumps aim at the first packet tick's parity (2: even).
			aligned = aligned && start.seek_parity( ) == 0;

			if( !aligned )
				std::printf( "  aligned=%d\n", aligned );

			return aligned;
		}

		// a jump holds from the moment it's asked for until the demo
		// runs on from its target onto an aligned tick, a tick a frame.
		bool jumps_hold( demo_start_rig_t& rig ) {
			demos::DemoStart&     start   = rig.m_start;
			FakeDemoPlayer&       player  = rig.m_player;
			const started_demo_t& started = rig.m_started;
			const auto            play    = [ & ]( bool playing, std::int32_t tick, bool loading = false ) {
                rig.play( playing, tick, loading );
			};

			// a jump the engine reaches.
			start.jump( 300 );
			bool jumped = rig.alternate( ) == "0" && player.blocked( ) && !start.starting( );
			play( true, 5 );    // the command acts a frame late
			play( true, 300 );  // there, by the skip
			play( true, 301 );  // one tick on: aligned, still held
			jumped = jumped && rig.alternate( ) == "0";
			play( true, 302 );  // one more onto the wrong tick: the next is aligned
			jumped = jumped && rig.alternate( ) == "1" && !player.blocked( ) && started.m_tick == 3;

			// landed on the wrong parity, then paused: held until it runs on.
			start.jump( 400 );
			play( true, 400 );
			play( true, 400 );
			play( true, 400 );
			jumped = jumped && rig.alternate( ) == "0";
			play( true, 401 );
			play( true, 402 );
			jumped = jumped && rig.alternate( ) == "1" && !player.blocked( );

			// a jump that never gets there lets go after start_hold_frames.
			start.jump( 900 );

			for( std::uint32_t index = 0; index <= demos::start_hold_frames; ++index )
				play( true, 405 + static_cast< std::int32_t >( index ) * 2 );

			jumped = jumped && rig.alternate( ) == "1" && !player.blocked( ) && started.m_tick == 3;
			play( false, 0, true );

			if( !jumped )
				std::printf( "  jumped=%d\n", jumped );

			return jumped;
		}

		// seeks hold the same way, and a stop while held puts the value back.
		bool seeks_and_stops( demo_start_rig_t& rig ) {
			demos::DemoStart&  start   = rig.m_start;
			FakeDemoPlayer&    player  = rig.m_player;
			started_demo_t&    started = rig.m_started;
			const std::string& single  = rig.m_single;
			const auto         play    = [ & ]( bool playing, std::int32_t tick, bool loading = false ) {
                rig.play( playing, tick, loading );
			};

			// a seek lands on the other tick: the same hold, the demo's
			// commands with it, and it doesn't start again.
			started.forget( );
			play( true, 110 );
			play( true, 112 );
			bool sought = rig.alternate( ) == "0" && player.blocked( ) && !start.starting( );
			play( true, 113 );
			sought = sought && rig.alternate( ) == "1" && !player.blocked( ) && started.m_tick == -1;

			// stopped while held after a seek: back to the value it had.
			play( false, 0, true );
			play( true, 10 );
			play( true, 12 );
			sought = sought && rig.alternate( ) == "0";
			play( false, 0 );
			sought = sought && rig.alternate( ) == "1" && !player.blocked( );

			// stopped while held: back to the value it had.
			started.forget( );
			rig.set_alternate( "2" );
			start.play( single.c_str( ) );
			play( true, 9 );
			play( false, 0, true );
			play( true, 2 );
			bool stopped = rig.alternate( ) == "0";

			for( std::uint32_t index = 0; index <= demos::start_gap_frames; ++index )
				play( false, 0 );

			stopped = stopped && rig.alternate( ) == "2" && !player.blocked( ) && !start.starting( ) &&
			          started.m_tick == -1;

			if( !( sought && stopped ) )
				std::printf( "  sought=%d stopped=%d\n", sought, stopped );

			return sought && stopped;
		}

		// a fix that never aligns lets go; another demo, no tick pairs and removing end one too.
		bool fix_lets_go( demo_start_rig_t& rig ) {
			demos::DemoStart&  start   = rig.m_start;
			FakeDemoPlayer&    player  = rig.m_player;
			started_demo_t&    started = rig.m_started;
			const std::string& single  = rig.m_single;
			const std::string& coop    = rig.m_coop;
			const auto         play    = [ & ]( bool playing, std::int32_t tick, bool loading = false ) {
                rig.play( playing, tick, loading );
			};

			// held while every frame runs an even number of ticks: let
			// go after start_hold_frames, started unaligned at its tick.
			started.forget( );
			rig.set_alternate( "1" );
			start.play( single.c_str( ) );
			play( true, 9 );
			play( false, 0, true );
			play( true, 20 );
			bool unaligned = rig.alternate( ) == "0" && start.starting( );

			for( std::uint32_t index = 1; index <= demos::start_hold_frames; ++index )
				play( true, 20 + static_cast< std::int32_t >( index ) * 12 );

			unaligned = unaligned && rig.alternate( ) == "1" && !player.blocked( ) && !start.starting( ) &&
			            started.m_path == single &&
			            started.m_tick == 20 + static_cast< std::int32_t >( demos::start_hold_frames ) * 12;
			rig.set_alternate( "2" );

			// another demo while held: the first one's fix ends first.
			start.play( single.c_str( ) );
			play( true, 9 );
			play( false, 0, true );
			play( true, 4 );
			bool replaced = rig.alternate( ) == "0";
			start.play( coop.c_str( ) );
			replaced = replaced && rig.alternate( ) == "2" && !player.blocked( ) && !start.starting( ) &&
			           started.m_path == coop && started.m_tick == 0;

			// no tick pairs: started at once. a removed fix lets go too.
			rig.set_alternate( "0" );
			start.play( single.c_str( ) );
			const bool pairless = !start.starting( ) && started.m_path == single && started.m_tick == 0 &&
			                      start.seek_parity( ) == -1;
			rig.set_alternate( "1" );
			start.play( single.c_str( ) );
			play( true, 9 );
			play( false, 0, true );
			play( true, 2 );
			rig.m_client.stop( );
			const bool removed = rig.alternate( ) == "1" && !player.blocked( );

			if( !( unaligned && replaced && pairless && removed ) )
				std::printf( "  unaligned=%d replaced=%d pairless=%d removed=%d commands=%u\n", unaligned, replaced,
				             pairless, removed, static_cast< unsigned >( rig.m_game.m_commands.size( ) ) );

			return unaligned && replaced && pairless && removed;
		}

		// the fix through frames: commands held, the skip back, sv_alternateticks 0 for a tick, then started
		// once aligned. stopped mid-fix it goes back; a coop demo or a game without tick pairs starts at once.
		bool test_demo_start( ) {
			demo_start_rig_t rig;

			if( !rig.install( ) )
				return false;

			// each part goes on from where the last left the fix.
			return start_aligns( rig ) && jumps_hold( rig ) && seeks_and_stops( rig ) && fix_lets_go( rig );
		}

		constexpr test_t tests[]{
		    { "demos run start", test_run_start },
		    { "demos first packet tick", test_first_packet_tick },
		    { "demos start fix parity", test_start_fix_parity },
		    { "demos start fix stop", test_start_fix_stop },
		    { "demos start fix seek", test_start_fix_seek },
		    { "demos aligned jump ticks", test_aligned_tick },
		    { "demos start", test_demo_start },
		};
	}

	template struct private_member_t< g_started_path, &demos::WatchedRun::m_path >;
	template struct private_member_t< g_started_tick, &demos::WatchedRun::m_shift >;

	// demo start tests go here, in this file only.
	const add_tests_t add{ tests };
}
