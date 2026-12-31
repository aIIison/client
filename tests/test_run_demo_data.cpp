#include "demo_support.h"
#include "demos/demo_stamps.h"
#include "demos/demos.h"
#include "demos/stamp_format.h"
#include "events.h"
#include "files.h"
#include "fullgame/fullgame.h"
#include "fullgame_test_support.h"
#include "os.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

// what the demos of a whole run say about it: the real timer, recording and demo data on one source of events.
namespace p2sr::tests {
	namespace {
		namespace fs = std::filesystem;

		using entries_t = std::vector< std::string >;

		// -- a game that plays a run --

		// the engine's recorder, for the recording and the data in it: a file per level.
		class RunRecorder final : public demos::DemoRecorder, public demos::StampSink {
		public:
			explicit RunRecorder( std::string folder ) : m_folder( std::move( folder ) ) {
			}

			bool start( const char* ) override {
				m_recording = true;
				return true;
			}

			void stop( ) override {
				const bool without_file = m_recording && !m_open;
				m_recording             = false;

				if( m_open )
					close( false );
				else if( without_file )
					undone( );
			}

			void set_recording_listener( const recording_listener_t& listener ) override {
				m_demos = listener;
			}

			bool ready( ) override {
				return m_open && m_ticks;
			}

			bool write( const void* data, std::size_t size ) override {
				add_custom( m_bytes, m_tick, static_cast< const std::uint8_t* >( data ), size );
				return true;
			}

			bool visit_variables( variable_fn_t, void* ) override {
				return true;
			}

			void set_variable_listener( variable_fn_t, void* ) override {
			}

			void set_file_listener( const file_listener_t& listener ) override {
				m_stamps = listener;
			}

			// the next level's sign-on closes the file.
			void sign_on_new( ) {
				if( m_open )
					close( true );
			}

			// the full update opens the next one: the data hears of it first, as in the client.
			void full_update( ) {
				if( !m_recording || m_open )
					return;

				m_open  = true;
				m_bytes = demo_bytes( "sp_a1_intro1", 60 );
				m_stamps.m_ready( m_stamps.m_context );

				if( m_demos.m_opened )
					m_demos.m_opened( m_demos.m_context );
			}

			bool m_ticks{ true };  // false: the open file's first tick is still to come

		private:
			void close( bool continues ) {
				if( m_stamps.m_closing )
					m_stamps.m_closing( m_stamps.m_context, continues );

				m_open = false;

				const std::string path = m_folder + "/" + std::to_string( ++m_files ) + ".dem";
				add_frame( m_bytes, sdk::dem_stop, m_tick );
				write_file( path, std::string( m_bytes.begin( ), m_bytes.end( ) ) );

				if( m_stamps.m_closed )
					m_stamps.m_closed( m_stamps.m_context, path.c_str( ), continues );

				if( m_demos.m_closed )
					m_demos.m_closed( m_demos.m_context, path.c_str( ), continues );
			}

			void undone( ) {
				if( m_stamps.m_undone )
					m_stamps.m_undone( m_stamps.m_context );

				if( m_demos.m_undone )
					m_demos.m_undone( m_demos.m_context, "" );
			}

			std::string                 m_folder;
			std::vector< std::uint8_t > m_bytes;
			std::int32_t                m_tick{ 2 };
			int                         m_files{ };
			bool                        m_recording{ };
			bool                        m_open{ };
			recording_listener_t        m_demos{ };
			file_listener_t             m_stamps{ };
		};

		// when a load's file opens: before the client hears of the map, as in the game, or after. or before it, with its
		// first tick only after the level's start.
		enum class file_opens_t {
			before_map,
			after_map,
			late_tick
		};

		std::int64_t g_run_start{ };

		// the timer's run, as the client tells the demo data of it.
		void run_of( void* timer, demos::stamp_run_t& run ) {
			run = demos::stamp_of( *static_cast< const fullgame::Timer* >( timer ), { }, false );
		}

		struct played_run_t {
			explicit played_run_t( const char* name, file_opens_t opens ) : m_folder( name ), m_opens( opens ) {
				m_demos.switch_to( true );
			}

			// the demos and their data hear of each event before the timer, as in the client.
			bool install( const char* category ) {
				demos::stamps_sources_t data{ };
				data.m_events         = &m_game.m_events;
				data.m_sink           = &m_recorder;
				data.m_client_library = os::executable_path( );
				data.m_files          = &m_demos.files( );
				data.m_state          = []( void*, demos::stamp_state_t& ) {};
				data.m_context        = &m_game.m_timer;
				data.m_run            = &run_of;

				demos::demos_sources_t recording{ };
				recording.m_events    = &m_game.m_events;
				recording.m_recorder  = &m_recorder;
				recording.m_folder    = m_folder.file( "demos" );
				recording.m_unix_time = []( ) { return ++g_run_start; };

				g_run_start = 1700000000;

				return m_data.install( data ) && m_demos.install( recording ) && m_game.install( nullptr ) &&
				       m_game.m_timer.set_category( category, false );
			}

			// a load, from the level's sign-on to its first frame.
			void load( const char* map, std::int32_t tick ) {
				m_game.m_state.m_loading = true;
				m_game.frame( 7 );
				m_recorder.sign_on_new( );
				m_recorder.m_ticks = m_opens != file_opens_t::late_tick;

				if( m_opens != file_opens_t::after_map )
					m_recorder.full_update( );

				std::snprintf( m_game.m_state.m_map, sizeof( m_game.m_state.m_map ), "%s", map );
				m_game.m_events.dispatch( map_loaded_event_t{ map } );
				m_recorder.full_update( );

				// the level runs. a recording that starts with it opens its file a few ticks later.
				m_game.m_state.m_loading = false;
				m_game.m_events.dispatch( level_start_event_t{ map, tick } );
				m_recorder.full_update( );
				m_recorder.m_ticks = true;
				m_game.frame( tick );
			}

			// the run's first map: 100 ticks of Container Ride.
			void play_ride( ) {
				load( "sp_a1_intro1", 0 );
				m_game.input( "camera_intro", "TeleportToView", "", 10 );
				m_game.level_end( 110 );
			}

			// each demo's timer entries and result, in play order; "unreadable" for a demo that doesn't verify.
			std::vector< entries_t > told( );

			// each demo's run id and splits so far, the same way: "a" for the first id met, "b" for the next.
			std::vector< entries_t > ids_and_splits( );

			// the demos of every run so far, in play order.
			std::vector< std::string > files( );

			TempFolder        m_folder;
			file_opens_t      m_opens;
			fullgame_rig_t    m_game;
			RunRecorder       m_recorder{ m_folder.path( ) };
			demos::Demos      m_demos;
			demos::DemoStamps m_data;
		};

		// -- what its demos say --

		std::vector< std::string > played_run_t::files( ) {
			m_data.flush_hashes( );
			m_demos.flush( );

			std::vector< std::string > found;
			const std::string          runs = m_folder.file( "demos/fullgame/" );

			for( const std::string& file : files_below( fs::u8path( runs ) ) )
				if( ends_with( file, ".dem" ) )
					found.push_back( runs + file );

			return found;
		}

		// "<event> <date and time> UTC <fields>" without the time.
		std::string without_time( const std::string& value ) {
			const std::size_t event = value.find( ' ' );
			const std::size_t utc   = value.find( " UTC " );

			if( event == std::string::npos || utc == std::string::npos )
				return value;

			return value.substr( 0, event ) + value.substr( utc + 4 );
		}

		std::vector< entries_t > played_run_t::told( ) {
			std::vector< entries_t > demos;

			for( const std::string& file : files( ) ) {
				entries_t&             entries = demos.emplace_back( );
				demos::stamp::report_t report;

				if( !demos::stamp::read_file( file, report ) || !demos::stamp::valid( report ) )
					entries.emplace_back( "unreadable" );

				for( const demos::stamp::entry_t& entry : report.m_entries ) {
					if( entry.m_type == demos::stamp::message_timer )
						entries.push_back( without_time( entry.m_value ) );
					else if( entry.m_type == demos::stamp::message_speedrun )
						entries.push_back( "result: " + entry.m_value );
				}
			}

			return demos;
		}

		std::vector< entries_t > played_run_t::ids_and_splits( ) {
			std::vector< entries_t >   demos;
			std::vector< std::string > ids;

			for( const std::string& file : files( ) ) {
				entries_t&             entries = demos.emplace_back( );
				demos::stamp::report_t report;
				demos::stamp::read_file( file, report );

				for( const demos::stamp::entry_t& entry : report.m_entries ) {
					if( entry.m_type == demos::stamp::message_splits )
						entries.push_back( entry.m_value );

					if( entry.m_type != demos::stamp::message_run_id )
						continue;

					// "<id> <category>"
					const std::string id    = entry.m_value.substr( 0, 32 );
					auto              known = std::find( ids.begin( ), ids.end( ), id );

					if( known == ids.end( ) )
						known = ids.insert( ids.end( ), id );

					entries.push_back( static_cast< char >( 'a' + ( known - ids.begin( ) ) ) + entry.m_value.substr( 32 ) );
				}
			}

			return demos;
		}

		// says what the demos have when it isn't what was expected.
		bool told_as( const std::vector< entries_t >& told, const std::vector< entries_t >& expected ) {
			if( told == expected )
				return true;

			for( std::size_t demo = 0; demo < told.size( ); ++demo ) {
				for( const std::string& entry : told[ demo ] )
					std::printf( "  demo %zu: %s\n", demo + 1, entry.c_str( ) );
			}

			return false;
		}

		const entries_t ride_demo{ "start fullgame 10 fullgame:sp sp_a1_intro1" };

		// -- the runs --

		// the moon shot ends the run on its last split: that split is in the last demo with the finish and the one
		// result, which has a time per demo.
		bool moon_shot_told( file_opens_t opens ) {
			played_run_t run{ "run_data_moon", opens };

			if( !run.install( "sp" ) )
				return false;

			run.play_ride( );
			run.load( "sp_a4_finale4", 0 );
			run.m_game.input( "@glados", "RunScriptCode", "BBPortalPlaced()", 90 );

			const entries_t last{ "split fullgame 0 100 100 Container Ride", "split fullgame 1 190 90 Finale 4",
			                      "finish fullgame 190",
			                      "result: Container Ride 100, Finale 4 90; total 190 ticks" };

			if( !told_as( run.told( ), { ride_demo, last } ) )
				return false;

			// both are the one run's. the splits so far are only in a demo the run goes on in.
			const entries_t between{ "a fullgame:sp", "Container Ride 100; total 100 ticks" };

			if( !told_as( run.ids_and_splits( ), { { "a fullgame:sp" }, between } ) )
				return false;

			// playing the run reads its demos' times from that result.
			const std::string           bytes = read_text( run.files( ).back( ) );
			const auto*                 data  = reinterpret_cast< const std::uint8_t* >( bytes.data( ) );
			std::vector< std::int32_t > times;

			return demos::stamp::run_segments( data, bytes.size( ), times ) &&
			       times == std::vector< std::int32_t >{ 100, 90 };
		}

		bool test_moon_shot_told( ) {
			return moon_shot_told( file_opens_t::before_map ) && moon_shot_told( file_opens_t::after_map ) &&
			       moon_shot_told( file_opens_t::late_tick );
		}

		// a chapter's run is over once the next map loads. a death's reload in it is no reset.
		bool chapter_told( file_opens_t opens ) {
			played_run_t run{ "run_data_chapter", opens };

			if( !run.install( "sp_ch2" ) )
				return false;

			run.load( "sp_a2_laser_intro", 0 );
			run.m_game.level_end( 20 );
			run.load( "sp_a2_laser_intro", 0 );
			run.m_game.level_end( 30 );

			for( const char* map : { "sp_a2_laser_stairs", "sp_a2_dual_lasers", "sp_a2_laser_over_goo",
			                         "sp_a2_catapult_intro", "sp_a2_trust_fling", "sp_a2_pit_flings",
			                         "sp_a2_fizzler_intro" } ) {
				run.load( map, 0 );
				run.m_game.level_end( 50 );
			}

			run.load( "sp_a2_sphere_peek", 0 );

			// the timer ended it at 400, and its last demo says so.
			const std::vector< entries_t > told = run.told( );

			if( run.m_game.m_timer.ticks( ) != 400 || told.size( ) != 10 || told.back( ).size( ) != 3 )
				return told_as( told, { } );

			const entries_t& last  = told.back( );
			const bool       ended = last[ 0 ] == "split fullgame 7 400 50 Fizzler Intro" &&
			                   last[ 1 ] == "finish fullgame 400" &&
			                   last[ 2 ].find( "Fizzler Intro 50; total 400 ticks" ) != std::string::npos;

			// the demos before it have the start and the other splits, and no end.
			std::size_t entries = 0;

			for( std::size_t demo = 0; demo + 1 < told.size( ); ++demo )
				entries += told[ demo ].size( );

			if( !ended || entries != 8 )
				return told_as( told, { } );

			// each demo names the run. each one a level began in has the splits before it; the reload's has none yet.
			const std::vector< entries_t > said = run.ids_and_splits( );
			bool                           grow = said[ 0 ].size( ) == 1 && said[ 1 ].size( ) == 2;

			for( const entries_t& demo : said )
				grow = grow && !demo.empty( ) && demo[ 0 ] == said[ 0 ][ 0 ];

			for( std::size_t demo = 2; demo + 1 < said.size( ); ++demo ) {
				const auto splits = static_cast< std::size_t >( demo - 1 );
				grow              = grow && said[ demo ].size( ) == 2 &&
				       std::count( said[ demo ][ 1 ].begin( ), said[ demo ][ 1 ].end( ), ',' ) + 1 ==
				           static_cast< std::ptrdiff_t >( splits );
			}

			return ( grow && said.back( ).size( ) == 1 ) || told_as( said, { } );
		}

		bool test_chapter_told( ) {
			return chapter_told( file_opens_t::before_map ) && chapter_told( file_opens_t::after_map );
		}

		// a coop run's level counts to its transition: the end of its video, 150 ticks later, is no reset.
		bool test_coop_run_told( ) {
			played_run_t run{ "run_data_coop", file_opens_t::before_map };
			Events&      events = run.m_game.m_events;
			events.set_available( event_t::coop_level_resume, true );
			events.set_available( event_t::coop_level_transition, true );
			run.m_game.m_state.m_coop_role = coop_role_t::host;

			if( !run.install( "coop_amc" ) )
				return false;

			// the calibration course, then the vault's film.
			run.load( "mp_coop_start", 0 );
			events.dispatch( coop_level_resume_event_t{ "mp_coop_start", 5 } );
			run.m_game.input( "teleport_start", "Enable", "", 10 );
			transition( run.m_game, 110 );
			run.m_game.level_end( 260 );

			run.load( "mp_coop_paint_longjump_intro", 0 );
			events.dispatch( coop_level_resume_event_t{ "mp_coop_paint_longjump_intro", 10 } );
			run.m_game.input( "vault-movie_outro", "PlayMovieForAllPlayers", "", 100 );

			return told_as( run.told( ),
			                { { "start fullgame 10 fullgame:coop_amc mp_coop_start" },
			                  { "split fullgame 0 100 100 Calibration Course",
			                    "split fullgame 1 190 90 Vault Entrance", "finish fullgame 190",
			                    "result: Calibration Course 100, Vault Entrance 90; total 190 ticks" } } );
		}

		// a reset on the second map is told there, once and without a result, and nothing of the run is in the next one.
		bool test_reset_told( ) {
			played_run_t run{ "run_data_reset", file_opens_t::before_map };

			if( !run.install( "sp" ) )
				return false;

			run.play_ride( );
			run.load( "sp_a1_intro2", 0 );
			run.m_game.frame( 90 );
			run.m_game.m_timer.reset_run( );
			run.m_game.level_end( 95 );

			// the next attempt, finished.
			run.play_ride( );
			run.load( "sp_a4_finale4", 0 );
			run.m_game.input( "@glados", "RunScriptCode", "BBPortalPlaced()", 40 );

			// each attempt has an id of its own, and nothing of the other's splits.
			const entries_t first{ "a fullgame:sp", "Container Ride 100; total 100 ticks" };
			const entries_t next{ "b fullgame:sp", "Container Ride 100; total 100 ticks" };

			if( !told_as( run.ids_and_splits( ), { { "a fullgame:sp" }, first, { "b fullgame:sp" }, next } ) )
				return false;

			return told_as( run.told( ),
			                { ride_demo,
			                  { "split fullgame 0 100 100 Container Ride", "reset fullgame 190" },
			                  ride_demo,
			                  { "split fullgame 0 100 100 Container Ride", "split fullgame 1 140 40 Finale 4",
			                    "finish fullgame 140",
			                    "result: Container Ride 100, Finale 4 40; total 140 ticks" } } );
		}

		// a reset during a load is told by the file the load opens. a load given up has no file for it.
		bool test_reset_in_load_told( ) {
			played_run_t run{ "run_data_reset_load", file_opens_t::before_map };

			if( !run.install( "sp" ) )
				return false;

			run.play_ride( );
			run.m_recorder.sign_on_new( );
			run.m_game.m_timer.reset_run( );
			const bool waits = run.m_demos.in_run( );
			run.load( "sp_a1_intro2", 0 );
			const bool over = !run.m_demos.in_run( ) && run.m_demos.recording( );
			run.m_game.level_end( 50 );

			run.play_ride( );
			run.m_recorder.sign_on_new( );
			run.m_game.m_timer.reset_run( );
			run.m_recorder.stop( );
			const bool given_up = !run.m_demos.in_run( ) && !run.m_demos.recording( );

			if( !( waits && over && given_up ) )
				std::printf( "  waits=%d over=%d given_up=%d\n", waits, over, given_up );

			const bool told = told_as( run.told( ), { ride_demo, { "reset fullgame 100" }, ride_demo } );

			return waits && over && given_up && told;
		}

		// a chamber's attempt in the middle of a run ends with its level, and the run goes on.
		bool test_attempt_in_run_told( ) {
			played_run_t run{ "run_data_attempt", file_opens_t::before_map };

			if( !run.install( "sp" ) )
				return false;

			run.play_ride( );
			run.load( "sp_a4_finale4", 0 );
			run.m_game.m_events.dispatch(
			    timer_start_event_t{ timer_kind_t::challenge_mode, "sp_a4_finale4", "cm", 0 } );
			run.m_game.level_end( 20 );
			run.load( "sp_a4_finale4", 0 );
			run.m_game.input( "@glados", "RunScriptCode", "BBPortalPlaced()", 90 );

			const std::vector< entries_t > told  = run.told( );
			const bool                     ended = !told.empty( ) && !told.back( ).empty( ) &&
			                   told.back( ).back( ) == "result: Container Ride 100, Finale 4 110; total 210 ticks";

			return ended || told_as( told, { } );
		}

		// a long run's splits don't fit one message: they are in several, and read as one list with every split.
		bool test_many_splits_told( ) {
			played_run_t run{ "run_data_many", file_opens_t::before_map };

			if( !run.install( "sp" ) )
				return false;

			run.play_ride( );

			for( int map = 0; map < 97; ++map ) {
				run.load( map % 2 == 0 ? "sp_a2_laser_over_goo" : "sp_a2_catapult_intro", 0 );
				run.m_game.level_end( 50 );
			}

			// the demo of the last level played has every split but its own.
			const std::string so_far = run.ids_and_splits( ).back( ).back( );

			// then the run ends, and playing it reads every split of it.
			run.load( "sp_a4_finale4", 0 );
			run.m_game.input( "@glados", "RunScriptCode", "BBPortalPlaced()", 90 );

			const std::string           bytes = read_text( run.files( ).back( ) );
			const auto*                 data  = reinterpret_cast< const std::uint8_t* >( bytes.data( ) );
			std::vector< std::int32_t > times;
			const bool                  read = demos::stamp::run_segments( data, bytes.size( ), times );

			const bool told = so_far.find( "Container Ride 100, " ) == 0 &&
			                  std::count( so_far.begin( ), so_far.end( ), ',' ) == 95 &&
			                  so_far.find( "; total 4850 ticks" ) != std::string::npos;

			if( !told || !read || times.size( ) != 99 ) {
				std::printf( "  %zu times, %s\n", times.size( ), so_far.c_str( ) );
				return false;
			}

			return times.front( ) == 100 && times[ 50 ] == 50 && times.back( ) == 90;
		}

		constexpr test_t tests[]{
		    { "run demo data many splits", test_many_splits_told },
		    { "run demo data moon shot", test_moon_shot_told },
		    { "run demo data chapter", test_chapter_told },
		    { "run demo data coop", test_coop_run_told },
		    { "run demo data reset", test_reset_told },
		    { "run demo data reset in a load", test_reset_in_load_told },
		    { "run demo data attempt in a run", test_attempt_in_run_told },
		};
	}

	const add_tests_t add{ tests };
}
