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

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

namespace p2sr::tests {
	namespace {
		namespace fs = std::filesystem;

		// the engine's recorder: one file per level, "<name>.dem", "<name>_2.dem" and on. a level's sign-on
		// closes the file and the next full update opens another; each lands in a fake game folder as it closes.
		class FakeRecorder final : public demos::DemoRecorder {
		public:
			explicit FakeRecorder( fs::path folder ) : m_folder( std::move( folder ) ) {
			}

			bool start( const char* name ) override {
				m_name = name;
				m_names.push_back( name );
				m_file      = 1;
				m_recording = true;
				m_open      = true;  // the full update it asks for comes in a few ticks
				++m_starts;

				return true;
			}

			void stop( ) override {
				++m_stops;

				if( m_open )
					close( false );

				m_recording = false;
			}

			void set_recording_listener( const recording_listener_t& listener ) override {
				m_listener = listener;
			}

			// a savestate load back into the recording it was saved in, which may have been stopped since; what else
			// records now never happened. false: it stays stopped.
			bool load_savestate( const std::string& saved ) {
				if( m_recording && m_name == saved )
					return true;

				if( m_recording )
					m_listener.m_undone( m_listener.m_context, m_open ? file_path( ).c_str( ) : "" );

				m_name      = saved;
				m_file      = 1;
				m_recording = m_listener.m_brought_back( m_listener.m_context );
				m_open      = m_recording;

				return m_recording;
			}

			// the open recording's file, as the engine has it on disk while it writes.
			std::string file_path( ) const {
				const std::string file = m_name + ( m_file > 1 ? "_" + std::to_string( m_file ) : "" ) + ".dem";
				return ( m_folder / file ).u8string( );
			}

			// SIGNONSTATE_NEW of the next level: the open file closes.
			void sign_on_new( ) {
				if( !m_open )
					return;

				close( true );
				++m_file;
				++m_continued;
			}

			// SIGNONSTATE_FULL: a recording going on opens its next file.
			void full_update( ) {
				m_open = m_recording;
			}

			// the engine stops the recording itself: a disconnect, `stop`.
			void engine_stop( ) {
				if( m_open )
					close( false );

				m_recording = false;
			}

			fs::path                   m_folder;
			std::string                m_name;
			std::vector< std::string > m_names;  // every recording's name, in order
			int                        m_starts{ };
			int                        m_stops{ };
			int                        m_continued{ };  // files closed with the recording going on
			bool                       m_recording{ };

		private:
			void close( bool continues ) {
				m_open = false;

				const std::string                 path  = file_path( );
				const std::vector< std::uint8_t > bytes = demo_bytes( "sp_a1_intro2", 565 );
				write_file( path, std::string( bytes.begin( ), bytes.end( ) ) );

				if( m_listener.m_closed )
					m_listener.m_closed( m_listener.m_context, path.c_str( ), continues );
			}

			int                  m_file{ };
			bool                 m_open{ };
			recording_listener_t m_listener{ };
		};

		std::int64_t g_clock{ 1700000000 };

		// the demos part over a fake recorder, a store and its own folder.
		struct recording_rig_t {
			explicit recording_rig_t( const char* name ) : m_folder( name ) {
				std::error_code error;
				fs::create_directories( m_root / "game", error );
			}

			// the store's writes land; then the next prune sees them.
			void reopen_store( ) {
				m_store.close( );
				m_store.open( m_user.c_str( ) );
			}

			TempFolder        m_folder;
			const fs::path    m_root{ fs::u8path( m_folder.path( ) ) };
			const std::string m_user{ m_root.u8string( ) };
			Events            m_events;
			Store             m_store;
			FakeRecorder      m_recorder{ m_root / "game" };
			demos::Demos      m_demos;
		};

		// a finished attempt: recorded, stopped at the finish, moved to its final name, a PB, and what Watch demo
		// plays; the level's end records nothing more and keeps it for Watch demo from the menu.
		bool records_finish( recording_rig_t& rig ) {
			const fs::path& root     = rig.m_root;
			Events&         events   = rig.m_events;
			FakeRecorder&   recorder = rig.m_recorder;
			demos::Demos&   demos    = rig.m_demos;
			game_state_t    state{ };
			state.m_interval_per_tick = default_interval_per_tick;

			// play the map to its finish.
			events.dispatch( frame_event_t{ 1, 0.0f, &state } );
			events.dispatch( level_start_event_t{ "sp_a1_intro2", 100 } );
			const bool started = demos.recording( ) && recorder.m_starts == 1 && demos.finished_demo( ).empty( );
			events.dispatch( cm_timer_stop_event_t{ 665, 565, true } );
			const fs::path first = root / "demos" / "sp_a1_intro2_20231114-221320_9-41.dem";
			demos.flush( );
			const std::string watched = demos.finished_demo( );

			const bool at_stop = !demos.recording( ) && recorder.m_stops == 1 && fs::u8path( watched ) == first &&
			                     fs::exists( first );

			// the file has the finish's time.
			demos::demo_header_t header{ };
			bool                 ok = started && at_stop && !fs::exists( root / "game" / "p2sr_sp_a1_intro2_1.dem" ) &&
			          demos::read_header( first.u8string( ), header ) && header.m_ticks == 565;

			// the level's end changes nothing.
			events.dispatch( level_end_event_t{ "sp_a1_intro2", 700 } );
			demos.flush( );
			ok = ok && recorder.m_stops == 1 && fs::exists( first ) && demos.finished_demo( ) == watched;

			if( !ok )
				std::printf( "  finish=%d\n", ok );

			return ok;
		}

		// so many attempts, a second apart, each recorded and reset.
		void reset_attempts( recording_rig_t& rig, int count ) {
			for( int attempt = 0; attempt < count; ++attempt ) {
				++g_clock;
				rig.m_events.dispatch( level_start_event_t{ "sp_a1_intro2", 100 } );
				rig.m_events.dispatch( restart_event_t{ "sp_a1_intro2", 150 } );
				rig.m_demos.flush( );
				rig.reopen_store( );
			}
		}

		// with two non-PB demos kept, three resets drop the oldest and never the PB.
		bool prunes_resets( recording_rig_t& rig ) {
			const fs::path& root  = rig.m_root;
			const fs::path  first = root / "demos" / "sp_a1_intro2_20231114-221320_9-41.dem";
			reset_attempts( rig, 3 );

			// the files that stayed.
			const bool pruned = fs::exists( first ) &&
			                    !fs::exists( root / "demos" / "sp_a1_intro2_20231114-221321_reset.dem" ) &&
			                    fs::exists( root / "demos" / "sp_a1_intro2_20231114-221322_reset.dem" ) &&
			                    fs::exists( root / "demos" / "sp_a1_intro2_20231114-221323_reset.dem" );

			// and their entries in the index.
			demo_t            index[ 8 ]{ };
			const std::size_t count   = rig.m_store.demos( "sp_a1_intro2", index, 8 );
			bool              pb_kept = false;

			for( std::size_t entry = 0; entry < count; ++entry )
				pb_kept = pb_kept || ( index[ entry ].m_pb && index[ entry ].m_ticks == 565 );

			const bool indexed = count == 3 && pb_kept;

			if( !( pruned && indexed ) )
				std::printf( "  pruned=%d indexed=%d (count %zu)\n", pruned, indexed, count );

			return pruned && indexed;
		}

		// nothing records beside another tool's recording, or when switched off.
		bool stays_off( recording_rig_t& rig ) {
			Events&       events   = rig.m_events;
			FakeRecorder& recorder = rig.m_recorder;
			demos::Demos& demos    = rig.m_demos;
			game_state_t  state{ };
			state.m_interval_per_tick = default_interval_per_tick;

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

			if( !( coexist && disabled ) )
				std::printf( "  coexist=%d disabled=%d\n", coexist, disabled );

			return coexist && disabled;
		}

		// attempts are recorded, named, indexed and pruned as they end.
		bool test_recording( ) {
			recording_rig_t rig{ "demos" };

			if( !rig.m_store.open( rig.m_user.c_str( ) ) ||
			    !rig.m_demos.install( { &rig.m_events, &rig.m_store, &rig.m_recorder, rig.m_user + "/demos", 2,
			                            []( ) { return g_clock; } } ) )
				return false;

			const bool passed = records_finish( rig ) && prunes_resets( rig ) && stays_off( rig );
			rig.m_demos.remove( );
			rig.m_store.close( );

			return passed;
		}

		std::int64_t g_finish_clock{ };

		// Watch demo plays the file filed at this attempt's finish, never an older one's, and nothing once a
		// restart or new map began another; a reset stopping the game's timer files nothing early.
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
			bool ok =
			    demos.install( { &events, nullptr, &recorder, user + "/demos", 0, []( ) { return g_finish_clock; } } );

			// a reset: the game's timer stops unfinished, the demo keeps recording.
			events.dispatch( level_start_event_t{ "sp_a1_intro2", 100 } );
			events.dispatch( cm_timer_stop_event_t{ 300, 200, false } );
			ok = ok && demos.recording( ) && recorder.m_stops == 0 && demos.finished_demo( ).empty( );
			events.dispatch( restart_event_t{ "sp_a1_intro2", 310 } );

			// the next attempt starts while the worker may still be moving the reset's file: it records under its
			// own name, so neither is lost, and finishes under its own start time.
			++g_finish_clock;
			events.dispatch( level_start_event_t{ "sp_a1_intro2", 100 } );
			events.dispatch( cm_timer_stop_event_t{ 665, 565, true } );
			demos.flush( );
			const fs::path finished = root / "demos" / "sp_a1_intro2_20231114-221321_9-41.dem";
			const bool     names    = recorder.m_names.size( ) == 2 && recorder.m_names[ 0 ] != recorder.m_names[ 1 ];
			ok                      = ok && names && !demos.recording( ) && recorder.m_stops == 2 &&
			     fs::u8path( demos.finished_demo( ) ) == finished && fs::exists( finished ) &&
			     fs::exists( root / "demos" / "sp_a1_intro2_20231114-221320_reset.dem" );

			// Restart on the panel: a new attempt, nothing to watch until it finishes.
			events.dispatch( restart_event_t{ "sp_a1_intro2", 700 } );
			ok = ok && demos.finished_demo( ).empty( ) && recorder.m_stops == 2;
			++g_finish_clock;
			events.dispatch( level_start_event_t{ "sp_a1_intro2", 100 } );
			ok = ok && demos.recording( ) && demos.finished_demo( ).empty( );

			demos.remove( );

			if( !ok )
				std::printf( "  stops=%d starts=%d finished=%s\n", recorder.m_stops, recorder.m_starts,
				             demos.finished_demo( ).c_str( ) );

			return ok;
		}

		// a savestate from before a finish, loaded: every way the attempt goes on has a demo of its own, and an attempt
		// the load took back leaves none.
		bool test_savestate_loads( ) {
			recording_rig_t rig{ "demos_savestates" };
			const fs::path  demos    = rig.m_root / "demos";
			Events&         events   = rig.m_events;
			FakeRecorder&   recorder = rig.m_recorder;
			g_clock                  = 1700000000;

			if( !rig.m_demos.install(
			        { &events, nullptr, &recorder, rig.m_user + "/demos", 0, []( ) { return g_clock; } } ) )
				return false;

			// saved in the first attempt, which then finishes.
			events.dispatch( level_start_event_t{ "sp_a1_intro2", 100 } );
			const std::string saved = recorder.m_name;
			events.dispatch( cm_timer_stop_event_t{ 665, 565, true } );

			// loaded: it records again, and the second finish has a demo of its own.
			++g_clock;
			bool resumed = recorder.load_savestate( saved ) && rig.m_demos.recording( ) &&
			               rig.m_demos.finished_demo( ).empty( );
			events.dispatch( cm_timer_stop_event_t{ 765, 665, true } );

			// a restart, and loaded in the attempt after it: that one never happened.
			++g_clock;
			events.dispatch( restart_event_t{ "sp_a1_intro2", 800 } );
			events.dispatch( level_start_event_t{ "sp_a1_intro2", 100 } );
			const std::string undone = recorder.file_path( );
			write_file( undone, "no end" );
			resumed = resumed && recorder.load_savestate( saved ) && rig.m_demos.recording( );
			events.dispatch( cm_timer_stop_event_t{ 865, 765, true } );

			// a normal restart: the next attempt is recorded under a new name and filed.
			++g_clock;
			events.dispatch( restart_event_t{ "sp_a1_intro2", 900 } );
			events.dispatch( level_start_event_t{ "sp_a1_intro2", 100 } );
			const bool fresh = rig.m_demos.recording( ) && recorder.m_name != saved;
			events.dispatch( restart_event_t{ "sp_a1_intro2", 950 } );
			rig.m_demos.flush( );

			const bool filed = fs::exists( demos / "sp_a1_intro2_20231114-221320_9-41.dem" ) &&
			                   fs::exists( demos / "sp_a1_intro2_20231114-221321_11-08.dem" ) &&
			                   fs::exists( demos / "sp_a1_intro2_20231114-221322_12-75.dem" ) &&
			                   fs::exists( demos / "sp_a1_intro2_20231114-221323_reset.dem" );
			const bool clean = !fs::exists( fs::u8path( undone ) ) && fs::is_empty( rig.m_root / "game" );

			// with auto demos off since, the recording stays stopped.
			rig.m_demos.set_enabled( false );
			const bool stays_stopped = !recorder.load_savestate( saved ) && !rig.m_demos.recording( );
			rig.m_demos.remove( );

			const bool ok = resumed && fresh && filed && clean && stays_stopped;
			if( !ok )
				std::printf( "  resumed=%d fresh=%d filed=%d clean=%d stays_stopped=%d\n", resumed, fresh, filed, clean,
				             stays_stopped );

			return ok;
		}

		// a demo in the index, the newest so far.
		void index_demo( Store& store, const std::string& file, const char* map, bool pb ) {
			demo_t demo{ };
			copy_text( demo.m_file, file );
			copy_text( demo.m_map, map );
			demo.m_ticks       = 565;
			demo.m_recorded_at = ++g_clock;
			demo.m_pb          = pb;
			store.record_demo( demo );
		}

		// a chamber's newest PB demo is found behind 200 resets, and neither a run's nor another chamber's is taken for
		// it.
		bool test_find_pb_demo( ) {
			recording_rig_t rig{ "demos_find_pb" };
			Store&          store = rig.m_store;
			const char*     map   = "sp_a1_intro1";
			demo_t          pb{ };

			if( !store.open( rig.m_user.c_str( ) ) || demos::find_pb_demo( store, map, pb ) )
				return false;

			// PBs, but none of this chamber.
			index_demo( store, "other.dem", "sp_a1_intro2", true );
			index_demo( store, "fullgame/sp/a_26-08/01_sp_a1_intro1.dem", map, true );
			rig.reopen_store( );
			const bool none = !demos::find_pb_demo( store, map, pb );

			// two of its own, then a run's and the resets.
			index_demo( store, "first_pb.dem", map, true );
			index_demo( store, "pb.dem", map, true );
			index_demo( store, "fullgame/sp/b_25-00/01_sp_a1_intro1.dem", map, true );

			for( int reset = 0; reset < 200; ++reset )
				index_demo( store, "reset_" + std::to_string( reset ) + ".dem", map, false );

			rig.reopen_store( );
			const bool found = demos::find_pb_demo( store, map, pb ) && std::strcmp( pb.m_file, "pb.dem" ) == 0;

			if( !( none && found ) )
				std::printf( "  none=%d found=%d (%s)\n", none, found, pb.m_file );

			return none && found;
		}

		std::int64_t g_run_clock{ };

		// one level: its full update (a recording going on opens its file
		// for it), it starts, plays and ends, and the next level's sign-on
		// closes the file.
		void play_level( Events& events, FakeRecorder& recorder, const char* map, std::int32_t tick ) {
			++g_run_clock;
			recorder.full_update( );
			events.dispatch( level_start_event_t{ map, tick } );
			events.dispatch( level_end_event_t{ map, tick + 500 } );
			recorder.sign_on_new( );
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

		// the finished run: one recording through three maps, stopped at the finish, in one folder.
		bool records_finished_run( recording_rig_t& rig, const fs::path& finished ) {
			const fs::path& root     = rig.m_root;
			Events&         events   = rig.m_events;
			FakeRecorder&   recorder = rig.m_recorder;
			demos::Demos&   demos    = rig.m_demos;

			// started on the first map.
			events.dispatch( level_start_event_t{ "sp_a1_intro1", 100 } );
			events.dispatch( timer_start_event_t{ timer_kind_t::fullgame, "sp_a1_intro1", "fullgame:sp", 160 } );
			const bool in_run = demos.recording( ) && demos.in_run( );

			// through the second.
			events.dispatch( level_end_event_t{ "sp_a1_intro1", 600 } );
			recorder.sign_on_new( );
			play_level( events, recorder, "sp_a1_intro2", 700 );
			const bool rolled = demos.recording( ) && recorder.m_recording && recorder.m_starts == 1 &&
			                    recorder.m_stops == 0 && recorder.m_continued == 2;

			// finished in the third.
			++g_run_clock;
			recorder.full_update( );
			events.dispatch( level_start_event_t{ "sp_a1_intro3", 1300 } );
			events.dispatch( timer_finish_event_t{ timer_kind_t::fullgame, 1565, 1.0f / 60.0f, 1565.0 / 60.0 } );
			const bool stopped = !demos.recording( ) && !demos.in_run( ) && recorder.m_starts == 1 &&
			                     recorder.m_stops == 1 && recorder.m_continued == 2;
			events.dispatch( level_end_event_t{ "sp_a1_intro3", 1800 } );
			demos.flush( );

			// the folder is named by the finish's time.
			const bool ok = in_run && rolled && stopped && recorder.m_stops == 1 &&
			                run_holds( finished,
			                           { "01_sp_a1_intro1.dem", "02_sp_a1_intro2.dem", "03_sp_a1_intro3.dem" } ) &&
			                !fs::exists( root / "demos" / "fullgame" / "sp" / "20231114-221320_reset" );

			if( !ok )
				std::printf( "  finished run=%d\n", ok );

			return ok;
		}

		// with one attempt kept beside the PB, the older of two reset folders goes whole.
		bool prunes_reset_runs( recording_rig_t& rig, const fs::path& finished ) {
			const fs::path& root     = rig.m_root;
			Events&         events   = rig.m_events;
			FakeRecorder&   recorder = rig.m_recorder;

			// two runs reset on their second map.
			for( int attempt = 0; attempt < 2; ++attempt ) {
				++g_run_clock;
				events.dispatch( level_start_event_t{ "sp_a1_intro1", 100 } );
				events.dispatch( timer_start_event_t{ timer_kind_t::fullgame, "sp_a1_intro1", "fullgame:sp", 160 } );
				events.dispatch( level_end_event_t{ "sp_a1_intro1", 600 } );
				recorder.sign_on_new( );
				play_level( events, recorder, "sp_a1_intro2", 700 );
				events.dispatch( timer_reset_event_t{ timer_kind_t::fullgame, 1040 } );
				rig.m_demos.flush( );
				rig.reopen_store( );
			}

			// the folders left, and the index's entries.
			const fs::path older = root / "demos" / "fullgame" / "sp" / "20231114-221323_reset";
			const fs::path newer = root / "demos" / "fullgame" / "sp" / "20231114-221325_reset";
			const bool     reset = !fs::exists( older ) &&
			                   run_holds( newer, { "01_sp_a1_intro1.dem", "02_sp_a1_intro2.dem" } ) &&
			                   fs::exists( finished / "03_sp_a1_intro3.dem" );

			demo_t            index[ 16 ]{ };
			const std::size_t count = rig.m_store.demos( nullptr, index, 16 );
			std::size_t       pbs   = 0;

			for( std::size_t entry = 0; entry < count; ++entry )
				pbs += index[ entry ].m_pb && index[ entry ].m_ticks == 1565 &&
				               std::strncmp( index[ entry ].m_file, "fullgame/sp/20231114-221320_26-08/", 34 ) == 0
				           ? 1
				           : 0;

			const bool indexed = count == 5 && pbs == 3 &&
			                     std::strcmp( index[ 0 ].m_file,
			                                  "fullgame/sp/20231114-221325_reset/02_sp_a1_intro2.dem" ) == 0;

			if( !( reset && indexed ) )
				std::printf( "  reset=%d indexed=%d (count %zu, pbs %zu)\n", reset, indexed, count, pbs );

			return reset && indexed;
		}

		// a run's demos over three maps go into one folder in play order, named by the time (or reset); one
		// recording through its loads, stopped only at the finish. each run is one attempt: the PB kept, the
		// oldest reset pruned whole.
		bool test_run_recording( ) {
			recording_rig_t rig{ "demos_run" };
			g_run_clock = 1700000000;

			if( !rig.m_store.open( rig.m_user.c_str( ) ) ||
			    !rig.m_demos.install( { &rig.m_events, &rig.m_store, &rig.m_recorder, rig.m_user + "/demos", 1,
			                            []( ) { return g_run_clock; } } ) )
				return false;

			const fs::path finished = rig.m_root / "demos" / "fullgame" / "sp" / "20231114-221320_26-08";

			if( !records_finished_run( rig, finished ) )
				return false;

			rig.reopen_store( );
			const bool pruned = prunes_reset_runs( rig, finished );

			// a challenge mode timer's events are no run's.
			Events&       events = rig.m_events;
			demos::Demos& demos  = rig.m_demos;
			events.dispatch( level_start_event_t{ "sp_a1_intro2", 100 } );
			events.dispatch( timer_start_event_t{ timer_kind_t::challenge_mode, "sp_a1_intro2", "cm", 100 } );
			const bool chamber = demos.recording( ) && !demos.in_run( );

			rig.m_demos.remove( );
			rig.m_store.close( );

			if( !chamber )
				std::printf( "  chamber=%d\n", chamber );

			return pruned && chamber;
		}

		// a run through one map, finished after ticks.
		void play_run( Events& events, std::int32_t ticks ) {
			events.dispatch( level_start_event_t{ "sp_a1_intro1", 100 } );
			events.dispatch( timer_start_event_t{ timer_kind_t::fullgame, "sp_a1_intro1", "fullgame:sp", 160 } );
			events.dispatch( timer_finish_event_t{ timer_kind_t::fullgame, ticks, 1.0f / 60.0f, ticks / 60.0 } );
		}

		std::string g_run_line;

		// a finished run's folder that can't get its time keeps its name, and a line says where the demos are. the
		// index has them there too, so Delete takes them.
		bool test_run_folder_refused( ) {
			recording_rig_t rig{ "demos_run_refused" };
			g_run_clock = 1700000000;
			g_run_line.clear( );

			demos::demos_sources_t sources{ };
			sources.m_events    = &rig.m_events;
			sources.m_store     = &rig.m_store;
			sources.m_recorder  = &rig.m_recorder;
			sources.m_folder    = rig.m_user + "/demos";
			sources.m_unix_time = []( ) { return g_run_clock; };
			sources.m_print     = []( void*, const char* line ) { g_run_line = line; };

			if( !rig.m_store.open( rig.m_user.c_str( ) ) || !rig.m_demos.install( sources ) )
				return false;

			// a folder with that time is there already, and not empty.
			const fs::path  runs = rig.m_root / "demos" / "fullgame" / "sp";
			std::error_code error;
			fs::create_directories( runs / "20231114-221320_26-08" / "kept", error );

			play_run( rig.m_events, 1565 );
			rig.m_demos.flush( );

			const bool said = g_run_line.find( "20231114-221320_reset" ) != std::string::npos;
			const bool kept = run_holds( runs / "20231114-221320_reset", { "01_sp_a1_intro1.dem" } );

			// the index has the run's time under the folder's old name.
			rig.reopen_store( );
			const char*                 file    = "fullgame/sp/20231114-221320_reset/01_sp_a1_intro1.dem";
			const std::vector< demo_t > index   = demos::stored_demos( rig.m_store );
			const bool                  indexed = index.size( ) == 1 && index[ 0 ].m_ticks == 1565 &&
			                     std::strcmp( index[ 0 ].m_file, file ) == 0;

			// Delete takes the run, and not the folder in its way.
			const bool deleted = rig.m_demos.delete_demo( file ) && run_holds( runs, { "20231114-221320_26-08" } );
			rig.reopen_store( );
			const bool gone = deleted && demos::stored_demos( rig.m_store ).empty( );

			if( !( said && indexed && gone ) )
				std::printf( "  indexed=%d gone=%d line: %s\n", indexed, gone, g_run_line.c_str( ) );

			return said && kept && indexed && gone;
		}

		// a run's recording goes on through a reload of its level; one the engine stops itself (a disconnect)
		// is filed and the next level records again. a reset ends the chain.
		bool test_run_through_loads( ) {
			const TempFolder folder{ "demos_run_loads" };
			const fs::path   root = fs::u8path( folder.path( ) );
			std::error_code  error;
			fs::create_directories( root / "game", error );
			const std::string user = root.u8string( );

			Events       events;
			FakeRecorder recorder( root / "game" );
			demos::Demos demos;
			g_run_clock = 1700000000;
			bool ok =
			    demos.install( { &events, nullptr, &recorder, user + "/demos", 0, []( ) { return g_run_clock; } } );

			events.dispatch( level_start_event_t{ "sp_a1_intro1", 100 } );
			events.dispatch( timer_start_event_t{ timer_kind_t::fullgame, "sp_a1_intro1", "fullgame:sp", 160 } );

			// a reload: the level ends, the file rolls over, the level restarts.
			events.dispatch( level_end_event_t{ "sp_a1_intro1", 400 } );
			recorder.sign_on_new( );
			recorder.full_update( );
			events.dispatch( restart_event_t{ "sp_a1_intro1", 100 } );
			events.dispatch( level_start_event_t{ "sp_a1_intro1", 100 } );
			ok = ok && demos.recording( ) && recorder.m_starts == 1 && recorder.m_stops == 0 &&
			     recorder.m_continued == 1;

			// a disconnect: the engine stops the recording; the next level records again, in the run.
			recorder.engine_stop( );
			events.dispatch( level_end_event_t{ "sp_a1_intro1", 300 } );
			ok = ok && !demos.recording( ) && demos.in_run( ) && recorder.m_stops == 0;
			events.dispatch( level_start_event_t{ "sp_a1_intro2", 100 } );
			ok = ok && demos.recording( ) && recorder.m_starts == 2;

			// the reset ends the chain.
			events.dispatch( timer_reset_event_t{ timer_kind_t::fullgame, 900 } );
			ok = ok && !demos.in_run( ) && recorder.m_stops == 1;
			demos.flush( );
			const fs::path run = root / "demos" / "fullgame" / "sp" / "20231114-221320_reset";

			ok = ok && run_holds( run, { "01_sp_a1_intro1.dem", "02_sp_a1_intro1.dem", "03_sp_a1_intro2.dem" } );

			demos.remove( );

			if( !ok )
				std::printf( "  starts=%d stops=%d continued=%d\n", recorder.m_starts, recorder.m_stops,
				             recorder.m_continued );

			return ok;
		}

		// a chapter run's folder holds its maps only: the map before, ended before its start, stays a demo of
		// its own. with nobody to ask, every run counts.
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
			bool ok     = store.open( user.c_str( ) ) && demos.install( { &events, &store, &recorder, user + "/demos", 0,
			                                                              []( ) { return g_run_clock; } } );

			// the chapter before, then chapter 2 from its first map's load to
			// its last map's end, which the timer sees when the next map loads.
			play_level( events, recorder, "sp_a2_intro", 100 );
			++g_run_clock;
			events.dispatch( level_start_event_t{ "sp_a2_laser_intro", 100 } );
			events.dispatch(
			    timer_start_event_t{ timer_kind_t::fullgame, "sp_a2_laser_intro", "fullgame:sp_ch2", 100 } );
			events.dispatch( level_end_event_t{ "sp_a2_laser_intro", 600 } );
			recorder.sign_on_new( );
			play_level( events, recorder, "sp_a2_laser_stairs", 100 );
			events.dispatch( map_loaded_event_t{ "sp_a2_dual_lasers" } );
			events.dispatch( timer_finish_event_t{ timer_kind_t::fullgame, 1000, 1.0f / 60.0f, 1000.0 / 60.0 } );

			// that load has no frame, and the index has the chapter's demos already.
			store.close( );
			ok = ok && store.open( user.c_str( ) ) && demos::stored_demos( store, "sp_a2_laser_stairs" ).size( ) == 1;

			// the next map is no part of it.
			play_level( events, recorder, "sp_a2_dual_lasers", 100 );
			demos.flush( );

			const fs::path chapter = root / "demos" / "fullgame" / "sp_ch2" / "20231114-221322_16-66";

			ok = ok && run_holds( chapter, { "01_sp_a2_laser_intro.dem", "02_sp_a2_laser_stairs.dem" } ) &&
			     fs::exists( root / "demos" / "sp_a2_intro_20231114-221321_reset.dem" ) &&
			     fs::exists( root / "demos" / "sp_a2_dual_lasers_20231114-221324_reset.dem" );
			store.close( );
			store.open( user.c_str( ) );

			demo_t            index[ 8 ]{ };
			const std::size_t count = store.demos( "sp_a2_laser_intro", index, 8 );
			const bool        pb    = count == 1 && index[ 0 ].m_pb && index[ 0 ].m_ticks == 1000;

			demos.remove( );
			store.close( );

			if( !( ok && pb ) )
				std::printf( "  ok=%d pb=%d (count %zu)\n", ok, pb, count );

			return ok && pb;
		}

		bool g_run_counts{ };

		// a run through one map, finished after ticks. the timer says whether it counts, and stores it then.
		void finish_run( recording_rig_t& rig, std::int32_t ticks, bool counts ) {
			g_run_counts = counts;
			++g_run_clock;

			play_run( rig.m_events, ticks );
			rig.m_events.dispatch( level_end_event_t{ "sp_a1_intro1", 1800 } );
			rig.m_demos.flush( );

			if( counts ) {
				attempt_t attempt{ };
				copy_text( attempt.m_map, "sp_a1_intro1" );
				copy_text( attempt.m_category, "fullgame:sp" );
				attempt.m_result = attempt_result_t::finished;
				attempt.m_ticks  = ticks;
				rig.m_store.record_attempt( attempt, nullptr, 0 );
			}

			rig.reopen_store( );
		}

		// a faster run that doesn't count isn't the PB, one that counts is, and the PB before it stays marked.
		bool test_run_pb( ) {
			recording_rig_t rig{ "demos_run_pb" };
			g_run_clock = 1700000000;

			demos::demos_sources_t sources{ };
			sources.m_events     = &rig.m_events;
			sources.m_store      = &rig.m_store;
			sources.m_recorder   = &rig.m_recorder;
			sources.m_folder     = rig.m_user + "/demos";
			sources.m_unix_time  = []( ) { return g_run_clock; };
			sources.m_run_counts = []( void* ) { return g_run_counts; };

			if( !rig.m_store.open( rig.m_user.c_str( ) ) || !rig.m_demos.install( sources ) )
				return false;

			finish_run( rig, 1500, true );
			finish_run( rig, 1000, false );
			finish_run( rig, 1200, true );

			// newest first.
			const std::vector< demo_t > index  = demos::stored_demos( rig.m_store );
			const bool                  marked = index.size( ) == 3 && index[ 0 ].m_pb && !index[ 1 ].m_pb && index[ 2 ].m_pb;

			if( !marked ) {
				for( const demo_t& demo : index )
					std::printf( "  %s pb=%d\n", demo.m_file, demo.m_pb );
			}

			return marked;
		}

		// the setting is added on first use, read as set, and rejects nothing it should keep.
		bool test_keep_setting( ) {
			Config             config;
			bool               ok      = demos::keep_setting( config ) == 100;
			const setting_id_t setting = config.find( "demos_keep" );
			ok                         = ok && setting != invalid_setting && config.set_integer( setting, 7 ) &&
			     demos::keep_setting( config ) == 7;

			return ok && config.set_integer( setting, 0 ) && demos::keep_setting( config ) == 0;
		}

		// how many files and folders are in folder?
		std::size_t entry_count( const fs::path& folder ) {
			std::error_code error;
			std::size_t     count = 0;

			for( fs::directory_iterator entry( folder, error ), end; entry != end; ++entry )
				++count;

			return count;
		}

		// a new number for Demos to keep counts from the next demo on; changing it deletes nothing.
		bool test_keep_follows( ) {
			recording_rig_t rig{ "demos_keep" };
			Config          config;
			const fs::path  demos = rig.m_root / "demos";
			g_clock               = 1700000000;

			if( !rig.m_store.open( rig.m_user.c_str( ) ) ||
			    !rig.m_demos.install( { &rig.m_events, &rig.m_store, &rig.m_recorder, rig.m_user + "/demos", 0,
			                            []( ) { return g_clock; } } ) ||
			    !rig.m_demos.follow_keep( config ) )
				return false;

			// lowered: the next demo takes the oldest ones along.
			const setting_id_t keep = config.find( "demos_keep" );
			reset_attempts( rig, 4 );
			config.set_integer( keep, 2 );
			rig.m_demos.flush( );
			const bool untouched = entry_count( demos ) == 4;
			reset_attempts( rig, 1 );
			const bool lowered = entry_count( demos ) == 2;

			// raised, then no limit.
			config.set_integer( keep, 3 );
			reset_attempts( rig, 2 );
			const bool raised = entry_count( demos ) == 3;
			config.set_integer( keep, 0 );
			reset_attempts( rig, 2 );
			const bool all = entry_count( demos ) == 5;

			// removed, it listens no more.
			rig.m_demos.remove( );
			config.set_integer( keep, 1 );

			const bool followed = untouched && lowered && raised && all && entry_count( demos ) == 5;

			if( !followed )
				std::printf( "  untouched=%d lowered=%d raised=%d all=%d\n", untouched, lowered, raised, all );

			return followed;
		}

		// -- deleting --

		// Demos over the rig's store and folder, with nothing that records.
		bool start_deleting( recording_rig_t& rig ) {
			demos::demos_sources_t sources{ };
			sources.m_events = &rig.m_events;
			sources.m_store  = &rig.m_store;
			sources.m_folder = rig.m_user + "/demos";

			return rig.m_store.open( rig.m_user.c_str( ) ) && rig.m_demos.install( sources );
		}

		// demos in the index, oldest first, with a file each.
		void add_demos( recording_rig_t& rig, const std::vector< std::string >& files ) {
			for( const std::string& file : files ) {
				const fs::path  path = rig.m_root / "demos" / fs::u8path( file );
				std::error_code error;
				fs::create_directories( path.parent_path( ), error );
				write_file( path.u8string( ), "demo" );
				index_demo( rig.m_store, file, "sp_a1_intro1", false );
			}

			rig.reopen_store( );
		}

		// does the index hold exactly these demos, newest first, as read back from disk?
		bool index_holds( recording_rig_t& rig, const std::vector< std::string >& files ) {
			rig.reopen_store( );
			std::vector< std::string > found;

			for( const demo_t& demo : demos::stored_demos( rig.m_store ) )
				found.emplace_back( demo.m_file );

			if( found != files ) {
				for( const std::string& file : found )
					std::printf( "  indexed %s\n", file.c_str( ) );
			}

			return found == files;
		}

		// Delete on one of a run's demos takes the whole run and its folder, and no other demo; what the player keeps
		// in the folder stays there.
		bool test_delete_run( ) {
			recording_rig_t rig{ "demos_delete_run" };
			demos::Demos&   demos = rig.m_demos;
			const fs::path  runs  = rig.m_root / "demos" / "fullgame" / "sp";

			if( !start_deleting( rig ) )
				return false;

			add_demos( rig, { "fullgame/sp/a_reset/01_a.dem", "fullgame/sp/a_reset/02_b.dem", "z.dem",
			                  "fullgame/sp/b_9-41/01_a.dem", "fullgame/sp/b_9-41/02_b.dem" } );

			const bool first = demos.delete_demo( "fullgame/sp/a_reset/02_b.dem" ) && !fs::exists( runs / "a_reset" ) &&
			                   index_holds( rig, { "fullgame/sp/b_9-41/02_b.dem", "fullgame/sp/b_9-41/01_a.dem",
			                                       "z.dem" } );

			// the player wrote a note in the second run's folder and took a demo out of it.
			std::error_code error;
			write_file( ( runs / "b_9-41" / "note.txt" ).u8string( ), "mine" );
			fs::remove( runs / "b_9-41" / "01_a.dem", error );
			const bool second = demos.delete_demo( "fullgame/sp/b_9-41/02_b.dem" ) &&
			                    run_holds( runs / "b_9-41", { "note.txt" } ) && index_holds( rig, { "z.dem" } );

			// a run whose folder the player deleted leaves the index all the same.
			add_demos( rig, { "fullgame/sp/c_reset/01_a.dem", "fullgame/sp/c_reset/02_b.dem" } );
			fs::remove_all( runs / "c_reset", error );
			const bool third = demos.delete_demo( "fullgame/sp/c_reset/01_a.dem" ) && index_holds( rig, { "z.dem" } );

			// a demo of its own goes alone.
			const bool alone = demos.delete_demo( "z.dem" ) && !fs::exists( rig.m_root / "demos" / "z.dem" ) &&
			                   index_holds( rig, { } );

			if( !( first && second && third && alone ) )
				std::printf( "  first=%d second=%d third=%d alone=%d\n", first, second, third, alone );

			return first && second && third && alone;
		}

		// a run that only goes in part keeps the rows of what is left, and the next try takes them.
		bool test_delete_run_in_part( ) {
			recording_rig_t rig{ "demos_delete_part" };
			const fs::path  run = rig.m_root / "demos" / "fullgame" / "sp" / "a_reset";

			if( !start_deleting( rig ) )
				return false;

			add_demos( rig, { "fullgame/sp/a_reset/01_a.dem", "fullgame/sp/a_reset/02_b.dem",
			                  "fullgame/sp/a_reset/03_c.dem" } );

			// a folder that isn't empty doesn't go like a file, on either system.
			const fs::path  stuck = run / "02_b.dem";
			std::error_code error;
			fs::remove( stuck, error );
			fs::create_directories( stuck / "kept", error );
			const bool part = !rig.m_demos.delete_demo( "fullgame/sp/a_reset/01_a.dem" ) &&
			                  run_holds( run, { "02_b.dem" } ) &&
			                  index_holds( rig, { "fullgame/sp/a_reset/02_b.dem" } );

			fs::remove_all( stuck, error );
			const bool rest = rig.m_demos.delete_demo( "fullgame/sp/a_reset/02_b.dem" ) && !fs::exists( run ) &&
			                  index_holds( rig, { } );

			if( !( part && rest ) )
				std::printf( "  part=%d rest=%d\n", part, rest );

			return part && rest;
		}

		// only a demo of the index is deleted, by the name it has there: no other file, no folder and nothing outside.
		bool test_delete_refused( ) {
			recording_rig_t rig{ "demos_delete_refused" };
			const fs::path  demos = rig.m_root / "demos";
			const fs::path  run   = demos / "fullgame" / "sp" / "a_reset";

			if( !start_deleting( rig ) )
				return false;

			// files the index doesn't know, among its demos and beside the folder.
			add_demos( rig, { "fullgame/sp/a_reset/01_a.dem", "z.dem" } );
			const fs::path others[]{ rig.m_root / "outside.dem", demos / "own.dem", run / "own.dem" };

			for( const fs::path& other : others )
				write_file( other.u8string( ), "mine" );

			const std::string outside = others[ 0 ].u8string( );
			const std::string inside  = ( demos / "z.dem" ).u8string( );

			const char* names[]{ "",
			                     ".",
			                     "..",
			                     "../outside.dem",
			                     "..\\outside.dem",
			                     "fullgame/../../outside.dem",
			                     outside.c_str( ),
			                     inside.c_str( ),
			                     "C:z.dem",
			                     "own.dem",
			                     "./z.dem",
			                     "z.dem/",
			                     "fullgame",
			                     "fullgame/sp/a_reset",
			                     "fullgame/sp/a_reset/",
			                     "fullgame/sp/a_reset/own.dem",
			                     "fullgame/sp/b/../a_reset/01_a.dem",
			                     "fullgame\\sp\\a_reset\\01_a.dem" };
			bool        refused = !rig.m_demos.delete_demo( nullptr );

			for( const char* name : names ) {
				if( !rig.m_demos.delete_demo( name ) )
					continue;

				std::printf( "  deleted \"%s\"\n", name );
				refused = false;
			}

			// everything is still there.
			const bool files = fs::exists( others[ 0 ] ) && run_holds( demos, { "fullgame", "own.dem", "z.dem" } ) &&
			                   run_holds( run, { "01_a.dem", "own.dem" } );

			return refused && files && index_holds( rig, { "z.dem", "fullgame/sp/a_reset/01_a.dem" } );
		}

		// even an index that names a file outside the demos folder has nothing deleted there, neither by Delete nor by
		// the clean-up.
		bool test_delete_outside( ) {
			recording_rig_t rig{ "demos_delete_outside" };
			const fs::path  outside = rig.m_root / "outside.dem";
			g_clock                 = 1700000000;

			if( !rig.m_store.open( rig.m_user.c_str( ) ) ||
			    !rig.m_demos.install( { &rig.m_events, &rig.m_store, &rig.m_recorder, rig.m_user + "/demos", 1,
			                            []( ) { return g_clock; } } ) )
				return false;

			const std::vector< std::string > names{ "../outside.dem", "fullgame/../../outside.dem",
			                                        "fullgame/sp/../../../outside.dem", outside.u8string( ) };
			add_demos( rig, names );
			bool refused = true;

			for( const std::string& name : names )
				refused = refused && !rig.m_demos.delete_demo( name.c_str( ) );

			// two resets with one kept: all of these are over the limit. what isn't deleted keeps its row.
			reset_attempts( rig, 2 );

			const bool kept = fs::exists( outside ) &&
			                  index_holds( rig, { "sp_a1_intro2_20231114-221326_reset.dem", names[ 3 ], names[ 2 ],
			                                      names[ 1 ], names[ 0 ] } );

			if( !( refused && kept ) )
				std::printf( "  refused=%d kept=%d\n", refused, kept );

			return refused && kept;
		}

		// the clean-up deletes the files on the worker, and their rows go with the next frame, on the game thread.
		bool test_clean_up_rows( ) {
			recording_rig_t rig{ "demos_clean_up_rows" };
			g_clock = 1700000000;

			if( !rig.m_store.open( rig.m_user.c_str( ) ) ||
			    !rig.m_demos.install( { &rig.m_events, &rig.m_store, &rig.m_recorder, rig.m_user + "/demos", 1,
			                            []( ) { return g_clock; } } ) )
				return false;

			// a second reset, with one kept: the first one's file goes.
			reset_attempts( rig, 1 );
			++g_clock;
			rig.m_events.dispatch( level_start_event_t{ "sp_a1_intro2", 100 } );
			rig.m_events.dispatch( restart_event_t{ "sp_a1_intro2", 150 } );
			rig.m_demos.files( ).flush( );
			rig.reopen_store( );
			const bool file_gone = entry_count( rig.m_root / "demos" ) == 1 &&
			                       demos::stored_demos( rig.m_store ).size( ) == 2;

			const game_state_t state{ };
			rig.m_events.dispatch( frame_event_t{ 1, 0.0f, &state } );

			return file_gone && index_holds( rig, { "sp_a1_intro2_20231114-221322_reset.dem" } );
		}

		// a finished run goes into the index once its folder has its name, so a row never leads to a folder that isn't
		// there.
		bool test_run_rows( ) {
			std::mutex         gate;
			recording_rig_t    rig{ "demos_run_rows" };
			const game_state_t state{ };
			g_run_clock = 1700000000;

			if( !rig.m_store.open( rig.m_user.c_str( ) ) ||
			    !rig.m_demos.install( { &rig.m_events, &rig.m_store, &rig.m_recorder, rig.m_user + "/demos", 0,
			                            []( ) { return g_run_clock; } } ) )
				return false;

			// two runs finish while the worker is busy.
			std::unique_lock busy{ gate };
			rig.m_demos.files( ).post( [ &gate ] { const std::lock_guard wait{ gate }; } );
			play_run( rig.m_events, 1565 );
			++g_run_clock;
			play_run( rig.m_events, 1200 );
			rig.m_events.dispatch( frame_event_t{ 1, 0.0f, &state } );
			const bool none = index_holds( rig, { } );

			// then their folders get their names, and the next frame has both.
			busy.unlock( );
			rig.m_demos.files( ).flush( );
			rig.m_events.dispatch( frame_event_t{ 2, 0.0f, &state } );

			return none && index_holds( rig, { "fullgame/sp/20231114-221321_20-00/01_sp_a1_intro1.dem",
			                                   "fullgame/sp/20231114-221320_26-08/01_sp_a1_intro1.dem" } );
		}

		// what is in the way of the folder's new name only for a moment doesn't cost the run its name.
		bool test_run_folder_held( ) {
			recording_rig_t rig{ "demos_run_held" };
			g_run_clock = 1700000000;

			if( !rig.m_store.open( rig.m_user.c_str( ) ) ||
			    !rig.m_demos.install( { &rig.m_events, &rig.m_store, &rig.m_recorder, rig.m_user + "/demos", 0,
			                            []( ) { return g_run_clock; } } ) )
				return false;

			// a folder with that name, which goes while the worker tries.
			const std::string folder = "fullgame/sp/20231114-221320_26-08";
			const fs::path    named  = rig.m_root / "demos" / folder;
			std::error_code   error;
			fs::create_directories( named / "held", error );
			play_run( rig.m_events, 1565 );
			std::this_thread::sleep_for( std::chrono::milliseconds{ 20 } );
			fs::remove_all( named, error );
			rig.m_demos.flush( );

			return run_holds( named, { "01_sp_a1_intro1.dem" } ) &&
			       index_holds( rig, { folder + "/01_sp_a1_intro1.dem" } );
		}

		// the game quits at a run's finish, without another frame.
		bool quits_at_finish( bool refused ) {
			recording_rig_t rig{ "demos_run_quit" };
			const fs::path  demos = rig.m_root / "demos";
			g_clock               = 1600000000;
			g_run_clock           = 1700000000;

			if( !rig.m_store.open( rig.m_user.c_str( ) ) ||
			    !rig.m_demos.install( { &rig.m_events, &rig.m_store, &rig.m_recorder, rig.m_user + "/demos", 1,
			                            []( ) { return g_run_clock; } } ) )
				return false;

			// one more than is kept, and maybe a folder in the way of the run's new name.
			add_demos( rig, { "older.dem", "old.dem" } );
			std::error_code error;

			if( refused )
				fs::create_directories( demos / "fullgame/sp/20231114-221320_26-08/kept", error );

			play_run( rig.m_events, 1565 );
			rig.m_demos.remove( );

			// the index has the run where it is, and the clean-up is done.
			const std::string folder = refused ? "fullgame/sp/20231114-221320_reset" : "fullgame/sp/20231114-221320_26-08";

			return run_holds( demos / folder, { "01_sp_a1_intro1.dem" } ) && !fs::exists( demos / "older.dem" ) &&
			       index_holds( rig, { folder + "/01_sp_a1_intro1.dem", "old.dem" } );
		}

		// quitting right after a finish loses nothing, whether the run's folder could be renamed or not.
		bool test_run_quit( ) {
			return quits_at_finish( false ) && quits_at_finish( true );
		}

		// a reset attempt's demo has no finish to show, whatever the player calls its file.
		bool test_watched_reset( ) {
			recording_rig_t   rig{ "demos_watched_reset" };
			const std::string folder = rig.m_user + "/demos";
			const std::string path   = folder + "/my try.dem";
			timer::Timer      timer;
			demos::WatchedRun watched;

			if( !start_deleting( rig ) || !timer.install( { &rig.m_events, &rig.m_store, nullptr } ) ||
			    !watched.install( { &timer, &rig.m_store, folder, rig.m_user } ) )
				return false;

			// 565 ticks long, and only the index knows that it was a reset.
			const std::vector< std::uint8_t > bytes = demo_bytes( "sp_a1_intro2", 565 );
			write_file( path, std::string( bytes.begin( ), bytes.end( ) ) );
			demo_t reset{ };
			copy_text( reset.m_file, "my try.dem" );
			copy_text( reset.m_map, "sp_a1_intro2" );
			rig.m_store.record_demo( reset );
			rig.reopen_store( );

			const bool watching = watched.watch( path.c_str( ) );
			watched.flush( );

			// played to its end and past it, the time runs on.
			game_state_t state{ };
			state.m_interval_per_tick = default_interval_per_tick;
			state.m_demo_playback     = true;
			copy_text( state.m_map, "sp_a1_intro2" );

			for( std::int32_t tick = 100; tick <= 700; tick += 200 ) {
				state.m_tick = tick;
				rig.m_events.dispatch( frame_event_t{ static_cast< std::uint64_t >( tick ), 0.016f, &state } );
			}

			const bool running = timer.state( ) == timer::timer_state_t::running && timer.ticks( ) == 600;

			if( !( watching && running ) )
				std::printf( "  watching=%d running=%d ticks=%d\n", watching, running, timer.ticks( ) );

			return watching && running;
		}

		// which of a demo's commands are blocked. names match without
		// case, an entry matches every name it starts; input commands and
		// coop timing's always run; off blocks nothing and all everything else.
		bool test_command_matching( ) {
			using mode_t                             = demos::command_block_t;
			const std::vector< std::string > list    = demos::parse_command_list( demos::default_blocked_commands );
			const auto                       blocked = [ & ]( mode_t mode, const char* statement ) {
                return demos::command_blocked( mode, list, statement );
			};

			const bool prefixes = blocked( mode_t::list, "exec autoexec" ) &&
			                      blocked( mode_t::list, "  BIND mouse1 +attack" ) &&
			                      blocked( mode_t::list, "bindtoggle x" ) && blocked( mode_t::list, "unbindall" ) &&
			                      blocked( mode_t::list, "m_yaw 0.022" ) && blocked( mode_t::list, "sensitivity 2" ) &&
			                      blocked( mode_t::list, "p2sr_feature hud 0" ) &&
			                      blocked( mode_t::list, "sv_cheats 1" ) && blocked( mode_t::list, "disconnect" ) &&
			                      !blocked( mode_t::list, "echo hi" ) && !blocked( mode_t::list, "say exec" ) &&
			                      !blocked( mode_t::list, "mat_fullbright 1" ) && !blocked( mode_t::list, "ex" ) &&
			                      !blocked( mode_t::list, "" ) && !blocked( mode_t::list, "   " );

			// the default list never blocks input, nor does "all" or a list
			// that names it.
			const std::vector< std::string > named = demos::parse_command_list( "+jump, -jump +forward" );

			bool input = named.empty( ) && demos::input_command( "+forward" ) && demos::input_command( " -jump 32" ) &&
			             !demos::input_command( "-" ) && !demos::input_command( "forward" );

			for( const char* command : { "+forward", "-forward", "+jump", "-jump", "+attack 107", "-duck", "+use" } )
				input = input && !blocked( mode_t::list, command ) && !blocked( mode_t::all, command );

			bool kept = true;

			for( const char* command : demos::kept_commands )
				kept = kept && !blocked( mode_t::all, command ) &&
				       !demos::command_blocked( mode_t::list, { "playvideo", "stop_", "ss_" }, command );

			kept = kept && blocked( mode_t::all, "playvideo intro" );

			const bool modes = !blocked( mode_t::off, "exec autoexec" ) && blocked( mode_t::all, "echo hi" ) &&
			                   blocked( mode_t::all, "mat_fullbright 1" ) &&
			                   !demos::command_blocked( mode_t::list, { }, "exec autoexec" );

			// a line is filtered statement by statement; a ';' in quotes doesn't split it.
			char       out[ 64 ]{ };
			const bool lines =
			    demos::filter_command_line( mode_t::list, list, "echo a; exec x;+jump", out, sizeof( out ) ) == 1 &&
			    std::strcmp( out, "echo a;+jump" ) == 0 &&
			    demos::filter_command_line( mode_t::list, list, "echo \"a; exec x\"", out, sizeof( out ) ) == 0 &&
			    demos::filter_command_line( mode_t::list, list, "exec x; bind k y", out, sizeof( out ) ) == 2 &&
			    out[ 0 ] == '\0' &&
			    demos::filter_command_line( mode_t::off, list, "exec x", out, sizeof( out ) ) == 0 &&
			    demos::filter_command_line( mode_t::all, list, "echo a; ss_force_primary_fullscreen 0", out,
			                                sizeof( out ) ) == 1 &&
			    std::strcmp( out, " ss_force_primary_fullscreen 0" ) == 0 &&
			    demos::filter_command_line( mode_t::list, list, "exec x; echo aaaaaaaaaa", out, 8 ) == 2 &&
			    out[ 0 ] == '\0';

			if( !( prefixes && input && kept && modes && lines ) )
				std::printf( "  prefixes=%d input=%d kept=%d modes=%d lines=%d out=%s\n", prefixes, input, kept, modes,
				             lines, out );

			return prefixes && input && kept && modes && lines;
		}

		// the two settings' ids, and the block they steer.
		struct command_settings_t {
			Config              m_config;
			demos::CommandBlock m_block;
			setting_id_t        m_mode{ };
			setting_id_t        m_list{ };
		};

		// all by default, and a saved choice stays what it was.
		bool command_block_defaults( command_settings_t& settings, settings::SettingsModel& model ) {
			demos::CommandBlock& block     = settings.m_block;
			const bool           installed = block.mode( ) == demos::command_block_t::all &&
			                       block.list( ) == demos::parse_command_list( demos::default_blocked_commands ) &&
			                       !block.list( ).empty( );

			// all by default: only input and what coop timing needs run.
			const char* exec       = "exec autoexec";
			const char* timing     = "stop_transition_videos_fadeout 1";
			const bool  default_on = block.filter( exec )[ 0 ] == '\0' && block.filter( "echo hi" )[ 0 ] == '\0' &&
			                        std::strcmp( block.filter( "+jump" ), "+jump" ) == 0 &&
			                        block.filter( timing ) == timing;

			// a saved choice stays what it was.
			const bool listed = model.choose( settings.m_mode, 1 ) && block.mode( ) == demos::command_block_t::list &&
			                    std::strcmp( block.filter( "echo hi" ), "echo hi" ) == 0 &&
			                    block.install( settings.m_config ) && block.mode( ) == demos::command_block_t::list;

			if( !( installed && default_on && listed ) )
				std::printf( "  installed=%d default_on=%d listed=%d\n", installed, default_on, listed );

			return installed && default_on && listed;
		}

		// edits through the settings screen's model steer the block.
		bool command_block_edits( command_settings_t& settings, settings::SettingsModel& model ) {
			demos::CommandBlock& block = settings.m_block;
			const setting_id_t   mode  = settings.m_mode;
			const setting_id_t   list  = settings.m_list;
			const char*          exec  = "exec autoexec";

			// the player edits the list: an entry added, one taken out.
			const bool edited = model.set_value( list, "Echo, bind  ,+jump" ) &&
			                    block.list( ) == std::vector< std::string >{ "echo", "bind" } &&
			                    block.filter( exec ) == exec && block.filter( "echo hi" )[ 0 ] == '\0' &&
			                    std::strcmp( block.filter( "+jump" ), "+jump" ) == 0;

			// a long list shows whole in its row.
			model.rebuild( );
			bool shown = false;

			for( std::size_t row = 0; row < *model.row_count( ); ++row )
				shown = shown || ( model.rows( )[ row ].m_id == static_cast< std::int32_t >( list ) &&
				                   std::strcmp( model.rows( )[ row ].m_value, "Echo, bind  ,+jump" ) == 0 );

			// reset, the other modes, then the block is removed.
			const bool reset = model.reset( list ) &&
			                   block.list( ) == demos::parse_command_list( demos::default_blocked_commands );
			const bool modes = model.choose( mode, 2 ) && block.mode( ) == demos::command_block_t::all &&
			                   block.filter( "echo hi" )[ 0 ] == '\0' && model.choose( mode, 0 ) &&
			                   block.mode( ) == demos::command_block_t::off && block.filter( exec ) == exec;
			block.remove( );
			const bool removed = block.mode( ) == demos::command_block_t::off && block.filter( exec ) == exec;

			if( !( edited && shown && reset && modes && removed ) )
				std::printf( "  edited=%d shown=%d reset=%d modes=%d removed=%d\n", edited, shown, reset, modes,
				             removed );

			return edited && shown && reset && modes && removed;
		}

		// the Demos section's two settings, on with the default list,
		// and edits through the settings screen's model that the block follows.
		bool test_command_settings( ) {
			command_settings_t   settings;
			demos::CommandBlock& block = settings.m_block;

			if( !block.install( settings.m_config ) )
				return false;

			settings.m_mode = settings.m_config.find( demos::CommandBlock::mode_setting );
			settings.m_list = settings.m_config.find( demos::CommandBlock::list_setting );
			settings::SettingsModel model( settings.m_config );

			if( !command_block_defaults( settings, model ) || !command_block_edits( settings, model ) )
				return false;

			// a client started again finds its settings and their values.
			demos::CommandBlock again;
			const bool          kept = again.install( settings.m_config ) && again.mode( ) == demos::command_block_t::off;

			return kept;
		}

		constexpr test_t tests[]{
		    { "demos recording", test_recording },
		    { "demos finished demo", test_finished_demo },
		    { "demos savestate loads", test_savestate_loads },
		    { "demos find the PB demo", test_find_pb_demo },
		    { "demos run recording", test_run_recording },
		    { "demos run folder refused", test_run_folder_refused },
		    { "demos chapter run", test_chapter_run },
		    { "demos run pb", test_run_pb },
		    { "demos run through loads", test_run_through_loads },
		    { "demos keep setting", test_keep_setting },
		    { "demos keep follows", test_keep_follows },
		    { "demos delete a run", test_delete_run },
		    { "demos delete a run in part", test_delete_run_in_part },
		    { "demos delete refused", test_delete_refused },
		    { "demos delete outside", test_delete_outside },
		    { "demos clean-up rows", test_clean_up_rows },
		    { "demos run rows", test_run_rows },
		    { "demos run folder held", test_run_folder_held },
		    { "demos run quit at its finish", test_run_quit },
		    { "demos watched reset", test_watched_reset },
		    { "demos command matching", test_command_matching },
		    { "demos command settings", test_command_settings },
		};
	}

	// demo recording tests go here, in this file only.
	test_table_t demo_recording_tests( ) noexcept {
		return make_table( tests );
	}
}
