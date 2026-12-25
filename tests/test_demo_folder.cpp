#include "client.h"
#include "demo_recording_test_support.h"
#include "demos/demos.h"
#include "demos/demos_screen.h"
#include "events.h"
#include "files.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <system_error>
#include <vector>

// the demos folder and the index stay in step: every row leads to a file, and every demo has a row, whatever goes wrong
// in between.
namespace p2sr::tests {
	namespace {
		namespace fs = std::filesystem;

		const char* const first_map  = "sp_a1_intro1";
		const char* const second_map = "sp_a1_intro2";
		const char* const third_map  = "sp_a1_intro3";

		std::string g_said;  // what the worker said in the console

		// the maps of the run going: all but the workshop's, as while no map is in challenge mode yet.
		bool in_run( void*, const char* map ) {
			return !starts_with( map, "workshop/" );
		}

		// the game starts with the client.
		bool start_game( recording_rig_t& rig ) {
			demos::demos_sources_t sources{ };
			sources.m_events    = &rig.m_events;
			sources.m_store     = &rig.m_store;
			sources.m_recorder  = &rig.m_recorder;
			sources.m_folder    = rig.m_user + "/demos";
			sources.m_unix_time = []( ) { return g_clock; };
			sources.m_run_map   = &in_run;
			sources.m_print     = []( void*, const char* line ) { g_said += line; };

			g_said.clear( );

			return rig.m_store.open( rig.m_user.c_str( ) ) && rig.m_demos.install( sources );
		}

		// it quits, and is started again.
		bool start_again( recording_rig_t& rig ) {
			rig.m_demos.remove( );
			rig.m_store.close( );
			const bool started = start_game( rig );
			rig.m_demos.flush( );

			return started;
		}

		fs::path demos_folder( const recording_rig_t& rig ) {
			return rig.m_root / "demos";
		}

		// a demo of a map, whole, where a crash left it.
		void write_demo( const fs::path& path, const char* map, std::int32_t ticks = 565 ) {
			std::error_code error;
			fs::create_directories( path.parent_path( ), error );
			const std::vector< std::uint8_t > bytes = demo_bytes( map, ticks );
			write_file( path.u8string( ), std::string( bytes.begin( ), bytes.end( ) ) );
		}

		// every demo's name in the index, in order, as read back from disk.
		std::vector< std::string > rows( recording_rig_t& rig ) {
			std::vector< std::string > names;
			rig.reopen_store( );

			for( const demo_t& demo : demos::stored_demos( rig.m_store ) )
				names.emplace_back( demo.m_file );

			std::sort( names.begin( ), names.end( ) );

			return names;
		}

		// every demo in the folder, in order, named as the index names one.
		std::vector< std::string > files( const recording_rig_t& rig ) {
			std::vector< std::string > names;
			std::error_code            error;

			for( const fs::directory_entry& entry : fs::recursive_directory_iterator( demos_folder( rig ), error ) ) {
				if( entry.is_regular_file( error ) && entry.path( ).extension( ) == ".dem" )
					names.push_back( entry.path( ).lexically_relative( demos_folder( rig ) ).generic_u8string( ) );
			}

			std::sort( names.begin( ), names.end( ) );

			return names;
		}

		void print_names( const char* what, const std::vector< std::string >& names ) {
			for( const std::string& name : names )
				std::printf( "  %s %s\n", what, name.c_str( ) );
		}

		// the index and the folder hold exactly these demos.
		bool holds( recording_rig_t& rig, const std::vector< std::string >& expected ) {
			const std::vector< std::string > indexed = rows( rig );
			const std::vector< std::string > there   = files( rig );
			const bool                       in_step = indexed == expected && there == expected;

			if( !in_step ) {
				print_names( "row", indexed );
				print_names( "file", there );
			}

			return in_step;
		}

		// -- playing --

		// a map begins, and its recording's file is open.
		void begin_map( recording_rig_t& rig, const char* map ) {
			rig.m_recorder.full_update( );
			rig.m_events.dispatch( level_start_event_t{ map, 100 } );
		}

		// it ends with a change to the next one, which a run's recording goes on into.
		void end_map( recording_rig_t& rig, const char* map ) {
			rig.m_events.dispatch( level_end_event_t{ map, 600 } );
			rig.m_recorder.sign_on_new( );
		}

		// the player leaves the game a map belongs to: the engine stops the recording.
		void leave_map( recording_rig_t& rig, const char* map ) {
			rig.m_recorder.engine_stop( );
			rig.m_events.dispatch( level_end_event_t{ map, 600 } );
		}

		void begin_run( recording_rig_t& rig ) {
			begin_map( rig, first_map );
			rig.m_events.dispatch( timer_start_event_t{ timer_kind_t::fullgame, first_map, "fullgame:sp", 100 } );
		}

		void finish_run( recording_rig_t& rig, std::int32_t ticks ) {
			rig.m_events.dispatch( timer_finish_event_t{ timer_kind_t::fullgame, ticks, 1.0f / 60.0f, ticks / 60.0 } );
			rig.m_demos.flush( );
		}

		void reset_run( recording_rig_t& rig ) {
			rig.m_events.dispatch( timer_reset_event_t{ timer_kind_t::fullgame, 1040 } );
		}

		// -- which demos are a run's --

		// the first run is left open. a chamber and a workshop map played meanwhile have a file and a row of their own at
		// once, and the run goes on after them where it was.
		bool test_other_maps( ) {
			recording_rig_t rig{ "demos_other_maps" };
			Events&         events = rig.m_events;
			g_clock                = 1700000000;

			if( !start_game( rig ) )
				return false;

			begin_run( rig );
			leave_map( rig, first_map );

			// a chamber, finished. it is in challenge mode only once its level began, as its own timer's start says.
			++g_clock;
			events.dispatch( timer_reset_event_t{ timer_kind_t::challenge_mode, 0 } );
			begin_map( rig, third_map );
			events.dispatch( timer_start_event_t{ timer_kind_t::challenge_mode, third_map, "cm", 100 } );
			events.dispatch( cm_timer_stop_event_t{ 665, 565, true } );
			rig.m_demos.flush( );
			const bool watched = base_name( rig.m_demos.finished_demo( ) ) == "sp_a1_intro3_20231114-221321_9-41.dem";
			events.dispatch( level_end_event_t{ third_map, 700 } );

			// a workshop map.
			++g_clock;
			begin_map( rig, "workshop/12/my_map" );
			events.dispatch( restart_event_t{ "workshop/12/my_map", 300 } );
			rig.m_demos.flush( );

			const bool open = rig.m_demos.in_run( );
			const bool own  = rows( rig ) == std::vector< std::string >{ "my_map_20231114-221322_reset.dem",
			                                                             "sp_a1_intro3_20231114-221321_9-41.dem" };

			// the run's next map, and its finish.
			++g_clock;
			begin_map( rig, second_map );
			finish_run( rig, 1565 );

			const bool filed = holds( rig, { "fullgame/sp/20231114-221320_26-08/01_sp_a1_intro1.dem",
			                                 "fullgame/sp/20231114-221320_26-08/02_sp_a1_intro2.dem",
			                                 "my_map_20231114-221322_reset.dem",
			                                 "sp_a1_intro3_20231114-221321_9-41.dem" } );

			if( !( watched && open && own && filed ) )
				std::printf( "  watched=%d open=%d own=%d filed=%d\n", watched, open, own, filed );

			return watched && open && own && filed;
		}

		// the run's recording goes on through a load into a workshop map: that file is none of the run's.
		bool test_load_into_other_map( ) {
			recording_rig_t rig{ "demos_other_map_load" };
			g_clock = 1700000000;

			if( !start_game( rig ) )
				return false;

			begin_run( rig );
			end_map( rig, first_map );
			begin_map( rig, "workshop/12/my_map" );
			leave_map( rig, "workshop/12/my_map" );
			begin_map( rig, second_map );
			finish_run( rig, 1565 );

			return holds( rig, { "fullgame/sp/20231114-221320_26-08/01_sp_a1_intro1.dem",
			                     "fullgame/sp/20231114-221320_26-08/02_sp_a1_intro2.dem",
			                     "my_map_20231114-221320_reset.dem" } );
		}

		// the player leaves in a load, before the next level's file opens, so the engine stops a recording without a
		// file. the run's next level is recorded all the same.
		bool test_left_in_load( ) {
			recording_rig_t rig{ "demos_left_in_load" };
			g_clock = 1700000000;

			if( !start_game( rig ) )
				return false;

			begin_run( rig );
			end_map( rig, first_map );
			rig.m_recorder.engine_stop( );
			begin_map( rig, second_map );
			finish_run( rig, 1565 );

			return holds( rig, { "fullgame/sp/20231114-221320_26-08/01_sp_a1_intro1.dem",
			                     "fullgame/sp/20231114-221320_26-08/02_sp_a1_intro2.dem" } );
		}

		// -- two in one second --

		// a run is reset, and the next one starts in the same second and finishes: each keeps its own files.
		bool test_runs_in_one_second( ) {
			recording_rig_t rig{ "demos_two_runs" };
			g_clock = 1700000000;

			if( !start_game( rig ) )
				return false;

			begin_run( rig );
			end_map( rig, first_map );
			begin_map( rig, second_map );
			reset_run( rig );
			leave_map( rig, second_map );
			rig.m_demos.flush( );

			// the level the first run was reset in went on in a recording of its own.
			begin_run( rig );
			finish_run( rig, 1565 );

			const std::vector< std::string > names = rows( rig );
			const bool                       kept  = names == files( rig ) && names.size( ) == 4;

			if( !kept ) {
				print_names( "row", names );
				print_names( "file", files( rig ) );
			}

			return kept;
		}

		// attempts of one map with the same second and the same time have a file each, and Watch demo plays the last one's.
		bool test_attempts_in_one_second( ) {
			recording_rig_t rig{ "demos_two_attempts" };
			g_clock = 1700000000;

			if( !start_game( rig ) )
				return false;

			for( int attempt = 0; attempt < 2; ++attempt ) {
				begin_map( rig, second_map );
				rig.m_events.dispatch( restart_event_t{ second_map, 150 } );
			}

			for( int attempt = 0; attempt < 2; ++attempt ) {
				begin_map( rig, second_map );
				rig.m_events.dispatch( cm_timer_stop_event_t{ 665, 565, true } );
			}

			rig.m_demos.flush( );
			const bool watched = base_name( rig.m_demos.finished_demo( ) ) == "sp_a1_intro2_20231114-221320_9-41_2.dem";
			const bool filed   = holds( rig, { "sp_a1_intro2_20231114-221320_9-41.dem",
			                                   "sp_a1_intro2_20231114-221320_9-41_2.dem",
			                                   "sp_a1_intro2_20231114-221320_reset.dem",
			                                   "sp_a1_intro2_20231114-221320_reset_2.dem" } );

			if( !( watched && filed ) )
				std::printf( "  watched=%d filed=%d\n", watched, filed );

			return watched && filed;
		}

		// -- what can't be moved --

		// a run's folder that another program has open: the files get into the one with the time all the same.
		bool test_run_folder_open( ) {
			recording_rig_t rig{ "demos_folder_open" };
			const fs::path  resets = demos_folder( rig ) / "fullgame/sp/20231114-221320_reset";
			g_clock                = 1700000000;

			if( !start_game( rig ) )
				return false;

			begin_run( rig );
			end_map( rig, first_map );
			rig.m_demos.flush( );

			// Windows renames no folder while something below it is open.
			std::error_code error;
			fs::create_directories( resets / "open", error );
			write_file( ( resets / "open" / "note.txt" ).u8string( ), "mine" );
			const fs::directory_iterator open{ resets / "open", error };

			begin_map( rig, second_map );
			finish_run( rig, 1565 );

			return holds( rig, { "fullgame/sp/20231114-221320_26-08/01_sp_a1_intro1.dem",
			                     "fullgame/sp/20231114-221320_26-08/02_sp_a1_intro2.dem" } );
		}

		// what couldn't follow the run into the folder with its time is tried again at the next start.
		bool test_run_catches_up( ) {
			recording_rig_t rig{ "demos_catch_up" };
			const fs::path  named = demos_folder( rig ) / "fullgame/sp/20231114-221320_26-08";
			g_clock               = 1700000000;

			if( !start_game( rig ) )
				return false;

			begin_run( rig );
			end_map( rig, first_map );
			rig.m_demos.flush( );

			// a file has the folder's name.
			write_file( named.u8string( ), "in the way" );
			begin_map( rig, second_map );
			finish_run( rig, 1565 );
			const bool said   = g_said.find( "20231114-221320_reset" ) != std::string::npos;
			const bool stayed = holds( rig, { "fullgame/sp/20231114-221320_reset/01_sp_a1_intro1.dem",
			                                  "fullgame/sp/20231114-221320_reset/02_sp_a1_intro2.dem" } );

			// it is gone at the next start.
			std::error_code error;
			fs::remove( named, error );
			const bool started = start_again( rig );
			const bool moved   = holds( rig, { "fullgame/sp/20231114-221320_26-08/01_sp_a1_intro1.dem",
			                                   "fullgame/sp/20231114-221320_26-08/02_sp_a1_intro2.dem" } );
			const bool tidy    = !fs::exists( demos_folder( rig ) / "fullgame/sp/20231114-221320_reset", error );

			if( !( said && stayed && started && moved && tidy ) )
				std::printf( "  said=%d stayed=%d started=%d moved=%d tidy=%d\n", said, stayed, started, moved, tidy );

			return said && stayed && started && moved && tidy;
		}

		// one file of a run can't move, as the player's own has its name: the other gets into the folder with the time, and
		// the player's stays as it is.
		bool test_run_file_stuck( ) {
			recording_rig_t   rig{ "demos_file_stuck" };
			const std::string own = ( demos_folder( rig ) / "fullgame/sp/20231114-221320_26-08/01_sp_a1_intro1.dem" ).u8string( );
			g_clock               = 1700000000;

			if( !start_game( rig ) )
				return false;

			begin_run( rig );
			end_map( rig, first_map );
			rig.m_demos.flush( );

			std::error_code error;
			fs::create_directories( fs::u8path( own ).parent_path( ), error );
			write_file( own, "mine" );
			begin_map( rig, second_map );
			finish_run( rig, 1565 );

			std::string content;
			const bool  kept = read_file( own, content, 16 ) && content == "mine";

			return kept && rows( rig ) == std::vector< std::string >{
			                                  "fullgame/sp/20231114-221320_26-08/02_sp_a1_intro2.dem",
			                                  "fullgame/sp/20231114-221320_reset/01_sp_a1_intro1.dem" };
		}

		// a recording that can't get into the demos folder is named in the console, and has neither a row nor anything
		// to watch, a run's as little as an attempt's.
		bool test_recording_stuck( ) {
			recording_rig_t rig{ "demos_stuck" };
			g_clock = 1700000000;

			if( !start_game( rig ) )
				return false;

			// a file is where the folder was.
			std::error_code error;
			fs::remove_all( demos_folder( rig ), error );
			write_file( demos_folder( rig ).u8string( ), "in the way" );

			begin_map( rig, second_map );
			const std::string recorded = rig.m_recorder.file_path( );
			rig.m_events.dispatch( cm_timer_stop_event_t{ 665, 565, true } );
			rig.m_demos.flush( );
			const bool unwatched = rig.m_demos.finished_demo( ).empty( );

			begin_run( rig );
			finish_run( rig, 1565 );

			const bool none  = rows( rig ).empty( ) && unwatched;
			const bool named = g_said.find( "sp_a1_intro2_20231114-221320_9-41.dem" ) != std::string::npos;
			const bool there = fs::exists( fs::u8path( recorded ), error );

			if( !( none && named && there ) )
				std::printf( "  none=%d named=%d there=%d said: %s\n", none, named, there, g_said.c_str( ) );

			return none && named && there;
		}

		// a finished run's recordings can't get into the demos folder. they wait over two starts, and once they can, they
		// are there with the run's time, as PBs, and nothing is left where the game records.
		bool test_waits_over_starts( ) {
			recording_rig_t rig{ "demos_wait_starts" };
			const fs::path  runs      = demos_folder( rig ) / "fullgame";
			const fs::path  recording = demos_folder( rig ) / "recording";
			g_clock                   = 1700000000;

			// the game records in its real place, and a file is where the runs' folder goes.
			std::error_code error;
			fs::create_directories( recording, error );
			rig.m_recorder.m_folder = recording;
			write_file( runs.u8string( ), "in the way" );

			if( !start_game( rig ) )
				return false;

			begin_run( rig );
			end_map( rig, first_map );
			begin_map( rig, second_map );
			finish_run( rig, 1565 );
			const bool stuck   = rows( rig ).empty( ) && files( rig ).size( ) == 2;
			const bool still   = start_again( rig ) && rows( rig ).empty( ) && files( rig ).size( ) == 2;
			const bool removed = fs::remove( runs, error );

			const bool started = start_again( rig );
			const bool filed   = holds( rig, { "fullgame/sp/20231114-221320_26-08/01_sp_a1_intro1.dem",
			                                   "fullgame/sp/20231114-221320_26-08/02_sp_a1_intro2.dem" } );
			const bool tidy    = fs::is_empty( recording, error );
			bool       times   = true;

			for( const demo_t& demo : demos::stored_demos( rig.m_store ) )
				times = times && demo.m_ticks == 1565 && demo.m_pb;

			if( !( stuck && still && removed && started && filed && tidy && times ) )
				std::printf( "  stuck=%d still=%d removed=%d started=%d filed=%d tidy=%d times=%d\n", stuck, still, removed,
				             started, filed, tidy, times );

			return stuck && still && removed && started && filed && tidy && times;
		}

		// the same, but the way is free again within the game: the next recording takes the waiting one along, in play
		// order, and the last one gets there as the client closes.
		bool test_waits_in_game( ) {
			recording_rig_t rig{ "demos_wait_game" };
			const fs::path  runs = demos_folder( rig ) / "fullgame";
			std::error_code error;
			g_clock = 1700000000;

			if( !start_game( rig ) )
				return false;

			write_file( runs.u8string( ), "in the way" );
			begin_run( rig );
			end_map( rig, first_map );
			rig.m_demos.flush( );
			fs::remove( runs, error );
			++g_clock;
			begin_map( rig, second_map );
			finish_run( rig, 1565 );
			const bool along = holds( rig, { "fullgame/sp/20231114-221320_26-08/01_sp_a1_intro1.dem",
			                                 "fullgame/sp/20231114-221320_26-08/02_sp_a1_intro2.dem" } );

			// a reset run, in the way again until the client closes.
			fs::remove_all( runs, error );
			write_file( runs.u8string( ), "in the way" );
			g_clock += 10;
			begin_run( rig );
			reset_run( rig );
			rig.m_demos.flush( );
			fs::remove( runs, error );
			rig.m_demos.remove( );
			const std::vector< std::string > there = files( rig );
			const std::string                last  = "fullgame/sp/20231114-221331_reset/01_sp_a1_intro1.dem";
			const std::vector< std::string > named = rows( rig );
			const bool                       closed =
			    std::count( there.begin( ), there.end( ), last ) == 1 && std::count( named.begin( ), named.end( ), last ) == 1;

			if( !( along && closed ) ) {
				std::printf( "  along=%d closed=%d\n", along, closed );
				print_names( "file", there );
				print_names( "row", named );
			}

			return along && closed;
		}

		// another program has a finished attempt's file open while the client closes and starts again: the demo is there
		// once, with its row and its time.
		bool test_held_open( ) {
			recording_rig_t rig{ "demos_held_open" };
			const fs::path  recording = demos_folder( rig ) / "recording";
			g_clock                   = 1700000000;

			std::error_code error;
			fs::create_directories( recording, error );
			rig.m_recorder.m_folder = recording;

			// Windows opens the file once it is there, and lets nobody rename or delete it.
			static std::ifstream held;

			if( !start_game( rig ) )
				return false;

			begin_map( rig, second_map );
			const std::string file = rig.m_recorder.file_path( );
			rig.m_demos.files( ).post( [ file ] {
				while( !held.is_open( ) )
					held.open( fs::u8path( file ), std::ios::binary );
			} );
			rig.m_events.dispatch( cm_timer_stop_event_t{ 665, 565, true } );
			const bool closed_held = start_again( rig );
			held.close( );

			const bool started = start_again( rig );
			const bool filed   = holds( rig, { "sp_a1_intro2_20231114-221320_9-41.dem" } );
			const bool tidy    = fs::is_empty( recording, error );
			const bool timed   = filed && demos::stored_demos( rig.m_store ).front( ).m_ticks == 565;

			if( !( closed_held && started && filed && tidy && timed ) )
				std::printf( "  held=%d started=%d filed=%d tidy=%d timed=%d\n", closed_held, started, filed, tidy, timed );

			return closed_held && started && filed && tidy && timed;
		}

		// -- the next start --

		// the game crashed as a run finished: its files are in both folders and have no rows. it is whole again at the
		// next start, with its time.
		bool test_lost_run( ) {
			recording_rig_t rig{ "demos_lost_run" };
			const fs::path  runs = demos_folder( rig ) / "fullgame/sp";
			g_clock              = 1700000100;

			write_demo( runs / "20231114-221320_26-08/01_sp_a1_intro1.dem", first_map );
			write_demo( runs / "20231114-221320_reset/02_sp_a1_intro2.dem", second_map );
			write_demo( runs / "20231114-221400_reset/01_sp_a1_intro1.dem", first_map );

			if( !start_game( rig ) )
				return false;

			rig.m_demos.flush( );
			const bool found = holds( rig, { "fullgame/sp/20231114-221320_26-08/01_sp_a1_intro1.dem",
			                                 "fullgame/sp/20231114-221320_26-08/02_sp_a1_intro2.dem",
			                                 "fullgame/sp/20231114-221400_reset/01_sp_a1_intro1.dem" } );

			// newest first: the reset one, then the finished one in reverse.
			const std::vector< demo_t > index = demos::stored_demos( rig.m_store );
			const bool                  known = index.size( ) == 3 && demos::reset_demo( index[ 0 ] ) &&
			                   index[ 1 ].m_ticks == 1565 && index[ 2 ].m_ticks == 1565 &&
			                   text_is( index[ 1 ].m_map, second_map ) && text_is( index[ 2 ].m_map, first_map ) &&
			                   !index[ 0 ].m_pb && index[ 1 ].m_pb && index[ 2 ].m_pb;

			if( !known )
				std::printf( "  %u rows, not as recorded\n", static_cast< unsigned >( index.size( ) ) );

			return found && known;
		}

		// an earlier version couldn't rename a run's folder, and its row names the place where the file should be. the file
		// gets there, and the row stays as it was: still a PB's, though the run was beaten since.
		bool test_earlier_run( ) {
			recording_rig_t   rig{ "demos_earlier_run" };
			const char* const file = "fullgame/sp/20231114-221320_26-08/01_sp_a1_intro1.dem";
			write_demo( demos_folder( rig ) / "fullgame/sp/20231114-221320_reset/01_sp_a1_intro1.dem", first_map );

			if( !rig.m_store.open( rig.m_user.c_str( ) ) )
				return false;

			demo_t row{ };
			copy_text( row.m_file, file );
			copy_text( row.m_map, first_map );
			row.m_ticks       = 1565;
			row.m_recorded_at = 1700000000;
			row.m_pb          = true;
			rig.m_store.record_demo( row );

			attempt_t faster{ };
			copy_text( faster.m_map, first_map );
			copy_text( faster.m_category, "fullgame:sp" );
			faster.m_result = attempt_result_t::finished;
			faster.m_ticks  = 1400;
			rig.m_store.record_attempt( faster, nullptr, 0 );

			if( !start_again( rig ) || !holds( rig, { file } ) )
				return false;

			const demo_t kept = demos::stored_demos( rig.m_store ).front( );

			return kept.m_pb && kept.m_ticks == 1565 && kept.m_recorded_at == 1700000000;
		}

		// the game crashed in the load after an attempt, before its row was written: the next start has it. a demo from
		// before the newest row may be a copy of the player's and stays without one.
		bool test_lost_attempt( ) {
			recording_rig_t rig{ "demos_lost_attempt" };
			g_clock = 1700000000;

			if( !start_game( rig ) )
				return false;

			begin_map( rig, second_map );
			rig.m_events.dispatch( restart_event_t{ second_map, 150 } );
			rig.m_demos.remove( );

			write_demo( demos_folder( rig ) / "sp_a1_intro3_20231114-221330_9-41_2.dem", third_map );
			write_demo( demos_folder( rig ) / "sp_a1_intro3_20231114-221310_9-41.dem", third_map );
			write_demo( demos_folder( rig ) / "a_friends_run.dem", third_map );

			return start_again( rig ) && rows( rig ) == std::vector< std::string >{
			                                                "sp_a1_intro2_20231114-221320_reset.dem",
			                                                "sp_a1_intro3_20231114-221330_9-41_2.dem" };
		}

		// the next start finds what was left where the game records. a recording that ended is kept, as the game may have
		// crashed before it was moved: with a note under the name in it, without one as a reset attempt. one that never
		// ended goes, and so does one that was filed as a copy. what isn't ours stays, and a new one takes no name of these.
		bool test_leftovers( ) {
			recording_rig_t rig{ "demos_leftovers" };
			g_clock                  = 1700000500;
			const fs::path recording = demos_folder( rig ) / "recording";

			// one cut off in the middle, one that ended, one with a note, one that is a demo already, and half a copy.
			write_demo( recording / "p2sr_sp_a1_intro2_1.dem", second_map, 0 );
			write_demo( recording / "p2sr_sp_a1_intro3_1_2.dem", third_map );
			write_demo( recording / "p2sr_sp_a1_intro2_3.dem", second_map );
			write_file( ( recording / "p2sr_sp_a1_intro2_3.dem.name" ).u8string( ), "sp_a1_intro2_20231114-221320_9-41.dem" );
			write_demo( recording / "p2sr_sp_a1_intro2_4.dem", second_map );
			write_file( ( recording / "p2sr_sp_a1_intro2_4.dem.name" ).u8string( ), "" );
			write_file( ( recording / "p2sr_sp_a1_intro2_5.dem.name" ).u8string( ), "a.dem" );
			write_file( ( recording / "p2sr_sp_a1_intro2_5.dem.part" ).u8string( ), "half" );
			write_demo( recording / "p2sr_sp_a1_intro2_6.dem", second_map );
			write_file( ( recording / "p2sr_sp_a1_intro2_6.dem.name" ).u8string( ), "../sp_a1_intro2_20231114-221320_9-41.dem" );

			write_demo( recording / "mine.dem", second_map );
			write_demo( recording / "p2sr_folder.dem" / "mine.dem", second_map );

			if( !start_game( rig ) )
				return false;

			rig.m_demos.flush( );
			begin_map( rig, second_map );
			const bool own_name = rig.m_recorder.m_names.back( ) == "p2sr_sp_a1_intro2_" + std::to_string( g_clock + 1 );
			rig.m_demos.remove( );

			// the one without a note has the time it ended, less its length.
			std::vector< std::string > there = files( rig );
			const auto                 reset = std::find_if( there.begin( ), there.end( ), []( const std::string& name ) {
                return starts_with( name, "sp_a1_intro3_" ) && ends_with( name, "_reset.dem" );
            } );
			const bool                 ended = reset != there.end( );

			if( ended )
				there.erase( reset );

			// the recording that this start made is there too.
			const std::int64_t               now   = g_clock;
			const bool                       kept  = there == std::vector< std::string >{ "recording/mine.dem", "recording/p2sr_folder.dem/mine.dem",
			                                                                              demos::file_name( second_map, 1700000000, 565 ),
			                                                                              demos::file_name( second_map, now, -1 ) };
			const std::vector< std::string > named = rows( rig );
			const bool                       index = named.size( ) == 3;
			std::error_code                  error;
			std::size_t                      left = 0;

			for( const fs::directory_entry& entry : fs::directory_iterator( recording, error ) )
				left += entry.exists( error ) ? 1 : 0;

			if( !( own_name && ended && kept && index && left == 2 ) ) {
				std::printf( "  own_name=%d ended=%d kept=%d index=%d left=%u\n", own_name, ended, kept, index,
				             static_cast< unsigned >( left ) );
				print_names( "file", there );
				print_names( "row", named );
			}

			return own_name && ended && kept && index && left == 2;
		}

		// -- the PB's demo, and the finish's --

		void store_attempt( Store& store, std::int32_t ticks ) {
			attempt_t attempt{ };
			copy_text( attempt.m_map, second_map );
			copy_text( attempt.m_category, "cm" );
			attempt.m_result = attempt_result_t::finished;
			attempt.m_ticks  = ticks;
			store.record_attempt( attempt, nullptr, 0 );
		}

		void store_pb_demo( Store& store, const char* file, std::int32_t ticks ) {
			demo_t demo{ };
			copy_text( demo.m_file, file );
			copy_text( demo.m_map, second_map );
			demo.m_ticks       = ticks;
			demo.m_recorded_at = ++g_clock;
			demo.m_pb          = true;
			store.record_demo( demo );
		}

		// the PB's demo is deleted: the PB before it doesn't take its place.
		bool test_pb_deleted( ) {
			recording_rig_t rig{ "demos_pb_deleted" };
			demo_t          pb{ };

			if( !rig.m_store.open( rig.m_user.c_str( ) ) )
				return false;

			store_attempt( rig.m_store, 600 );
			store_pb_demo( rig.m_store, "older.dem", 600 );
			store_attempt( rig.m_store, 565 );
			store_pb_demo( rig.m_store, "pb.dem", 565 );
			rig.reopen_store( );
			const bool found = demos::find_pb_demo( rig.m_store, second_map, pb ) && text_is( pb.m_file, "pb.dem" );

			rig.m_store.forget_demo( "pb.dem" );
			rig.reopen_store( );

			return found && !demos::find_pb_demo( rig.m_store, second_map, pb );
		}

		// a finish that wasn't recorded has nothing to watch, also after one that was.
		bool test_second_finish( ) {
			recording_rig_t rig{ "demos_second_finish" };
			g_clock = 1700000000;

			if( !start_game( rig ) )
				return false;

			begin_map( rig, second_map );
			rig.m_events.dispatch( cm_timer_stop_event_t{ 665, 565, true } );
			const bool watched = !rig.m_demos.finished_demo( ).empty( );

			// a savestate from before anything was recorded is loaded, and the player finishes again.
			rig.m_events.dispatch( cm_timer_stop_event_t{ 765, 600, true } );

			return watched && rig.m_demos.finished_demo( ).empty( );
		}

		constexpr test_t tests[]{
		    { "demos of other maps in a run", test_other_maps },
		    { "demos of another map after a load in a run", test_load_into_other_map },
		    { "demos of a run left in a load", test_left_in_load },
		    { "demos of two runs in one second", test_runs_in_one_second },
		    { "demos of two attempts in one second", test_attempts_in_one_second },
		    { "demos run folder open elsewhere", test_run_folder_open },
		    { "demos run that catches up", test_run_catches_up },
		    { "demos run file that can't be moved", test_run_file_stuck },
		    { "demos recording that can't be moved", test_recording_stuck },
		    { "demos recordings that wait over starts", test_waits_over_starts },
		    { "demos recordings that wait in the game", test_waits_in_game },
		    { "demos recording held open over a start", test_held_open },
		    { "demos of a run without rows", test_lost_run },
		    { "demos of a run an earlier version left", test_earlier_run },
		    { "demos of an attempt without a row", test_lost_attempt },
		    { "demos left where the game records", test_leftovers },
		    { "demos PB whose demo was deleted", test_pb_deleted },
		    { "demos second finish without a recording", test_second_finish },
		};
	}

	test_table_t demo_folder_tests( ) noexcept {
		return make_table( tests );
	}
}
