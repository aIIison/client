#include "demo_support.h"
#include "demos/demo_stamps.h"
#include "demos/stamp_summary.h"
#include "events.h"
#include "run/ghost.h"
#include "test_support.h"
#include "tests.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

// whether a demo has every message the client had for it, and says so when it doesn't: what waits across a load, a write
// the engine refuses, one that is too long, and an end that never came. every file here is signed and valid.
namespace p2sr::tests {
	namespace {
		namespace stamp = demos::stamp;

		// stamps that record a run over several files, each read back as it closes.
		class Recording {
		public:
			Recording( ) {
				g_stamp_clock = 1700000000000;

				demos::stamps_sources_t sources = stamp_sources( m_events, m_sink );
				sources.m_unix_milliseconds     = []( ) { return g_stamp_clock; };
				sources.m_context               = this;
				sources.m_state                 = &state_now;
				sources.m_run                   = &run_now;
				sources.m_incomplete            = &told_incomplete;

				m_installed = m_stamps.install( sources );
				m_stamps.flush_hashes( );
				m_game.m_interval_per_tick = default_interval_per_tick;
				m_events.dispatch( map_loaded_event_t{ "sp_a1_intro1" } );
			}

			void open( ) {
				m_sink.m_takes = true;
				m_sink.m_tick  = 2;
				m_sink.open( );
			}

			// the file is there, and its first tick isn't yet. the engine would take a write all the same.
			void open_early( ) {
				m_sink.m_takes = false;
				m_sink.m_tick  = -1;
				m_sink.open( );
			}

			void frame( std::int32_t tick ) {
				g_stamp_clock += 10;
				m_sink.m_tick = tick;
				m_game.m_tick = tick;
				m_events.dispatch( frame_event_t{ static_cast< std::uint64_t >( tick ), 0.01f, &m_game } );
			}

			// the ghost's row, as the client applies it.
			void set_ghost( bool on ) {
				m_ghost = on;
				m_stamps.state_changed( );
			}

			void variable( const char* value ) {
				m_sink.m_listener( m_sink.m_context, "probe", value );
			}

			void start_run( ) {
				m_events.dispatch(
				    timer_start_event_t{ timer_kind_t::fullgame, "sp_a1_intro1", "fullgame:sp", 10 } );
			}

			void split( int index ) {
				m_events.dispatch(
				    timer_split_event_t{ timer_kind_t::fullgame, "Door", index, 10 + index * 10, 10, true } );
			}

			// the file closes, and nothing takes data until the next one opens.
			stamp::report_t close( bool continues ) {
				const std::string path = m_folder.file( "demo.dem" );
				stamp::report_t   report;

				m_sink.close( path, continues );
				m_sink.m_takes = false;
				m_stamps.flush_hashes( );
				m_valid = stamp::read_file( path, report ) && stamp::valid( report ) && m_valid;

				return report;
			}

			bool valid( ) const noexcept {
				return m_installed && m_valid;
			}

			// how often the player was told that a demo is incomplete.
			int told( ) const noexcept {
				return m_told;
			}

			Events            m_events;
			FakeSink          m_sink;
			game_state_t      m_game{ };
			demos::DemoStamps m_stamps;

		private:
			static void state_now( void* context, demos::stamp_state_t& state ) {
				const bool ghost = static_cast< Recording* >( context )->m_ghost;
				state.m_mode     = run_mode_t::run;

				state.m_features[ static_cast< std::size_t >( ghost::Ghost::which( ) ) ] = { ghost, true, ghost };
			}

			static void run_now( void*, demos::stamp_run_t& run ) {
				run.m_id.fill( 1 );
			}

			static void told_incomplete( void* context ) {
				++static_cast< Recording* >( context )->m_told;
			}

			TempFolder m_folder{ "demo_history" };
			bool       m_ghost{ };
			bool       m_installed{ };
			bool       m_valid{ true };
			int        m_told{ };
		};

		// the entries of a type (and name) in the file's order: "<tick>: <value>", or "<moment>: <value>" for one that
		// waited.
		std::vector< std::string > entries_of( const stamp::report_t& report, stamp::message_t type,
		                                       const char* name = nullptr ) {
			std::vector< std::string > found;

			for( const stamp::entry_t& entry : report.m_entries ) {
				if( entry.m_type != type || ( name && entry.m_name != name ) )
					continue;

				const std::string when = entry.m_held.empty( ) ? std::to_string( entry.m_tick ) : entry.m_held;

				found.push_back( when + ": " + ( name ? "" : entry.m_name + " " ) + entry.m_value );
			}

			return found;
		}

		bool same( const char* what, const std::vector< std::string >& found, const std::vector< std::string >& expected ) {
			if( found == expected )
				return true;

			std::printf( "  %s:\n", what );

			for( const std::string& entry : found )
				std::printf( "    %s\n", entry.c_str( ) );

			return false;
		}

		bool history_is( const char* what, const stamp::report_t& report, stamp::history_t expected ) {
			if( stamp::history( report ) == expected )
				return true;

			std::printf( "  %s: %s\n", what, demos::history_text( report ) );

			return false;
		}

		// a row that is on and off again between two frames is in the demo both times.
		bool test_between_frames( ) {
			Recording run;
			run.open( );
			run.frame( 3 );
			run.set_ghost( true );
			run.set_ghost( false );
			run.frame( 4 );

			const stamp::report_t report = run.close( false );

			return run.valid( ) && history_is( "between frames", report, stamp::history_t::complete ) &&
			       same( "the row", entries_of( report, stamp::message_feature, "pb_ghost" ),
			             { "2: 0 off allowed", "3: 1 active allowed", "3: 0 off allowed" } );
		}

		// keys and variables of a load go into the next file in their order, each with its moment, before what that file
		// starts with.
		bool test_held_over_a_load( ) {
			Recording run;
			run.open( );
			run.frame( 3 );
			run.m_stamps.input( true, "w", "+forward" );

			const stamp::report_t first = run.close( true );

			run.m_stamps.input( false, "w", "-forward" );
			g_stamp_clock += 5;
			run.variable( "1" );
			run.set_ghost( true );
			run.set_ghost( false );
			run.m_stamps.input( true, "e", "+use" );

			// a library's hash is missing: the reason comes right after the record, before all that waited.
			run.m_sink.m_after_next.push_back( stamp::hash_missing( "bin/engine.dll", "the file couldn't be read" ) );
			run.open( );

			const stamp::report_t second = run.close( false );
			const std::string     early{ "2023-11-14 22:13:20.010 UTC, tick 3 of sp_a1_intro1: " };
			const std::string     late{ "2023-11-14 22:13:20.015 UTC, tick 3 of sp_a1_intro1: " };

			const bool histories = history_is( "first", first, stamp::history_t::complete ) &&
			                       history_is( "second", second, stamp::history_t::complete ) &&
			                       demos::history_text( first ) ==
			                           std::string{ "complete until the level was over" };

			// the variable is at its default again when the file starts, which lists it no more.
			const bool now = !stamp::find( second, stamp::message_variable, "probe" ) &&
			                 stamp::find( second, stamp::message_feature, "pb_ghost" )->m_held.empty( );

			return run.valid( ) && histories && now &&
			       same( "missing hash", entries_of( second, stamp::message_hash_missing ),
			             { "2: bin/engine.dll the file couldn't be read" } ) &&
			       same( "keys", entries_of( second, stamp::message_input ),
			             { early + "release w -forward", late + "press e +use" } ) &&
			       same( "variable", entries_of( second, stamp::message_variable, "probe" ), { late + "1" } ) &&
			       same( "row", entries_of( second, stamp::message_feature, "pb_ghost" ),
			             { late + "1 active allowed", late + "0 off allowed", "2: 0 off allowed" } );
		}

		// a write the engine refuses goes in with the next one it takes, and says when it was.
		bool test_refused_write( ) {
			Recording run;
			run.open( );
			run.frame( 3 );
			run.m_sink.m_refuses = true;
			run.set_ghost( true );
			run.frame( 4 );
			run.m_sink.m_refuses = false;
			run.frame( 5 );

			const stamp::report_t late = run.close( false );

			const bool told = history_is( "late", late, stamp::history_t::complete ) &&
			                  same( "the row", entries_of( late, stamp::message_feature, "pb_ghost" ),
			                        { "2: 0 off allowed",
			                          "2023-11-14 22:13:20.010 UTC, tick 3 of sp_a1_intro1: 1 active allowed" } ) &&
			                  stamp::find( late, stamp::message_feature, "pb_ghost" )->m_value == "1 active allowed";

			// one that is refused to the end can't say so: the missing end does.
			run.open( );
			run.frame( 3 );
			run.m_sink.m_refuses = true;
			run.set_ghost( false );

			const stamp::report_t never = run.close( false );
			run.m_sink.m_refuses        = false;

			return run.valid( ) && told && history_is( "never", never, stamp::history_t::unknown );
		}

		// a file whose very first write is refused is still whole: the record comes first, and what the file starts with is
		// what is so, not something that changed before it.
		bool test_refused_opening( ) {
			Recording run;
			run.m_sink.m_refuses = true;
			run.open( );
			run.m_sink.m_refuses = false;
			run.frame( 3 );
			run.set_ghost( true );

			const stamp::report_t late   = run.close( false );
			const stamp::entry_t* client = stamp::find( late, stamp::message_client );
			const stamp::entry_t* cheats = stamp::find( late, stamp::message_variable, "sv_cheats" );

			const bool told = history_is( "late", late, stamp::history_t::complete ) && client && !client->m_change &&
			                  cheats && !cheats->m_change &&
			                  stamp::find( late, stamp::message_feature, "pb_ghost" )->m_change &&
			                  same( "the row", entries_of( late, stamp::message_feature, "pb_ghost" ),
			                        { "2023-11-14 22:13:20.000 UTC, tick 0 of sp_a1_intro1: 0 off allowed",
			                          "3: 1 active allowed" } );

			// the engine takes nothing at all.
			Recording none;
			none.m_sink.m_refuses = true;
			none.open( );
			none.frame( 3 );

			return run.valid( ) && told && history_is( "none", none.close( false ), stamp::history_t::unknown );
		}

		// a file gets nothing before its first tick, and then all of it once: what waited, then what it starts with.
		bool test_late_first_tick( ) {
			Recording run;
			copy_text( run.m_game.m_map, "sp_a1_intro1" );
			run.m_stamps.script_machine_made( &run, "server" );
			run.m_stamps.script_input( &run, "glados.nut", "one" );
			run.m_stamps.flush_hashes( );

			run.open_early( );
			run.set_ghost( true );
			run.m_events.dispatch( level_start_event_t{ "sp_a1_intro1", 0 } );
			run.frame( -1 );
			const bool nothing = run.m_sink.m_writes == 0;

			run.m_sink.m_takes = true;
			run.frame( 2 );
			run.frame( 3 );
			const stamp::report_t first = run.close( true );

			// the next file, with one key more than there is room for.
			const std::size_t written = run.m_sink.m_writes;
			run.open_early( );

			for( std::size_t key = 0; key <= demos::HeldStamps::max_held; ++key )
				run.m_stamps.input( true, "w", "+forward" );

			run.frame( -1 );
			const bool still_nothing = run.m_sink.m_writes == written;

			run.m_sink.m_takes = true;
			run.frame( 2 );
			const stamp::report_t second = run.close( false );

			const std::string before{ "2023-11-14 22:13:20.000 UTC, tick 0 of sp_a1_intro1" };
			const std::string loading{ "2023-11-14 22:13:20.030 UTC, tick 3 of sp_a1_intro1" };

			return run.valid( ) && nothing && still_nothing &&
			       history_is( "first", first, stamp::history_t::complete ) &&
			       history_is( "second", second, stamp::history_t::incomplete ) &&
			       entries_of( first, stamp::message_client ).size( ) == 1 &&
			       entries_of( first, stamp::message_script ).size( ) == 1 &&
			       same( "the row", entries_of( first, stamp::message_feature, "pb_ghost" ),
			             { before + ": 1 active allowed", "2: 1 active allowed" } ) &&
			       entries_of( second, stamp::message_input ).size( ) == demos::HeldStamps::max_held &&
			       same( "dropped", entries_of( second, stamp::message_dropped ),
			             { "2: dropped 1 input messages, sp_a1_intro1 to sp_a1_intro1 (no room, " + loading + " to " +
			               loading + ")" } );
		}

		// a file that closes before its first tick has nothing of the client and doesn't pass for a whole one. what waited
		// for it isn't in the next recording.
		bool test_no_first_tick( ) {
			Recording run;
			run.open( );
			run.close( true );
			run.open_early( );
			run.m_stamps.input( true, "w", "+forward" );
			const stamp::report_t none = run.close( false );

			run.frame( 3 );
			const int told = run.told( );

			run.open( );
			const stamp::report_t next = run.close( false );

			return told == 1 && !stamp::valid( none ) && history_is( "none", none, stamp::history_t::unknown ) &&
			       stamp::valid( next ) && history_is( "next", next, stamp::history_t::complete ) &&
			       entries_of( next, stamp::message_input ).empty( );
		}

		// the file with a variable's value of this many characters.
		stamp::report_t with_value( Recording& run, std::size_t length ) {
			run.open( );
			run.frame( 3 );
			run.variable( std::string( length, 'a' ).c_str( ) );

			return run.close( false );
		}

		// a message as long as one may be goes in; a longer one is counted.
		bool test_too_long( ) {
			Recording run;

			// what a message has besides the value: its head and type, the name, and two terminators.
			const std::size_t around  = stamp::variable( "probe", "" ).size( );
			const std::size_t longest = stamp::max_message - around;

			for( const std::size_t length : { longest - 1, longest } ) {
				const stamp::report_t report = with_value( run, length );
				const stamp::entry_t* entry  = stamp::find( report, stamp::message_variable, "probe" );

				if( !history_is( "fits", report, stamp::history_t::complete ) || !entry || entry->m_value.size( ) != length )
					return false;
			}

			// a variable, a key's commands and a run's splits.
			const stamp::report_t one = with_value( run, longest + 1 );
			run.open( );
			run.frame( 3 );
			run.m_stamps.input( true, "w", std::string( 3000, 'a' ).c_str( ) );

			const stamp::report_t key = run.close( false );
			const std::string     moment{ "2023-11-14 22:13:20.040 UTC, tick 3 of sp_a1_intro1" };

			return run.valid( ) && history_is( "variable", one, stamp::history_t::incomplete ) &&
			       history_is( "key", key, stamp::history_t::incomplete ) &&
			       same( "dropped", entries_of( key, stamp::message_dropped ),
			             { "3: dropped 1 input messages, sp_a1_intro1 to sp_a1_intro1 (too long, " + moment + " to " +
			               moment + ")" } );
		}

		// a run that starts in a load keeps its id, however much waits with it.
		bool test_run_id_held( ) {
			// as many as wait: the start's entry is one of the timer's.
			for( const int splits : { 7, 8, 255, 256 } ) {
				Recording run;
				run.open( );
				run.close( true );
				run.start_run( );

				for( int index = 0; index < splits; ++index )
					run.split( index );

				run.open( );

				const stamp::report_t  report   = run.close( false );
				const std::size_t      entries  = entries_of( report, stamp::message_timer ).size( );
				const bool             fits     = splits < 256;
				const stamp::history_t expected = fits ? stamp::history_t::complete : stamp::history_t::incomplete;

				if( !run.valid( ) || entries != ( fits ? splits + 1u : 256u ) ||
				    entries_of( report, stamp::message_run_id ).size( ) != 1 || !history_is( "run", report, expected ) ) {
					std::printf( "  %d splits: %zu entries\n", splits, entries );
					return false;
				}
			}

			return true;
		}

		// a recording that stops in a load has no file for what came after its last one: that one says its level was over.
		bool test_stop_in_a_load( ) {
			Recording run;
			run.open( );
			run.frame( 3 );

			const stamp::report_t last = run.close( true );
			run.set_ghost( true );
			run.m_sink.m_files.m_undone( run.m_sink.m_files.m_context );

			// the next recording has the change of this level as one from before it.
			run.open( );
			const stamp::report_t next = run.close( false );

			return run.valid( ) && stamp::find( last, stamp::message_end )->m_value == "level over" &&
			       demos::history_text( next ) == std::string{ "complete until the recording stopped" } &&
			       same( "the next", entries_of( next, stamp::message_feature, "pb_ghost" ),
			             { "2023-11-14 22:13:20.010 UTC, tick 3 of sp_a1_intro1: 1 active allowed", "2: 1 active allowed" } );
		}

		// the game's files that weren't read before the demo closed are unknown, not none.
		bool test_files_outstanding( ) {
			Events            events;
			FakeSink          sink;
			demos::DemoStamps stamps;
			const TempFolder  folder{ "files_outstanding" };
			const std::string path = folder.file( "demo.dem" );

			// the game folder isn't known, so the worker waits for it.
			demos::stamps_sources_t sources = stamp_sources( events, sink );
			sources.m_game_root             = []( ) { return std::string{ }; };

			if( !stamps.install( sources ) )
				return false;

			sink.m_tick = 2;
			sink.open( );
			sink.close( path, false );
			stamps.remove( );

			stamp::report_t report;

			if( !stamp::read_file( path, report ) || !stamp::valid( report ) )
				return false;

			const std::vector< std::string > dropped = entries_of( report, stamp::message_dropped );
			const bool                       told    = dropped.size( ) == 1 &&
			                  dropped[ 0 ].find( "unknown game file messages" ) != std::string::npos &&
			                  dropped[ 0 ].find( "not read yet" ) != std::string::npos;

			return told && history_is( "files", report, stamp::history_t::incomplete );
		}

		// a demo without a variable says whether all of them are at their defaults or couldn't be listed.
		bool test_variables_listed( ) {
			Recording run;
			run.m_sink.m_variables = false;
			run.open( );
			const stamp::report_t defaults = run.close( false );

			run.m_sink.m_lists = false;
			run.open( );
			const stamp::report_t unknown = run.close( false );

			run.m_sink.m_lists = true;
			run.open( );
			const stamp::report_t next = run.close( false );

			const std::string moment{ "2023-11-14 22:13:20.000 UTC, tick 0 of sp_a1_intro1" };

			return run.valid( ) && history_is( "defaults", defaults, stamp::history_t::complete ) &&
			       history_is( "unknown", unknown, stamp::history_t::incomplete ) &&
			       history_is( "next", next, stamp::history_t::complete ) &&
			       same( "dropped", entries_of( unknown, stamp::message_dropped ),
			             { "2: dropped unknown change messages, sp_a1_intro1 to sp_a1_intro1 (the game's variables couldn't "
			               "be listed, " +
			               moment + " to " + moment + ")" } );
		}

		// a savestate load takes the file back: it says so, and what is so now.
		bool test_rewound( ) {
			Recording run;
			run.open( );
			run.frame( 3 );
			run.set_ghost( true );
			run.m_sink.m_tick = 3;
			run.m_sink.m_files.m_rewound( run.m_sink.m_files.m_context );

			const stamp::report_t report = run.close( false );

			return run.valid( ) && history_is( "rewound", report, stamp::history_t::incomplete ) &&
			       entries_of( report, stamp::message_feature, "pb_ghost" ).back( ) == "3: 1 active allowed";
		}

		// the player hears once per recording that something is missing, outside of a load, and never of a whole demo.
		bool test_player_told( ) {
			Recording run;
			run.open( );
			run.close( true );
			run.open( );
			run.close( false );
			run.frame( 3 );
			const int whole = run.told( );

			// two files with a loss in one recording, and one in the next.
			with_value( run, 3000 );
			run.frame( 4 );
			const int first = run.told( );

			run.open( );
			run.variable( std::string( 3000, 'a' ).c_str( ) );
			run.close( true );
			run.frame( 5 );
			const int loading = run.told( );

			run.open( );
			run.variable( std::string( 3000, 'a' ).c_str( ) );
			run.m_events.dispatch( level_start_event_t{ "sp_a1_intro2", 0 } );
			run.frame( 6 );
			run.close( false );
			run.frame( 7 );

			if( whole == 0 && first == 1 && loading == 1 && run.told( ) == 2 )
				return true;

			std::printf( "  told %d, %d, %d, %d times\n", whole, first, loading, run.told( ) );

			return false;
		}

		constexpr test_t tests[]{
		    { "demo history between frames", test_between_frames },
		    { "demo history held over a load", test_held_over_a_load },
		    { "demo history refused write", test_refused_write },
		    { "demo history refused opening", test_refused_opening },
		    { "demo history late first tick", test_late_first_tick },
		    { "demo history no first tick", test_no_first_tick },
		    { "demo history too long", test_too_long },
		    { "demo history run id held", test_run_id_held },
		    { "demo history stop in a load", test_stop_in_a_load },
		    { "demo history files outstanding", test_files_outstanding },
		    { "demo history variables listed", test_variables_listed },
		    { "demo history rewound", test_rewound },
		    { "demo history player told", test_player_told },
		};
	}

	// tests of what a demo says of its own completeness go here, in this file only.
	const add_tests_t add{ tests };
}
