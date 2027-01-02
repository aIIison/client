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
#include "demo_support.h"
#include "demos/demo_commands.h"
#include "demos/demo_signature.h"
#include "demos/demo_stamps.h"
#include "demos/demo_start.h"
#include "demos/demo_timing.h"
#include "demos/demo_values.h"
#include "demos/demos.h"
#include "demos/stamp_summary.h"
#include "demos/watched_run.h"
#include "events.h"
#include "run/rules.h"
#include "settings/settings_model.h"
#include "store.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "timer_test_support.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace p2sr::tests {
	namespace {
		namespace fs = std::filesystem;

		// the engine side of playback: each call is a frame of the demo at a tick.
		struct demo_playback_t {
			Events&       m_events;
			game_state_t  m_state{ };
			std::uint64_t m_frame{ };

			void start( const char* map ) {
				m_state.m_interval_per_tick = default_interval_per_tick;
				m_state.m_demo_playback     = true;
				std::snprintf( m_state.m_map, sizeof( m_state.m_map ), "%s", map );
			}

			void play( std::int32_t tick ) {
				m_state.m_tick = tick;
				m_events.dispatch( frame_event_t{ ++m_frame, 0.016f, &m_state } );
			}
		};

		// indexes file as an attempt of 40 ticks on the map, and opens the store again.
		bool index_walk_demo( Store& store, const std::string& user_data, const std::string& file,
		                      const char* map = "sp_a1_intro3" ) {
			demo_t indexed{ };
			copy_text( indexed.m_file, file );
			copy_text( indexed.m_map, map );
			indexed.m_ticks = 40;
			store.record_demo( indexed );
			store.close( );

			return store.open( user_data.c_str( ) );
		}

		// which demos are challenge mode runs, their names in the index and the run's times.
		bool watched_run_kinds( ) {
			const bool names = demos::index_name( "/data/demos/sp_a1_intro3_x.dem", "/data/demos" ) ==
			                       "sp_a1_intro3_x.dem" &&
			                   demos::index_name( "C:\\data\\demos\\fullgame\\any\\01_sp_a1_intro3.dem",
			                                      "C:\\data\\demos" ) == "fullgame/any/01_sp_a1_intro3.dem" &&
			                   demos::index_name( "/data/cache/run.dem", "/data/demos" ).empty( ) &&
			                   demos::index_name( "/data/demosx/run.dem", "/data/demos" ).empty( );

			// a board run outside the folder is one; a fullgame run's demo
			// downloaded from speedrun.com, on a chamber's map, isn't.
			const bool kinds = demos::challenge_mode_demo( "sp_a1_intro3", "sp_a1_intro3_x.dem", false ) &&
			                   demos::challenge_mode_demo( "sp_a1_intro3", "", true ) &&
			                   !demos::challenge_mode_demo( "sp_a1_intro3", "", false ) &&
			                   !demos::challenge_mode_demo( "sp_a1_intro3", "fullgame/any/01_sp_a1_intro3.dem",
			                                                false ) &&
			                   !demos::challenge_mode_demo( "sp_a5_credits", "", true ) &&
			                   !demos::challenge_mode_demo( nullptr, "", true );
			const timer::watched_run_t own   = demos::run_times( 900, 880, false );
			const timer::watched_run_t board = demos::run_times( no_time, 880, false );
			const timer::watched_run_t reset = demos::run_times( 900, 880, true );
			const bool                 times = own.m_offset == 20 && own.m_ticks == 900 && board.m_offset == 0 &&
			                   board.m_ticks == 880 && reset.m_offset == 0 && reset.m_ticks == no_time;

			if( !( names && kinds && times ) )
				std::printf( "  names=%d kinds=%d times=%d\n", names, kinds, times );

			return names && kinds && times;
		}

		// a watched demo replays its splits to the timer, and stores nothing.
		bool watched_run_replays( ) {
			// one of the player's own demos: 30 ticks of walking through the
			// Door and Exit zones, from an attempt indexed at 40 ticks.
			const TempFolder  folder{ "demos_watched" };
			const std::string user_data = folder.path( );
			const std::string demos     = user_data + "/demos";
			const std::string file      = "sp_a1_intro3_20261202-120000_0-66.dem";
			std::error_code   error;
			fs::create_directories( fs::u8path( demos ), error );
			TestClient client;
			Store&     store = client.store( );

			if( !write_file( demos + "/" + file, walking_demo( "sp_a1_intro3" ) ) ||
			    !write_file( demos + "/credits.dem", walking_demo( "sp_a5_credits" ) ) ||
			    !write_file( demos + "/workshop.dem", walking_demo( "sp_a1_intro3" ) ) ||
			    !write_walk_set( user_data.c_str( ), "sp_a1_intro3" ) || !store.open( user_data.c_str( ) ) )
				return false;

			// and one of a workshop map whose file is called like the chamber: only the index has its whole name.
			if( !index_walk_demo( store, user_data, file ) ||
			    !index_walk_demo( store, user_data, "workshop.dem", "workshop/12/sp_a1_intro3" ) )
				return false;

			// a timer and the watcher on it.
			timer::Timer&     timer = client.get< timer::Timer >( );
			demos::WatchedRun watched;

			if( !start_timer( client ) || !watched.install( { &timer, &store, demos, user_data } ) )
				return false;

			// only a run's demo that exists is watched.
			const bool other = !watched.watch( ( demos + "/credits.dem" ).c_str( ) ) &&
			                   !watched.watch( ( demos + "/workshop.dem" ).c_str( ) ) && !timer.watching( ) &&
			                   !watched.watch( ( demos + "/missing.dem" ).c_str( ) );
			const bool armed = watched.watch( ( demos + "/" + file ).c_str( ) ) && timer.watching( ) &&
			                   std::strcmp( timer.map( ), "sp_a1_intro3" ) == 0;
			watched.flush( );

			// playback: without the run's own timer in the demo, its time (40)
			// ends with the last position (29), so the first tick is the run's
			// 11th, as a board run's replay has it.
			demo_playback_t playback{ client.events( ) };
			playback.start( "sp_a1_intro3" );
			playback.play( 500 );
			const bool started = timer.state( ) == timer::timer_state_t::running && timer.ticks( ) == 11 &&
			                     timer.split_count( ) == 0;
			playback.play( 515 );
			const bool door = timer.split_count( ) == 1 &&
			                  std::strcmp( timer.splits( )[ 0 ].m_split.m_name, "Door" ) == 0 &&
			                  timer.splits( )[ 0 ].m_split.m_ticks == 21;
			playback.play( 540 );
			const bool done = timer.state( ) == timer::timer_state_t::finished && timer.ticks( ) == 40 &&
			                  timer.split_count( ) == 2 &&
			                  std::strcmp( timer.splits( )[ 1 ].m_split.m_name, "Exit" ) == 0 &&
			                  timer.splits( )[ 1 ].m_split.m_ticks == 31;

			// nothing was stored.
			watched.remove( );
			client.stop( );
			store.close( );
			chamber_stats_t stats{ };

			const bool untouched = store.open( user_data.c_str( ) ) && !store.chamber( "sp_a1_intro3", "cm", stats );

			const bool passed = other && armed && started && door && done && untouched;

			if( !passed )
				std::printf( "  other=%d armed=%d started=%d door=%d done=%d untouched=%d ticks=%d splits=%u\n", other,
				             armed, started, door, done, untouched, timer.ticks( ),
				             static_cast< unsigned >( timer.split_count( ) ) );

			return passed;
		}

		// a watched demo's run: which demos are challenge mode runs, the times from the index and the demo's
		// length, and splits replayed from the file to the timer. nothing is written to the store.
		bool test_watched_run( ) {
			return watched_run_kinds( ) && watched_run_replays( );
		}

		// adds one entry to the report, as a change.
		void add_entry( demos::stamp::report_t& report, demos::stamp::message_t type, const char* text ) {
			report.m_entries.push_back( { 0, type, "", text, true } );
		}

		// the last run's challenge mode splits are taken from a report's timer entries.
		bool splits_parsed( ) {
			namespace stamp = demos::stamp;

			// names with spaces are kept; a restart begins them again, other timers
			// and messages and a malformed entry are left out.
			stamp::report_t report;
			const auto      entry = [ & ]( stamp::message_t type, const char* text ) { add_entry( report, type, text ); };

			entry( stamp::message_timer, "start 2026-12-14 10:00:00.000 UTC cm 100 cm sp_a1_intro3" );
			entry( stamp::message_timer, "split 2026-12-14 10:00:01.000 UTC cm 0 50 50 Old" );
			entry( stamp::message_timer, "reset 2026-12-14 10:00:02.000 UTC cm 80" );
			entry( stamp::message_timer, "start 2026-12-14 10:00:03.000 UTC cm 300 cm sp_a1_intro3" );
			entry( stamp::message_timer, "split 2026-12-14 10:00:04.000 UTC cm 0 21 21 Door Trigger" );
			entry( stamp::message_timer, "split 2026-12-14 10:00:04.500 UTC fullgame 3 900 21 Chapter" );
			entry( stamp::message_variable, "split 2026-12-14 10:00:04.600 UTC cm 0 1 1 Variable" );
			entry( stamp::message_timer, "split 2026-12-14 10:00:05.000 UTC cm 1 31 10 Ground Blue" );
			entry( stamp::message_timer, "split 2026-12-14 10:00:05.000 UTC cm 2 bad" );

			split_t           splits[ 4 ]{ };
			const std::size_t count  = demos::recorded_splits( report, splits, 4 );
			const bool        parsed = count == 2 && std::strcmp( splits[ 0 ].m_name, "Door Trigger" ) == 0 &&
			                    splits[ 0 ].m_ticks == 21 && std::strcmp( splits[ 1 ].m_name, "Ground Blue" ) == 0 &&
			                    splits[ 1 ].m_ticks == 31;
			const bool bounds = demos::recorded_splits( report, splits, 1 ) == 1 &&
			                    demos::recorded_splits( stamp::report_t{ }, splits, 4 ) == 0 &&
			                    demos::recorded_splits( report, nullptr, 4 ) == 0;

			if( !( parsed && bounds ) )
				std::printf( "  parsed=%d bounds=%d\n", parsed, bounds );

			return parsed && bounds;
		}

		// walking_demo's walk with the client's timer entries: a start, then Door at 21 and Exit at 31.
		std::vector< std::uint8_t > timed_walk_demo( ) {
			namespace stamp                   = demos::stamp;
			std::vector< std::uint8_t > bytes = demo_bytes( "sp_a1_intro3", 30 );

			for( std::int32_t tick = 0; tick < 30; ++tick ) {
				add_packet( bytes, sdk::dem_packet, tick, { static_cast< float >( tick ) * 10.0f, 0.0f, 0.0f }, 0 );

				if( tick == 0 )
					add_message( bytes, tick,
					             stamp::text_message( stamp::message_timer,
					                                  "start 2026-12-14 10:00:00.000 UTC cm 0 cm sp_a1_intro3" ) );

				if( tick == 10 )
					add_message( bytes, tick,
					             stamp::text_message( stamp::message_timer,
					                                  "split 2026-12-14 10:00:00.200 UTC cm 0 21 21 Door" ) );

				if( tick == 20 )
					add_message( bytes, tick,
					             stamp::text_message( stamp::message_timer,
					                                  "split 2026-12-14 10:00:00.400 UTC cm 1 31 10 Exit" ) );
			}

			add_frame( bytes, sdk::dem_stop, 30 );

			return bytes;
		}

		// the demo, a split set on an entity, the index's attempt and a PB 4 ticks slower at each split.
		bool write_recorded_run( const std::string& user_data, const std::string& file ) {
			const std::string demos = user_data + "/demos";
			std::error_code   error;
			fs::create_directories( fs::u8path( demos ), error );
			const std::vector< std::uint8_t > bytes = timed_walk_demo( );

			// the files.
			const std::string set =
			    R"({ "version": 1, "name": "Entity", "maps": [ "sp_a1_intro3" ], "rules": [ { "name": "Start", "kind": "load", "action": "force_start" },)"
			    R"( { "name": "Door", "kind": "entity", "target_name": "door", "input": "Open" },)"
			    R"( { "name": "Exit", "kind": "zone", "center": [ 200, 0, 0 ], "size": [ 20, 200, 64 ], "angle": 0 } ] })";
			const std::string set_path = triggers::user_path( user_data.c_str( ), "sp_a1_intro3" );
			fs::create_directories( fs::u8path( set_path ).parent_path( ), error );
			Store store;

			if( !write_file( demos + "/" + file, std::string( bytes.begin( ), bytes.end( ) ) ) ||
			    !write_file( set_path, set ) || !store.open( user_data.c_str( ) ) )
				return false;

			// the attempt the demo is of, indexed at 40 ticks.
			demo_t indexed{ };
			copy_text( indexed.m_file, file );
			copy_text( indexed.m_map, "sp_a1_intro3" );
			indexed.m_ticks = 40;
			store.record_demo( indexed );

			// the PB.
			attempt_t pb{ };
			copy_text( pb.m_map, "sp_a1_intro3" );
			copy_text( pb.m_category, timer::cm_category );
			pb.m_result = attempt_result_t::finished;
			pb.m_ticks  = 48;
			const split_t pb_splits[]{ { "Door", 25 }, { "Exit", 35 } };
			store.record_attempt( pb, pb_splits, 2 );
			store.close( );

			return store.open( user_data.c_str( ) );
		}

		// the watched demo's splits come at the recorded times, back and ahead with a seek.
		bool recorded_splits_played( ) {
			// one of the player's own demos, from an attempt indexed at 40 ticks.
			const TempFolder  folder{ "demos_watched_recorded" };
			const std::string user_data = folder.path( );
			const std::string demos     = user_data + "/demos";
			const std::string file      = "sp_a1_intro3_20261214-100000_0-66.dem";

			if( !write_recorded_run( user_data, file ) )
				return false;

			TestClient client;
			Store&     store = client.store( );

			if( !store.open( user_data.c_str( ) ) )
				return false;

			// a timer and the watcher on it.
			timer::Timer&     timer = client.get< timer::Timer >( );
			demos::WatchedRun watched;

			if( !start_timer( client ) || !watched.install( { &timer, &store, demos, user_data } ) )
				return false;

			const bool armed = watched.watch( ( demos + "/" + file ).c_str( ) ) && timer.watching( ) &&
			                   timer.pb_ticks( ) == 48;
			watched.flush( );

			// playback: the first tick is the run's 11th (test_watched_run); the
			// splits come at the recorded times with their deltas, a seek back
			// takes them back and one ahead again.
			demo_playback_t playback{ client.events( ) };
			playback.start( "sp_a1_intro3" );
			playback.play( 500 );
			playback.play( 515 );
			const bool door = timer.split_count( ) == 1 &&
			                  std::strcmp( timer.splits( )[ 0 ].m_split.m_name, "Door" ) == 0 &&
			                  timer.splits( )[ 0 ].m_split.m_ticks == 21 && timer.splits( )[ 0 ].m_pb_delta == -4;
			playback.play( 503 );
			const bool back = timer.split_count( ) == 0;
			playback.play( 540 );
			const bool done = timer.state( ) == timer::timer_state_t::finished && timer.split_count( ) == 2 &&
			                  std::strcmp( timer.splits( )[ 1 ].m_split.m_name, "Exit" ) == 0 &&
			                  timer.splits( )[ 1 ].m_split.m_ticks == 31 && timer.splits( )[ 1 ].m_pb_delta == -4;
			watched.remove( );
			client.stop( );

			if( !( armed && door && back && done ) )
				std::printf( "  armed=%d door=%d back=%d done=%d splits=%u\n", armed, door, back, done,
				             static_cast< unsigned >( timer.split_count( ) ) );

			return armed && door && back && done;
		}

		// a watched demo's splits are the ones written into it as it recorded, whatever the split set: here the
		// set splits on an entity no replay from positions can judge.
		bool test_watched_recorded_splits( ) {
			return splits_parsed( ) && recorded_splits_played( );
		}

		// a board run's demo without the client's stamps (a SAR demo) gets its splits from the boards' segments,
		// entity rules included, in single player and coop; a demo the board doesn't know still replays.
		struct board_run_t {
			std::string                           m_path;
			std::int32_t                          m_ticks;
			std::vector< leaderboard::segment_t > m_segments;
		};

		std::int32_t board_run( void* context, const char* path, std::vector< leaderboard::segment_t >& segments ) {
			const auto* run = static_cast< const board_run_t* >( context );
			segments.clear( );

			if( run->m_path != path )
				return no_time;

			segments = run->m_segments;
			return run->m_ticks;
		}

		// a board's split set for a map: a start on load, then these rules.
		bool write_board_set( const std::string& user_data, const char* map, const std::string& rules ) {
			const std::string path = triggers::user_path( user_data.c_str( ), map );
			std::error_code   error;
			fs::create_directories( fs::u8path( path ).parent_path( ), error );

			return write_file( path,
			                   std::string{ R"({ "version": 1, "name": "Board", "maps": [ ")" } + map +
			                       R"(" ], "rules": [ { "name": "Start", "kind": "load", "action": "force_start" }, )" +
			                       rules + " ] }" );
		}

		// the split sets the boards' segments are matched to, in single player and coop.
		bool write_board_sets( const std::string& user_data ) {
			const auto set = [ & ]( const char* map, const std::string& rules ) {
				return write_board_set( user_data, map, rules );
			};

			const bool sets =
			    set(
			        "sp_a1_intro3",
			        R"({ "name": "Door", "kind": "entity", "target_name": "door", "input": "Open" }, { "name": "Exit", "kind": "entity", "target_name": "exit", "input": "Trigger" })" ) &&
			    set(
			        "mp_coop_doors",
			        R"({ "name": "Ground Blue", "kind": "zone", "center": [ 0, 0, -1000 ], "size": [ 64, 64, 64 ], "angle": 0, "player": 0 },)"
			        R"( { "name": "Ground Orange", "kind": "zone", "center": [ 0, 0, -1000 ], "size": [ 64, 64, 64 ], "angle": 0, "player": 1 },)"
			        R"( { "name": "Portal", "kind": "entity", "target_name": "portal", "input": "Open" })" );

			return sets;
		}

		// a single player SAR demo of 30 ticks, and a coop one whose packets
		// carry the server's ticks 1000 to 1299: the run of 290 ends with it.
		bool write_board_demos( const std::string& solo_path, const std::string& unknown,
		                        const std::string& coop_path ) {
			std::vector< std::uint8_t > solo = demo_bytes( "sp_a1_intro3", 30 );

			for( std::int32_t tick = 0; tick < 30; ++tick )
				add_packet( solo, sdk::dem_packet, tick, { static_cast< float >( tick ) * 10.0f, 0.0f, 0.0f }, 0 );

			add_frame( solo, sdk::dem_stop, 30 );
			std::vector< std::uint8_t > coop = demo_bytes( "mp_coop_doors", 300 );
			add_player( coop, 0, 2 );

			for( std::int32_t tick = 0; tick < 300; ++tick )
				add_server_packet( coop, tick, static_cast< std::uint32_t >( 1000 + tick ), { 500.0f, 0.0f, 0.0f } );

			add_frame( coop, sdk::dem_stop, 300 );

			return write_file( solo_path, std::string( solo.begin( ), solo.end( ) ) ) &&
			       write_file( unknown, std::string( solo.begin( ), solo.end( ) ) ) &&
			       write_file( coop_path, std::string( coop.begin( ), coop.end( ) ) );
		}

		// stores a finished challenge mode attempt with its splits.
		void record_pb( Store& store, const char* map, std::int32_t ticks, const split_t* splits, std::size_t count ) {
			attempt_t attempt{ };
			copy_text( attempt.m_map, map );
			copy_text( attempt.m_category, timer::cm_category );
			attempt.m_result = attempt_result_t::finished;
			attempt.m_ticks  = ticks;
			store.record_attempt( attempt, splits, count );
		}

		// the PBs the deltas are against.
		bool write_board_pbs( const std::string& user_data ) {
			Store store;

			if( !store.open( user_data.c_str( ) ) )
				return false;

			const split_t solo_pb[]{ { "Door", 25 }, { "Exit", 35 } };
			const split_t coop_pb[]{ { "Ground Blue", 141 }, { "Ground Orange", 149 }, { "Portal", 241 } };
			record_pb( store, "sp_a1_intro3", 48, solo_pb, 2 );
			record_pb( store, "mp_coop_doors", 300, coop_pb, 3 );
			store.close( );

			return true;
		}

		// single player: the run's 40 ticks end with the demo's 30, so its
		// first tick is the run's 11th; Door at 21, Exit at 31, both 4 ahead.
		bool board_solo_replayed( timer::Timer& timer, demos::WatchedRun& watched, demo_playback_t& playback,
		                          const std::string& solo_path, const std::string& unknown ) {
			playback.start( "sp_a1_intro3" );
			const bool solo_armed = watched.watch( solo_path.c_str( ) ) && timer.watching( );
			watched.flush( );
			playback.play( 500 );
			playback.play( 515 );
			const bool door = timer.split_count( ) == 1 &&
			                  std::strcmp( timer.splits( )[ 0 ].m_split.m_name, "Door" ) == 0 &&
			                  timer.splits( )[ 0 ].m_split.m_ticks == 21 && timer.splits( )[ 0 ].m_pb_delta == -4;
			playback.play( 540 );
			const bool exit = timer.split_count( ) == 2 &&
			                  std::strcmp( timer.splits( )[ 1 ].m_split.m_name, "Exit" ) == 0 &&
			                  timer.splits( )[ 1 ].m_split.m_ticks == 31 && timer.splits( )[ 1 ].m_pb_delta == -4;

			// a demo outside the demo folder the boards don't know (a fullgame
			// run's from speedrun.com): no challenge mode run is watched.
			const bool other = !watched.watch( unknown.c_str( ) ) && !timer.watching( );

			if( !( solo_armed && door && exit && other ) )
				std::printf( "  solo_armed=%d door=%d exit=%d other=%d splits=%u\n", solo_armed, door, exit, other,
				             static_cast< unsigned >( timer.split_count( ) ) );

			return solo_armed && door && exit && other;
		}

		// coop: each player's ground split under the segments' older names; Orange lands first, both ahead of the PB.
		bool board_coop_replayed( timer::Timer& timer, demos::WatchedRun& watched, demo_playback_t& playback,
		                          const std::string& coop_path ) {
			playback.start( "mp_coop_doors" );
			const bool coop_armed = watched.watch( coop_path.c_str( ) ) && timer.watching( );
			watched.flush( );
			playback.play( 1009 );
			playback.play( 1009 + 130 );
			timer::row_players_t ground{ };
			timer.players( "Ground", ground );
			const bool half = timer.split_count( ) == 1 &&
			                  std::strcmp( ground.m_players[ 1 ].m_split, "Ground Orange" ) == 0 &&
			                  ground.m_players[ 1 ].m_ticks == 120 && ground.m_players[ 1 ].m_compare == 149 &&
			                  ground.m_players[ 0 ].m_ticks == no_time;
			playback.play( 1009 + 240 );
			timer.players( "Ground", ground );
			const bool portal = timer.split_count( ) == 3 &&
			                    std::strcmp( timer.splits( )[ 2 ].m_split.m_name, "Portal" ) == 0 &&
			                    timer.splits( )[ 2 ].m_split.m_ticks == 230 && timer.splits( )[ 2 ].m_pb_delta == -11 &&
			                    ground.m_players[ 0 ].m_ticks == 139 && ground.m_players[ 0 ].m_compare == 141;

			// p2sr_compare's line of them: each player's time and delta.
			char       rows[ 256 ];
			const bool printed = timer::format_player_rows( timer, rows, sizeof( rows ) ) > 0 &&
			                     std::strstr( rows, "players Ground: Blue 2.31 (-0.04) Orange 2.00 (-0.48)" ) !=
			                         nullptr;

			if( !( coop_armed && half && portal && printed ) )
				std::printf( "  coop_armed=%d half=%d portal=%d printed=%d (%s) splits=%u\n", coop_armed, half, portal,
				             printed, rows, static_cast< unsigned >( timer.split_count( ) ) );

			return coop_armed && half && portal && printed;
		}

		// a board run's demo without the client's stamps gets its splits from the boards' segments.
		bool test_watched_board_segments( ) {
			// the folders the demos are in.
			const TempFolder  folder{ "demos_watched_board" };
			const std::string user_data = folder.path( );
			const std::string demos     = user_data + "/demos";
			const std::string cache     = user_data + "/cache/demos";
			std::error_code   error;
			fs::create_directories( fs::u8path( demos ), error );
			fs::create_directories( fs::u8path( cache ), error );

			// split sets, demos and PBs.
			const std::string solo_path = cache + "/board_1.dem";
			const std::string coop_path = cache + "/board_2.dem";
			const std::string unknown   = cache + "/board_3.dem";

			if( !write_board_sets( user_data ) || !write_board_demos( solo_path, unknown, coop_path ) ||
			    !write_board_pbs( user_data ) )
				return false;

			TestClient client;
			Store&     store = client.store( );

			if( !store.open( user_data.c_str( ) ) )
				return false;

			// the watcher asks the board about the single player run first.
			board_run_t       run{ solo_path, 40, { { "Board - Door", 21 }, { "Board - Exit", 10 }, { "Board - End", 9 } } };
			timer::Timer&     timer = client.get< timer::Timer >( );
			demos::WatchedRun watched;

			if( !start_timer( client ) ||
			    !watched.install( { &timer, &store, demos, user_data, nullptr, &board_run, &run } ) )
				return false;

			demo_playback_t playback{ client.events( ) };
			const bool      solo = board_solo_replayed( timer, watched, playback, solo_path, unknown );

			// then the board holds the coop run.
			run             = { coop_path,
			                    290,
			                    { { "Doors - Ground O", 120 },
			                      { "Doors - Ground B", 19 },
			                      { "Doors - Portal", 91 },
			                      { "Doors - End", 60 } } };
			const bool coop = board_coop_replayed( timer, watched, playback, coop_path );
			watched.remove( );
			client.stop( );

			return solo && coop;
		}

		constexpr test_t tests[]{
		    { "demos watched run", test_watched_run },
		    { "demos watched run's recorded splits", test_watched_recorded_splits },
		    { "demos watched board run's segments", test_watched_board_segments },
		};
	}

	// watched run tests go here, in this file only.
	const add_tests_t add{ tests };
}
