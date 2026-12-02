#include "boards/board_runs.h"
#include "demos/demo_positions.h"
#include "demos/demos.h"
#include "demos/watched_run.h"
#include "config.h"
#include "events.h"
#include "store.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace p2sr::tests {
	namespace {
		namespace fs = std::filesystem;

		bool test_header( ) {
			const std::vector< std::uint8_t > bytes = demo_bytes( "sp_a1_intro2", 565 );
			demos::demo_header_t              header{ };
			const bool                        read = demos::parse_header( bytes.data( ), bytes.size( ), header ) && header.m_demo_protocol == 4 && header.m_network_protocol == 2001 &&
			                  std::strcmp( header.m_map, "sp_a1_intro2" ) == 0 && std::strcmp( header.m_game_directory, "portal2" ) == 0 && header.m_ticks == 565 && header.m_frames == 282 &&
			                  header.m_signon_length == 12345 && header.m_playback_time > 9.41f && header.m_playback_time < 9.42f;

			std::vector< std::uint8_t > wrong        = bytes;
			wrong[ 0 ]                               = 'X';
			std::vector< std::uint8_t > unterminated = bytes;
			std::memset( unterminated.data( ) + 16 + 520, 'a', 260 );

			return read && !demos::parse_header( wrong.data( ), wrong.size( ), header ) && !demos::parse_header( bytes.data( ), bytes.size( ) - 1, header ) &&
			       !demos::parse_header( unterminated.data( ), unterminated.size( ), header ) && !demos::parse_header( nullptr, 0, header );
		}

		// #256: each packet frame's origin (the feet), in order, past every other
		// command; sign-on frames and negative ticks are left out; a cut file
		// or an unknown command fails after what came before.
		bool test_positions( ) {
			std::vector< std::uint8_t > bytes = demo_bytes( "sp_a1_intro2", 565 );
			add_packet( bytes, 1, -1, { 9.0f, 9.0f, 9.0f }, 40 );  // sign-on
			add_frame( bytes, 6, -1 );                             // data tables
			add_int( bytes, 3 );
			bytes.insert( bytes.end( ), 3, 0 );
			add_frame( bytes, 3, 0 );  // sync tick
			add_packet( bytes, 2, 0, { 1.0f, 2.0f, 64.0f }, 10 );
			add_frame( bytes, 5, 1 );  // user command
			add_int( bytes, 7 );
			add_int( bytes, 2 );
			bytes.insert( bytes.end( ), 2, 0 );
			add_frame( bytes, 4, 1 );  // console command
			add_int( bytes, 4 );
			bytes.insert( bytes.end( ), { 'j', 'u', 'm', 0 } );
			add_frame( bytes, 8, 1 );  // custom data
			add_int( bytes, 0 );
			add_int( bytes, 1 );
			bytes.push_back( 0 );
			add_frame( bytes, 9, 1 );  // string tables
			add_int( bytes, 0 );
			add_packet( bytes, 2, 1, { 3.0f, 4.0f, 128.0f }, 0 );
			add_packet( bytes, 2, -5, { 5.0f, 5.0f, 5.0f }, 0 );  // before the run: left out
			const std::vector< std::uint8_t > open = bytes;
			add_frame( bytes, 7, 2 );                            // stop
			add_packet( bytes, 2, 3, { 7.0f, 7.0f, 7.0f }, 0 );  // after the stop: never read

			std::vector< demos::demo_position_t > positions;
			const bool                            read = demos::read_positions( bytes.data( ), bytes.size( ), positions ) && positions.size( ) == 2 && positions[ 0 ].m_tick == 0 &&
			                  positions[ 0 ].m_origin.m_y == 2.0f && positions[ 0 ].m_origin.m_z == 64.0f && positions[ 1 ].m_tick == 1 && positions[ 1 ].m_origin.m_x == 3.0f;

			// without a stop the file just ends; cut inside a frame it fails.
			const bool ended = demos::read_positions( open.data( ), open.size( ), positions ) && positions.size( ) == 2;
			const bool cut   = !demos::read_positions( open.data( ), open.size( ) - 1, positions ) && positions.size( ) == 2;

			std::vector< std::uint8_t > unknown = demo_bytes( "sp_a1_intro2", 565 );
			add_packet( unknown, 2, 0, { 1.0f, 1.0f, 1.0f }, 0 );
			add_frame( unknown, 42, 1 );
			const bool refused = !demos::read_positions( unknown.data( ), unknown.size( ), positions ) && positions.size( ) == 1;

			std::vector< std::uint8_t > negative = demo_bytes( "sp_a1_intro2", 565 );
			add_frame( negative, 4, 0 );
			add_int( negative, -1 );
			const bool bad_length = !demos::read_positions( negative.data( ), negative.size( ), positions ) && positions.empty( );
			const bool not_demo   = !demos::read_positions( bytes.data( ) + 1, bytes.size( ) - 1, positions ) && !demos::read_positions( nullptr, 0, positions );

			if( !( read && ended && cut && refused && bad_length && not_demo ) )
				std::printf( "  read=%d ended=%d cut=%d refused=%d bad_length=%d not_demo=%d\n", read, ended, cut, refused, bad_length, not_demo );
			return read && ended && cut && refused && bad_length && not_demo;
		}

		bool test_names( ) {
			// 1700000000 is 2023-11-14 22:13:20 UTC.
			// no '.' but the extension's: playdemo would take ".41" as one (#282).
			return demos::file_name( "sp_a1_intro2", 1700000000, 565 ) == "sp_a1_intro2_20231114-221320_9-41.dem" &&
			       demos::file_name( "sp_a1_intro2", 1700000000, -1 ) == "sp_a1_intro2_20231114-221320_reset.dem" &&
			       demos::file_name( "mp_coop_doors", 0, 5708 ) == "mp_coop_doors_19700101-000000_1-35-13.dem" &&
			       demos::file_name( "sp_a1_intro1", 951782400, 0 ) == "sp_a1_intro1_20000229-000000_0-00.dem" &&
			       demos::reset_demo( demos::file_name( "sp_a1_intro2", 1700000000, -1 ).c_str( ) ) && !demos::reset_demo( demos::file_name( "sp_a1_intro2", 1700000000, 565 ).c_str( ) );
		}

		bool test_prune( ) {
			demo_t      index[ 5 ]{ };
			const char* files[]{ "e.dem", "d.dem", "c.dem", "b.dem", "a.dem" };  // newest first
			for( int entry = 0; entry < 5; ++entry )
				copy_text( index[ entry ].m_file, files[ entry ] );
			index[ 1 ].m_pb = true;
			index[ 4 ].m_pb = true;

			// keep two non-PB demos: e and c stay, b goes; PBs never go.
			const std::vector< std::string > prune = demos::to_prune( index, 5, 2 );
			return prune == std::vector< std::string >{ "b.dem" } && demos::to_prune( index, 5, 0 ).empty( ) && demos::to_prune( index, 5, 10 ).empty( );
		}

		// the game's side: "records" by writing a demo file into a fake game
		// folder when the recording stops.
		class FakeRecorder final : public demos::DemoRecorder {
		public:
			explicit FakeRecorder( fs::path folder )
			    : m_folder( std::move( folder ) ) {
			}

			bool start( const char* name ) override {
				m_name = name;
				m_names.push_back( name );
				++m_starts;
				return true;
			}
			void stop( ) override {
				const std::vector< std::uint8_t > bytes = demo_bytes( "sp_a1_intro2", 565 );
				write_file( ( m_folder / ( m_name + ".dem" ) ).u8string( ), std::string( bytes.begin( ), bytes.end( ) ) );
				++m_stops;
			}
			std::string finished_path( const char* name ) override {
				return ( m_folder / ( std::string( name ) + ".dem" ) ).u8string( );
			}

			fs::path                   m_folder;
			std::string                m_name;
			std::vector< std::string > m_names;  // every recording's name, in order
			int                        m_starts{ };
			int                        m_stops{ };
		};

		std::int64_t g_clock{ 1700000000 };

		bool test_recording( ) {
			const TempFolder folder{ "demos" };
			const fs::path   root = fs::u8path( folder.path( ) );
			std::error_code  error;
			fs::create_directories( root / "game", error );
			const std::string user = root.u8string( );

			Events       events;
			Store        store;
			FakeRecorder recorder( root / "game" );
			demos::Demos demos;
			game_state_t state{ };
			state.m_interval_per_tick = 1.0f / 60.0f;
			bool ok                   = store.open( user.c_str( ) ) && demos.install( { &events, &store, &recorder, user + "/demos", 2, []( ) {
                                                                         return g_clock;
                                                                     } } );

			// a finished attempt: recorded, stopped at the finish itself (#350),
			// moved out under its final name, a PB, and what Watch demo plays;
			// the level's end that follows records nothing more, and keeps it
			// for Watch demo from the menu (#426).
			events.dispatch( frame_event_t{ 1, 0.0f, &state } );
			events.dispatch( level_start_event_t{ "sp_a1_intro2", 100 } );
			const bool started = demos.recording( ) && recorder.m_starts == 1 && demos.finished_demo( ).empty( );
			events.dispatch( cm_timer_stop_event_t{ 665, 565, true } );
			const fs::path first = root / "demos" / "sp_a1_intro2_20231114-221320_9-41.dem";
			demos.flush( );
			const std::string    watched = demos.finished_demo( );
			const bool           at_stop = !demos.recording( ) && recorder.m_stops == 1 && fs::u8path( watched ) == first && fs::exists( first );
			demos::demo_header_t header{ };
			ok = ok && started && at_stop && !fs::exists( root / "game" / "p2sr_sp_a1_intro2_1.dem" ) && demos::read_header( first.u8string( ), header ) && header.m_ticks == 565;
			events.dispatch( level_end_event_t{ "sp_a1_intro2", 700 } );
			demos.flush( );
			ok = ok && recorder.m_stops == 1 && fs::exists( first ) && demos.finished_demo( ) == watched;

			// three resets, a second apart: with two non-PB demos kept, the oldest reset goes.
			for( int attempt = 0; attempt < 3; ++attempt ) {
				++g_clock;
				events.dispatch( level_start_event_t{ "sp_a1_intro2", 100 } );
				events.dispatch( restart_event_t{ "sp_a1_intro2", 150 } );
				demos.flush( );
				store.close( );  // the store's writes land; then the next prune sees them
				store.open( user.c_str( ) );
			}
			const bool pruned = fs::exists( first ) && !fs::exists( root / "demos" / "sp_a1_intro2_20231114-221321_reset.dem" ) &&
			                    fs::exists( root / "demos" / "sp_a1_intro2_20231114-221322_reset.dem" ) && fs::exists( root / "demos" / "sp_a1_intro2_20231114-221323_reset.dem" );

			demo_t            index[ 8 ]{ };
			const std::size_t count   = store.demos( "sp_a1_intro2", index, 8 );
			bool              pb_kept = false;
			for( std::size_t entry = 0; entry < count; ++entry )
				pb_kept = pb_kept || ( index[ entry ].m_pb && index[ entry ].m_ticks == 565 );
			const bool indexed = count == 3 && pb_kept;

			// another tool (SAR) already records: no second recording.
			state.m_demo_recording = true;
			events.dispatch( frame_event_t{ 2, 0.0f, &state } );
			events.dispatch( level_start_event_t{ "sp_a1_intro2", 100 } );
			const bool coexist = !demos.recording( ) && recorder.m_starts == 4;

			// switched off (auto_demos 0): nothing starts.
			state.m_demo_recording = false;
			events.dispatch( frame_event_t{ 3, 0.0f, &state } );
			demos.set_enabled( false );
			events.dispatch( level_start_event_t{ "sp_a1_intro2", 100 } );
			const bool disabled = !demos.recording( ) && recorder.m_starts == 4;

			demos.remove( );
			store.close( );
			if( !( ok && pruned && indexed && coexist && disabled ) )
				std::printf( "  ok=%d pruned=%d indexed=%d (count %zu) coexist=%d disabled=%d\n", ok, pruned, indexed, count, coexist, disabled );
			return ok && pruned && indexed && coexist && disabled;
		}

		std::int64_t g_finish_clock{ };

		// Watch demo plays the finished attempt's own file (#350): the one
		// filed at its finish, never an older attempt's, and nothing once a
		// restart or a new map began another attempt; a reset stopping the
		// game's timer files nothing early.
		bool test_finished_demo( ) {
			const TempFolder folder{ "demos_finished" };
			const fs::path   root = fs::u8path( folder.path( ) );
			std::error_code  error;
			fs::create_directories( root / "game", error );
			const std::string user = root.u8string( );

			Events       events;
			FakeRecorder recorder( root / "game" );
			demos::Demos demos;
			g_finish_clock = 1700000000;
			bool ok        = demos.install( { &events, nullptr, &recorder, user + "/demos", 0, []( ) {
                                          return g_finish_clock;
                                      } } );

			// a reset: the game's timer stops unfinished, the demo keeps recording.
			events.dispatch( level_start_event_t{ "sp_a1_intro2", 100 } );
			events.dispatch( cm_timer_stop_event_t{ 300, 200, false } );
			ok = ok && demos.recording( ) && recorder.m_stops == 0 && demos.finished_demo( ).empty( );
			events.dispatch( restart_event_t{ "sp_a1_intro2", 310 } );

			// the next attempt starts at once, while the worker may still be
			// moving the reset's file: it records under a name of its own, so
			// neither file is lost. it finishes: its file, under its own start
			// time.
			++g_finish_clock;
			events.dispatch( level_start_event_t{ "sp_a1_intro2", 100 } );
			events.dispatch( cm_timer_stop_event_t{ 665, 565, true } );
			demos.flush( );
			const fs::path finished = root / "demos" / "sp_a1_intro2_20231114-221321_9-41.dem";
			const bool     names    = recorder.m_names.size( ) == 2 && recorder.m_names[ 0 ] != recorder.m_names[ 1 ];
			ok                      = ok && names && !demos.recording( ) && recorder.m_stops == 2 && fs::u8path( demos.finished_demo( ) ) == finished && fs::exists( finished ) &&
			     fs::exists( root / "demos" / "sp_a1_intro2_20231114-221320_reset.dem" );

			// Restart on the panel: a new attempt, nothing to watch until it finishes.
			events.dispatch( restart_event_t{ "sp_a1_intro2", 700 } );
			ok = ok && demos.finished_demo( ).empty( ) && recorder.m_stops == 2;
			++g_finish_clock;
			events.dispatch( level_start_event_t{ "sp_a1_intro2", 100 } );
			ok = ok && demos.recording( ) && demos.finished_demo( ).empty( );

			demos.remove( );
			if( !ok )
				std::printf( "  stops=%d starts=%d finished=%s\n", recorder.m_stops, recorder.m_starts, demos.finished_demo( ).c_str( ) );
			return ok;
		}

		// #394: a run's folder and its demos' names.
		bool test_run_names( ) {
			return demos::run_folder( "fullgame:sp", 1700000000, 565 ) == "fullgame/sp/20231114-221320_9-41" &&
			       demos::run_folder( "sp_ch2", 1700000000, -1 ) == "fullgame/sp_ch2/20231114-221320_reset" &&
			       demos::run_folder( "fullgame:../x y", 1700000000, -1 ) == "fullgame/___x_y/20231114-221320_reset" &&
			       demos::run_folder( nullptr, 1700000000, -1 ) == "fullgame/unknown/20231114-221320_reset" && demos::run_demo_name( 1, "sp_a1_intro1" ) == "01_sp_a1_intro1.dem" &&
			       demos::run_demo_name( 12, "sp_a2_intro" ) == "12_sp_a2_intro.dem";
		}

		// #394: a run's folder is one attempt, pruned whole and never when
		// it holds a PB; loose demos count as before.
		bool test_run_prune( ) {
			demo_t      index[ 8 ]{ };
			const char* files[]{ "fullgame/sp/c_reset/02_b.dem", "fullgame/sp/c_reset/01_a.dem", "z.dem", "fullgame/sp/b_reset/02_b.dem", "fullgame/sp/a_9-41/02_b.dem",
			                     "fullgame/sp/b_reset/01_a.dem", "fullgame/sp/a_9-41/01_a.dem", "y.dem" };  // newest first
			for( int entry = 0; entry < 8; ++entry )
				copy_text( index[ entry ].m_file, files[ entry ] );
			index[ 6 ].m_pb = true;  // one PB demo keeps its whole folder

			// keep two: the newest folder and z stay; b's folder goes whole, y goes.
			const std::vector< std::string > prune    = demos::to_prune( index, 8, 2 );
			const std::vector< std::string > expected = { "fullgame/sp/b_reset/02_b.dem", "fullgame/sp/b_reset/01_a.dem", "y.dem" };
			// keep one: z goes too.
			const std::vector< std::string > tighter = demos::to_prune( index, 8, 1 );
			const bool                       ok      = prune == expected && tighter.size( ) == 4 && tighter[ 0 ] == "z.dem" && demos::to_prune( index, 8, 0 ).empty( );
			if( !ok ) {
				for( const std::string& file : prune )
					std::printf( "  pruned %s\n", file.c_str( ) );
			}
			return ok;
		}

		std::int64_t g_run_clock{ };

		// one level of a run: it loads, plays and ends.
		void play_level( Events& events, const char* map, std::int32_t tick ) {
			++g_run_clock;
			events.dispatch( level_start_event_t{ map, tick } );
			events.dispatch( level_end_event_t{ map, tick + 500 } );
		}

		// the run's folder holds exactly these demos, in this order.
		bool run_holds( const fs::path& folder, const std::vector< std::string >& names ) {
			std::vector< std::string > found;
			std::error_code            error;
			for( const auto& entry : fs::directory_iterator( folder, error ) )
				found.push_back( entry.path( ).filename( ).u8string( ) );
			std::sort( found.begin( ), found.end( ) );
			if( found != names ) {
				std::printf( "  %s holds %zu demos:", folder.u8string( ).c_str( ), found.size( ) );
				for( const std::string& name : found )
					std::printf( " %s", name.c_str( ) );
				std::printf( "\n" );
			}
			return found == names;
		}

		// #394: a run's demos, across three maps, go into one folder in play
		// order: the first map's recording, which began before the start
		// rule, is the run's first demo; the last stops at the finish, and
		// the folder takes the time. A reset run's folder says reset. Each
		// run is one attempt in the index, the PB kept, the oldest reset
		// pruned whole.
		bool test_run_recording( ) {
			const TempFolder folder{ "demos_run" };
			const fs::path   root = fs::u8path( folder.path( ) );
			std::error_code  error;
			fs::create_directories( root / "game", error );
			const std::string user = root.u8string( );

			Events       events;
			Store        store;
			FakeRecorder recorder( root / "game" );
			demos::Demos demos;
			g_run_clock = 1700000000;
			bool ok     = store.open( user.c_str( ) ) && demos.install( { &events, &store, &recorder, user + "/demos", 1, []( ) {
                                                                         return g_run_clock;
                                                                     } } );

			// the finished run: started on the first map, finished in the third.
			events.dispatch( level_start_event_t{ "sp_a1_intro1", 100 } );
			events.dispatch( timer_start_event_t{ timer_kind_t::fullgame, "sp_a1_intro1", "fullgame:sp", 160 } );
			ok = ok && demos.recording( ) && demos.in_run( );
			events.dispatch( level_end_event_t{ "sp_a1_intro1", 600 } );
			play_level( events, "sp_a1_intro2", 700 );
			++g_run_clock;
			events.dispatch( level_start_event_t{ "sp_a1_intro3", 1300 } );
			events.dispatch( timer_finish_event_t{ timer_kind_t::fullgame, 1565, 1.0f / 60.0f, 1565.0 / 60.0 } );
			const bool stopped = !demos.recording( ) && !demos.in_run( ) && recorder.m_stops == 3;
			events.dispatch( level_end_event_t{ "sp_a1_intro3", 1800 } );
			demos.flush( );
			const fs::path finished = root / "demos" / "fullgame" / "sp" / "20231114-221320_26-08";
			ok                      = ok && stopped && recorder.m_stops == 3 && run_holds( finished, { "01_sp_a1_intro1.dem", "02_sp_a1_intro2.dem", "03_sp_a1_intro3.dem" } ) &&
			     !fs::exists( root / "demos" / "fullgame" / "sp" / "20231114-221320_reset" );
			store.close( );
			store.open( user.c_str( ) );

			// two runs reset on their second map: with one attempt kept
			// beside the PB, the older reset folder goes whole.
			for( int attempt = 0; attempt < 2; ++attempt ) {
				++g_run_clock;
				events.dispatch( level_start_event_t{ "sp_a1_intro1", 100 } );
				events.dispatch( timer_start_event_t{ timer_kind_t::fullgame, "sp_a1_intro1", "fullgame:sp", 160 } );
				events.dispatch( level_end_event_t{ "sp_a1_intro1", 600 } );
				play_level( events, "sp_a1_intro2", 700 );
				events.dispatch( timer_reset_event_t{ timer_kind_t::fullgame, 1040 } );
				demos.flush( );
				store.close( );
				store.open( user.c_str( ) );
			}
			const fs::path older = root / "demos" / "fullgame" / "sp" / "20231114-221323_reset";
			const fs::path newer = root / "demos" / "fullgame" / "sp" / "20231114-221325_reset";
			const bool     reset = !fs::exists( older ) && run_holds( newer, { "01_sp_a1_intro1.dem", "02_sp_a1_intro2.dem" } ) && fs::exists( finished / "03_sp_a1_intro3.dem" );

			demo_t            index[ 16 ]{ };
			const std::size_t count = store.demos( nullptr, index, 16 );
			std::size_t       pbs   = 0;
			for( std::size_t entry = 0; entry < count; ++entry )
				pbs += index[ entry ].m_pb && index[ entry ].m_ticks == 1565 && std::strncmp( index[ entry ].m_file, "fullgame/sp/20231114-221320_26-08/", 34 ) == 0 ? 1 : 0;
			const bool indexed = count == 5 && pbs == 3 && std::strcmp( index[ 0 ].m_file, "fullgame/sp/20231114-221325_reset/02_sp_a1_intro2.dem" ) == 0;

			// a challenge mode timer's events are no run's.
			events.dispatch( level_start_event_t{ "sp_a1_intro2", 100 } );
			events.dispatch( timer_start_event_t{ timer_kind_t::challenge_mode, "sp_a1_intro2", "cm", 100 } );
			const bool chamber = demos.recording( ) && !demos.in_run( );

			demos.remove( );
			store.close( );
			if( !( ok && reset && indexed && chamber ) )
				std::printf( "  ok=%d reset=%d indexed=%d (count %zu, pbs %zu) chamber=%d\n", ok, reset, indexed, count, pbs, chamber );
			return ok && reset && indexed && chamber;
		}

		// #394: a chapter run's folder holds the chapter's maps only: the
		// last map before it, which ended before its start on its first
		// map's load, stays a demo of its own. A run in practice mode is
		// no PB.
		bool test_chapter_run( ) {
			const TempFolder folder{ "demos_chapter" };
			const fs::path   root = fs::u8path( folder.path( ) );
			std::error_code  error;
			fs::create_directories( root / "game", error );
			const std::string user = root.u8string( );

			Events       events;
			Store        store;
			FakeRecorder recorder( root / "game" );
			demos::Demos demos;
			g_run_clock = 1700000000;
			bool ok     = store.open( user.c_str( ) ) && demos.install( { &events, &store, &recorder, user + "/demos", 0, []( ) {
                                                                         return g_run_clock;
                                                                     } } );

			// the chapter before, then chapter 2 from its first map's load to
			// its last map's end, which the timer sees when the next map loads.
			play_level( events, "sp_a2_intro", 100 );
			++g_run_clock;
			events.dispatch( level_start_event_t{ "sp_a2_laser_intro", 100 } );
			events.dispatch( timer_start_event_t{ timer_kind_t::fullgame, "sp_a2_laser_intro", "fullgame:sp_ch2", 100 } );
			events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			events.dispatch( level_end_event_t{ "sp_a2_laser_intro", 600 } );
			play_level( events, "sp_a2_laser_stairs", 100 );
			events.dispatch( map_loaded_event_t{ "sp_a2_dual_lasers" } );
			events.dispatch( timer_finish_event_t{ timer_kind_t::fullgame, 1000, 1.0f / 60.0f, 1000.0 / 60.0 } );
			// the next map is no part of it.
			play_level( events, "sp_a2_dual_lasers", 100 );
			demos.flush( );

			const fs::path chapter = root / "demos" / "fullgame" / "sp_ch2" / "20231114-221322_16-66";
			ok                     = ok && run_holds( chapter, { "01_sp_a2_laser_intro.dem", "02_sp_a2_laser_stairs.dem" } ) &&
			     fs::exists( root / "demos" / "sp_a2_intro_20231114-221321_reset.dem" ) && fs::exists( root / "demos" / "sp_a2_dual_lasers_20231114-221324_reset.dem" );
			store.close( );
			store.open( user.c_str( ) );

			demo_t            index[ 8 ]{ };
			const std::size_t count = store.demos( "sp_a2_laser_intro", index, 8 );
			const bool        no_pb = count == 1 && !index[ 0 ].m_pb && index[ 0 ].m_ticks == 1000;

			demos.remove( );
			store.close( );
			if( !( ok && no_pb ) )
				std::printf( "  ok=%d no_pb=%d (count %zu)\n", ok, no_pb, count );
			return ok && no_pb;
		}

		// the setting is added on first use, read as set, and rejects nothing it should keep.
		bool test_keep_setting( ) {
			Config             config;
			bool               ok      = demos::keep_setting( config ) == 100;
			const setting_id_t setting = config.find( "demos_keep" );
			ok                         = ok && setting != invalid_setting && config.set_integer( setting, 7 ) && demos::keep_setting( config ) == 7;
			return ok && config.set_integer( setting, 0 ) && demos::keep_setting( config ) == 0;
		}

		// a watched demo's run (#530): which demos are challenge mode runs,
		// the run's times from the index and the demo's length, and the
		// splits replayed from the file, handed to the timer, which follows
		// the demo's ticks. nothing is written to the store.
		bool test_watched_run( ) {
			const bool names = demos::index_name( "/data/demos/sp_a1_intro3_x.dem", "/data/demos" ) == "sp_a1_intro3_x.dem" &&
			                   demos::index_name( "C:\\data\\demos\\fullgame\\any\\01_sp_a1_intro3.dem", "C:\\data\\demos" ) == "fullgame/any/01_sp_a1_intro3.dem" &&
			                   demos::index_name( "/data/cache/run.dem", "/data/demos" ).empty( ) && demos::index_name( "/data/demosx/run.dem", "/data/demos" ).empty( );
			const bool kinds = demos::challenge_mode_demo( "sp_a1_intro3", "sp_a1_intro3_x.dem" ) && demos::challenge_mode_demo( "sp_a1_intro3", "" ) &&
			                   !demos::challenge_mode_demo( "sp_a1_intro3", "fullgame/any/01_sp_a1_intro3.dem" ) && !demos::challenge_mode_demo( "sp_a5_credits", "" ) &&
			                   !demos::challenge_mode_demo( nullptr, "" );
			const timer::watched_run_t own   = demos::run_times( 900, 880, false );
			const timer::watched_run_t board = demos::run_times( no_time, 880, false );
			const timer::watched_run_t reset = demos::run_times( 900, 880, true );
			const bool                 times = own.m_offset == 20 && own.m_ticks == 900 && board.m_offset == 0 && board.m_ticks == 880 && reset.m_offset == 0 && reset.m_ticks == no_time;

			// one of the player's own demos: 30 ticks of walking through the
			// Door and Exit zones, from an attempt indexed at 40 ticks.
			const TempFolder  folder{ "demos_watched" };
			const std::string user_data = folder.path( );
			const std::string demos     = user_data + "/demos";
			const std::string file      = "sp_a1_intro3_20261202-120000_0-66.dem";
			std::error_code   error;
			fs::create_directories( fs::u8path( demos ), error );
			Store store;
			if( !write_file( demos + "/" + file, walking_demo( "sp_a1_intro3" ) ) || !write_file( demos + "/credits.dem", walking_demo( "sp_a5_credits" ) ) ||
			    !write_walk_set( user_data.c_str( ), "sp_a1_intro3" ) || !store.open( user_data.c_str( ) ) )
				return false;
			demo_t indexed{ };
			copy_text( indexed.m_file, file );
			copy_text( indexed.m_map, "sp_a1_intro3" );
			indexed.m_ticks = 40;
			store.record_demo( indexed );
			store.close( );
			if( !store.open( user_data.c_str( ) ) )
				return false;

			Events            events;
			timer::Timer      timer;
			demos::WatchedRun watched;
			if( !timer.install( { &events, &store, nullptr } ) || !watched.install( { &events, &timer, &store, demos, user_data } ) )
				return false;

			const bool other = !watched.watch( ( demos + "/credits.dem" ).c_str( ) ) && !timer.watching( ) && !watched.watch( ( demos + "/missing.dem" ).c_str( ) );
			const bool armed = watched.watch( ( demos + "/" + file ).c_str( ) ) && timer.watching( ) && std::strcmp( timer.map( ), "sp_a1_intro3" ) == 0;
			watched.flush( );

			// playback: the demo's first tick is the run's tenth.
			game_state_t  state{ };
			std::uint64_t frame = 0;
			const auto    play  = [ & ]( std::int32_t tick ) {
                state.m_tick = tick;
                events.dispatch( frame_event_t{ ++frame, 0.016f, &state } );
			};
			state.m_interval_per_tick = 1.0f / 60.0f;
			state.m_demo_playback     = true;
			std::snprintf( state.m_map, sizeof( state.m_map ), "sp_a1_intro3" );
			play( 500 );
			const bool started = timer.state( ) == timer::timer_state_t::running && timer.ticks( ) == 10 && timer.split_count( ) == 0;
			play( 515 );
			const bool door = timer.split_count( ) == 1 && std::strcmp( timer.splits( )[ 0 ].m_split.m_name, "Door" ) == 0 && timer.splits( )[ 0 ].m_split.m_ticks == 20;
			play( 540 );
			const bool done = timer.state( ) == timer::timer_state_t::finished && timer.ticks( ) == 40 && timer.split_count( ) == 2 &&
			                  std::strcmp( timer.splits( )[ 1 ].m_split.m_name, "Exit" ) == 0 && timer.splits( )[ 1 ].m_split.m_ticks == 30;

			// nothing was stored.
			watched.remove( );
			timer.remove( );
			store.close( );
			chamber_stats_t stats{ };
			const bool      untouched = store.open( user_data.c_str( ) ) && !store.chamber( "sp_a1_intro3", "cm", stats );
			if( !( names && kinds && times && other && armed && started && door && done && untouched ) )
				std::printf( "  names=%d kinds=%d times=%d other=%d armed=%d started=%d door=%d done=%d untouched=%d ticks=%d splits=%u\n", names, kinds, times, other, armed, started, door, done,
				             untouched, timer.ticks( ), static_cast< unsigned >( timer.split_count( ) ) );

			return names && kinds && times && other && armed && started && door && done && untouched;
		}

		constexpr test_t tests[]{
		    { "demos header", test_header },
		    { "demos names", test_names },
		    { "demos positions", test_positions },
		    { "demos prune", test_prune },
		    { "demos recording", test_recording },
		    { "demos finished demo", test_finished_demo },
		    { "demos run names", test_run_names },
		    { "demos run prune", test_run_prune },
		    { "demos run recording", test_run_recording },
		    { "demos chapter run", test_chapter_run },
		    { "demos keep setting", test_keep_setting },
		    { "demos watched run", test_watched_run },
		};
	}

	// demos tests go here, in this file only.
	test_table_t demos_tests( ) noexcept {
		return make_table( tests );
	}
}
