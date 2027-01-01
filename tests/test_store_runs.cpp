#include "files.h"
#include "store.h"
#include "store_schema.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"

#include <sqlite3.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <utility>
#include <vector>

// deleting one of the player's own runs, on a real database file: the store has to be as if it never had the run.

namespace p2sr::tests {
	namespace {
		constexpr const char* first_map{ "sp_a1_intro1" };
		constexpr const char* category{ "fullgame/any" };
		constexpr const char* other_category{ "fullgame/inbounds" };

		// an attempt with its splits, kept to record it into more than one store.
		struct played_t {
			attempt_t              m_attempt;
			std::vector< split_t > m_splits;
			bool                   m_session;  // a session starts with it
		};

		played_t played( std::int32_t ticks, std::int64_t started_at, std::vector< split_t > splits = { } ) {
			played_t run{ };
			copy_text( run.m_attempt.m_map, first_map );
			copy_text( run.m_attempt.m_category, category );
			run.m_attempt.m_ticks      = ticks;
			run.m_attempt.m_started_at = started_at;
			run.m_splits               = std::move( splits );

			return run;
		}

		void record( Store& store, const played_t& run ) {
			if( run.m_session )
				store.begin_session( run.m_attempt.m_started_at );

			store.record_attempt( run.m_attempt, run.m_splits.data( ), run.m_splits.size( ) );
		}

		// the run that started then; 0 without one.
		std::int64_t run_id( const Store& store, std::int64_t started_at ) {
			std::array< run_t, max_store_history > runs{ };
			const std::size_t                      count = store.runs( first_map, category, runs.data( ), runs.size( ) );

			for( std::size_t index = 0; index < count; ++index )
				if( runs[ index ].m_started_at == started_at )
					return runs[ index ].m_id;

			return 0;
		}

		// -- everything a store shows, as text --

		void add_line( std::string& text, const char* name, std::initializer_list< std::int64_t > values ) {
			text += name;
			for( const std::int64_t value : values )
				text += " " + std::to_string( value );

			text += "\n";
		}

		void add_pbs( std::string& text, const char* name, const pb_t* pbs, std::size_t count ) {
			for( std::size_t index = 0; index < count; ++index ) {
				text += pbs[ index ].m_category;
				add_line( text, name, { pbs[ index ].m_ticks, pbs[ index ].m_previous_ticks, pbs[ index ].m_set_at, pbs[ index ].m_board } );
			}
		}

		void add_lists( std::string& text, const Store& store, const char* key ) {
			// the times and the resets.
			std::array< std::int32_t, max_store_history > history{ };
			std::array< std::uint32_t, 16 >               resets{ };

			const std::size_t times = store.history( first_map, key, history.data( ), history.size( ) );
			for( std::size_t index = 0; index < times; ++index )
				add_line( text, "time", { history[ index ] } );

			const std::size_t segments = store.reset_segments( first_map, key, resets.data( ), resets.size( ) );
			for( std::size_t index = 0; index < segments; ++index )
				add_line( text, "resets", { resets[ index ] } );

			// the runs, without the ids they have in this file.
			std::array< run_t, max_store_history > runs{ };
			const std::size_t                      run_count = store.runs( first_map, key, runs.data( ), runs.size( ) );
			for( std::size_t index = 0; index < run_count; ++index )
				add_line( text, "run", { runs[ index ].m_ticks, runs[ index ].m_started_at, runs[ index ].m_pb } );

			// the splits. golds are looked up by name, so their order doesn't count.
			std::array< split_t, max_store_splits > splits{ };
			std::size_t                             count = store.pb_splits( first_map, key, splits.data( ), splits.size( ) );
			for( std::size_t index = 0; index < count; ++index )
				add_line( text, splits[ index ].m_name, { splits[ index ].m_ticks } );

			count = store.gold_splits( first_map, key, splits.data( ), splits.size( ) );
			std::sort( splits.begin( ), splits.begin( ) + static_cast< std::ptrdiff_t >( count ),
			           []( const split_t& left, const split_t& right ) {
				           return std::strcmp( left.m_name, right.m_name ) < 0;
			           } );

			for( std::size_t index = 0; index < count; ++index )
				add_line( text, ( std::string{ "gold " } + splits[ index ].m_name ).c_str( ), { splits[ index ].m_ticks } );
		}

		std::string shown( const Store& store ) {
			std::string text;

			for( const char* key : { category, other_category } ) {
				chamber_stats_t stats{ };
				store.chamber( first_map, key, stats );
				add_line( text, key, { stats.m_pb_ticks, stats.m_attempts, stats.m_finished, stats.m_last_attempt_at } );
				add_line( text, "session", { stats.m_session_attempts, stats.m_session_best_ticks } );
				add_line( text, "local", { stats.m_local_pb_ticks, stats.m_board_pb_ticks } );
				add_lists( text, store, key );

				std::array< pb_t, max_store_history > pbs{ };
				const std::size_t                     count = store.pb_history( first_map, key, pbs.data( ), pbs.size( ) );
				add_pbs( text, " pb", pbs.data( ), count );
			}

			// every chamber's PBs, and the session.
			std::array< pb_t, max_store_history > pbs{ };
			const std::size_t                     count = store.recent_pbs( pbs.data( ), pbs.size( ) );
			add_pbs( text, " recent", pbs.data( ), count );

			session_stats_t session{ };
			store.session( session );
			add_line( text, "all", { session.m_started_at, session.m_attempts, session.m_pbs, session.m_play_seconds } );

			return text;
		}

		bool same( const char* when, const std::string& got, const std::string& expected ) {
			if( got == expected )
				return true;

			std::printf( "  %s:\n%s  expected:\n%s", when, got.c_str( ), expected.c_str( ) );
			return false;
		}

		// -- random histories --

		// a run through up to six splits, two of them one checkpoint's halves in coop. it may skip some, reset, be practice
		// or belong to the other category.
		played_t random_run( std::mt19937& random, std::int64_t started_at ) {
			const auto  below = [ & ]( std::uint32_t count ) { return static_cast< std::int32_t >( random( ) % count ); };
			const char* names[]{ "Intro", "Ground Blue", "Ground Orange", "Lasers", "Bridges", "Finale" };

			played_t run             = played( 0, started_at );
			run.m_session            = below( 8 ) == 0;
			run.m_attempt.m_practice = below( 8 ) == 0;

			if( below( 6 ) == 0 )
				copy_text( run.m_attempt.m_category, other_category );

			// few different times, so equal ones happen.
			const bool   reset   = below( 3 ) == 0;
			const auto   reached = reset ? below( 6 ) : 6;
			std::int32_t ticks   = 0;

			for( std::int32_t index = 0; index < reached; ++index ) {
				ticks += 60 + 10 * below( 6 );
				if( below( 10 ) == 0 )
					continue;

				split_t split{ };
				copy_text( split.m_name, names[ index ] );
				split.m_ticks = ticks;
				run.m_splits.push_back( split );
			}

			run.m_attempt.m_result = reset ? attempt_result_t::reset : attempt_result_t::finished;
			run.m_attempt.m_ticks  = ticks + 10 * below( 3 );

			return run;
		}

		// the two stores show the same, now and when their files are opened again.
		bool equal_stores( Store& left, const TempFolder& left_folder, Store& right, const TempFolder& right_folder ) {
			flush( left );
			flush( right );

			if( !same( "open", shown( left ), shown( right ) ) )
				return false;

			left.close( );
			right.close( );

			return left.open( left_folder.path( ) ) && right.open( right_folder.path( ) ) &&
			       same( "opened again", shown( left ), shown( right ) );
		}

		bool random_history( std::uint32_t seed ) {
			std::mt19937 random{ seed };
			TempFolder   with_folder{ "runs_with" };
			TempFolder   without_folder{ "runs_without" };
			Store        with;
			Store        without;

			if( !with.open( with_folder.path( ) ) || !without.open( without_folder.path( ) ) )
				return false;

			std::vector< played_t > played_runs;
			for( std::int64_t index = 0; index < 30; ++index )
				played_runs.push_back( random_run( random, 1000 * ( index + 1 ) ) );

			for( const played_t& run : played_runs )
				record( with, run );

			flush( with );

			// one of them goes.
			std::array< run_t, max_store_history > runs{ };
			const std::size_t                      count = with.runs( first_map, category, runs.data( ), runs.size( ) );
			if( count == 0 )
				return true;

			const run_t gone = runs[ random( ) % count ];
			with.forget_run( gone.m_id );

			// the other store never had it, but the session that began with it.
			for( const played_t& run : played_runs ) {
				if( run.m_attempt.m_started_at != gone.m_started_at )
					record( without, run );
				else if( run.m_session )
					without.begin_session( gone.m_started_at );
			}

			// and more runs come, one of them queued behind the deletion.
			for( std::int64_t index = 30; index < 34; ++index ) {
				const played_t run = random_run( random, 1000 * ( index + 1 ) );
				record( with, run );
				record( without, run );
			}

			return equal_stores( with, with_folder, without, without_folder );
		}

		bool test_random_histories( ) {
			for( std::uint32_t seed = 1; seed <= 40; ++seed ) {
				if( random_history( seed ) )
					continue;

				std::printf( "  seed %u\n", seed );
				return false;
			}

			return true;
		}

		// -- single cases --

		// a store with these runs in its file.
		struct runs_store_t {
			TempFolder  m_folder{ "store_runs" };
			std::string m_path{ m_folder.file( store_file_name ) };
			Store       m_store;

			explicit runs_store_t( const std::vector< played_t >& runs ) {
				m_store.open( m_folder.path( ) );
				m_store.begin_session( 900 );

				for( const played_t& run : runs )
					record( m_store, run );

				flush( m_store );
			}

			void forget( std::int64_t started_at ) {
				m_store.forget_run( run_id( m_store, started_at ) );
				flush( m_store );
			}

			chamber_stats_t stats( ) const {
				chamber_stats_t stats{ };
				m_store.chamber( first_map, category, stats );

				return stats;
			}

			std::int64_t number( const char* sql ) const {
				return query_number( m_path, sql );
			}
		};

		// the PB goes: the next fastest is the PB with its splits, its date and its place in the PB history.
		bool test_forget_pb( ) {
			runs_store_t test{ { played( 900, 1000, { { "a", 400 }, { "b", 900 } } ),
			                     played( 700, 2000, { { "a", 350 }, { "b", 700 } } ),
			                     played( 500, 3000, { { "a", 100 }, { "b", 500 } } ),
			                     played( 800, 4000, { { "a", 300 }, { "b", 800 } } ) } };
			test.forget( 3000 );

			std::array< run_t, 8 > runs{ };
			const std::size_t      count  = test.m_store.runs( first_map, category, runs.data( ), runs.size( ) );
			const bool             listed = count == 3 && runs[ 0 ].m_ticks == 700 && runs[ 0 ].m_pb && runs[ 0 ].m_started_at == 2000 &&
			                    runs[ 1 ].m_ticks == 800 && !runs[ 1 ].m_pb && runs[ 2 ].m_ticks == 900 && !runs[ 2 ].m_pb;

			std::array< split_t, 8 > splits{ };
			const bool               pb_splits =
			    test.m_store.pb_splits( first_map, category, splits.data( ), splits.size( ) ) == 2 &&
			    splits[ 0 ].m_ticks == 350 && splits[ 1 ].m_ticks == 700;

			// a from the run of 4000, b from that of 2000.
			const bool golds = test.m_store.gold_splits( first_map, category, splits.data( ), splits.size( ) ) == 2 &&
			                   splits[ 0 ].m_ticks == 300 && splits[ 1 ].m_ticks == 350;

			std::array< pb_t, 8 > pbs{ };
			const bool            history =
			    test.m_store.pb_history( first_map, category, pbs.data( ), pbs.size( ) ) == 2 && pbs[ 0 ].m_ticks == 700 &&
			    pbs[ 0 ].m_previous_ticks == 900 && pbs[ 0 ].m_set_at == 2000 + 700 / store_ticks_per_second &&
			    pbs[ 1 ].m_ticks == 900 && pbs[ 1 ].m_previous_ticks == no_time;

			const chamber_stats_t stats = test.stats( );
			return listed && pb_splits && golds && history && stats.m_pb_ticks == 700 && stats.m_attempts == 3 &&
			       stats.m_finished == 3 && stats.m_session_attempts == 3;
		}

		// after the last one there is no PB, no gold and no row left.
		bool test_forget_last( ) {
			runs_store_t test{ { played( 900, 1000, { { "a", 400 }, { "b", 900 } } ) } };
			test.forget( 1000 );

			std::array< split_t, 8 > splits{ };
			std::array< pb_t, 8 >    pbs{ };
			std::array< run_t, 8 >   runs{ };
			const Store&             store = test.m_store;

			const bool shown_none = store.runs( first_map, category, runs.data( ), runs.size( ) ) == 0 &&
			                        store.pb_splits( first_map, category, splits.data( ), splits.size( ) ) == 0 &&
			                        store.gold_splits( first_map, category, splits.data( ), splits.size( ) ) == 0 &&
			                        store.recent_pbs( pbs.data( ), pbs.size( ) ) == 0;

			const std::int64_t rows = test.number( "select ( select count( * ) from attempts ) + ( select count( * ) from "
			                                       "attempt_splits ) + ( select count( * ) from pbs ) + ( select count( * ) "
			                                       "from pb_history ) + ( select count( * ) from golds )" );

			return shown_none && rows == 0 && test.stats( ).m_pb_ticks == no_time && test.stats( ).m_attempts == 0;
		}

		// a gold of a reset stays, and one that both had stays too.
		bool test_golds_of_resets( ) {
			played_t reset           = played( 200, 1000, { { "a", 90 } } );
			reset.m_attempt.m_result = attempt_result_t::reset;

			runs_store_t test{ { reset, played( 900, 2000, { { "a", 400 }, { "b", 700 }, { "c", 900 } } ),
			                     played( 600, 3000, { { "a", 200 }, { "b", 400 }, { "c", 600 } } ) } };
			test.forget( 3000 );

			std::array< split_t, 8 > golds{ };
			return test.m_store.gold_splits( first_map, category, golds.data( ), golds.size( ) ) == 3 &&
			       golds[ 0 ].m_ticks == 90 && golds[ 1 ].m_ticks == 300 && golds[ 2 ].m_ticks == 200;
		}

		// golds that the deleted run hadn't set stay as they are, whatever the attempts say.
		bool test_other_golds_stay( ) {
			runs_store_t test{ { played( 900, 1000, { { "a", 400 }, { "b", 900 } } ),
			                     played( 600, 2000, { { "a", 200 }, { "b", 600 } } ) } };

			// one is faster than every attempt here.
			if( !exec_sql( test.m_path, "update golds set ticks = 150 where name = 'a'" ) )
				return false;

			test.forget( 2000 );

			std::array< split_t, 8 > golds{ };
			const bool               faster =
			    test.m_store.gold_splits( first_map, category, golds.data( ), golds.size( ) ) == 2 &&
			    golds[ 0 ].m_ticks == 150 && golds[ 1 ].m_ticks == 500;

			// the boards' one is slower than the attempt that stays.
			record( test.m_store, played( 800, 3000, { { "a", 500 }, { "b", 800 } } ) );
			flush( test.m_store );

			if( !exec_sql( test.m_path, "update golds set ticks = 450, source = 1 where name = 'a'" ) )
				return false;

			test.forget( 3000 );
			return faster && test.number( "select ticks from golds where name = 'a' and source = 1" ) == 450 &&
			       test.number( "select ticks from golds where name = 'b'" ) == 500;
		}

		// of equal times the first is the PB, and the history goes by when a run was stored, also if the clock went back.
		bool test_ties_and_clock( ) {
			runs_store_t test{ { played( 900, 5000 ), played( 700, 2000 ), played( 700, 1000 ), played( 600, 3000 ) } };
			test.forget( 3000 );

			std::array< run_t, 8 > runs{ };
			const bool             tie = test.m_store.runs( first_map, category, runs.data( ), runs.size( ) ) == 3 &&
			                 runs[ 0 ].m_started_at == 2000 && runs[ 0 ].m_pb && runs[ 1 ].m_started_at == 1000 &&
			                 !runs[ 1 ].m_pb;

			const bool history = test.number( "select count( * ) from pb_history" ) == 2 &&
			                     test.number( "select previous_ticks from pb_history where ticks = 700" ) == 900;

			// the tie's first one goes: the other takes its place.
			test.forget( 2000 );
			return tie && history && test.stats( ).m_pb_ticks == 700 && run_id( test.m_store, 1000 ) != 0 &&
			       test.number( "select set_at from pbs" ) == 1000 + 700 / store_ticks_per_second;
		}

		// a faster local run hides an earlier import only as long as the run stays.
		bool test_restore_board_gold( ) {
			runs_store_t test{ {} };
			board_gold_t gold{ };
			copy_text( gold.m_map, first_map );
			copy_text( gold.m_segment.m_name, "a" );
			gold.m_segment.m_ticks = 300;
			test.m_store.import_board( category, { }, { }, { &gold, 1 } );
			record( test.m_store, played( 400, 1000, { { "a", 250 } } ) );
			flush( test.m_store );

			split_t best{ };
			if( test.m_store.gold_splits( first_map, category, &best, 1 ) != 1 || best.m_ticks != 250 )
				return false;

			test.forget( 1000 );
			test.m_store.close( );

			return test.m_store.open( test.m_folder.path( ) ) &&
			       test.m_store.gold_splits( first_map, category, &best, 1 ) == 1 && best.m_ticks == 300 &&
			       test.number( "select count( * ) from golds where source = 1" ) == 1;
		}

		// what came from the boards and from another timer stays, and so does the other category.
		bool test_imports_stay( ) {
			played_t other = played( 650, 1500, { { "a", 250 }, { "b", 650 } } );
			copy_text( other.m_attempt.m_category, other_category );

			runs_store_t test{ { other, played( 900, 2000, { { "a", 400 }, { "b", 900 } } ),
			                     played( 500, 3000, { { "a", 100 }, { "b", 500 } } ) } };

			// the boards: a PB, a row of history and the golds a, slower than ours, and c.
			board_pb_t   board{ };
			pb_t         board_history{ };
			board_gold_t board_golds[ 2 ]{ };
			copy_text( board.m_map, first_map );
			board.m_ticks = 480;
			copy_text( board_history.m_map, first_map );
			board_history.m_ticks          = 480;
			board_history.m_previous_ticks = no_time;
			board_history.m_set_at         = 100;

			for( std::size_t index = 0; index < 2; ++index ) {
				copy_text( board_golds[ index ].m_map, first_map );
				copy_text( board_golds[ index ].m_segment.m_name, index == 0 ? "b" : "c" );
				board_golds[ index ].m_segment.m_ticks = index == 0 ? 390 : 50;
			}

			test.m_store.import_board( category, { &board, 1 }, { &board_history, 1 }, { board_golds, 2 } );

			// another timer: a faster PB, and one attempt.
			splits_import_t splits{ };
			copy_text( splits.m_source, "livesplit" );
			copy_text( splits.m_map, first_map );
			copy_text( splits.m_category, category );
			splits.m_pb_ticks = 470;
			splits.m_attempts = 7;
			splits.m_finished = 2;
			test.m_store.import_splits( splits, { }, { }, { } );

			imported_attempt_t imported{ };
			imported.m_attempt = played( 1000, 9000 ).m_attempt;
			test.m_store.import_attempts( "livesplit", &imported, 1, nullptr, 0 );
			flush( test.m_store );

			test.forget( 3000 );

			// b comes back from the board, a from the other run.
			std::array< split_t, 8 > golds{ };
			std::array< pb_t, 8 >    pbs{ };
			const Store&             store = test.m_store;

			const bool gold = store.gold_splits( first_map, category, golds.data( ), golds.size( ) ) == 3 &&
			                  golds[ 0 ].m_ticks == 400 && golds[ 1 ].m_ticks == 390 && golds[ 2 ].m_ticks == 50 &&
			                  test.number( "select count( * ) from golds where source = 1" ) == 2;
			const bool history = store.pb_history( first_map, category, pbs.data( ), pbs.size( ) ) == 2 &&
			                     pbs[ 0 ].m_ticks == 900 && !pbs[ 0 ].m_board && pbs[ 1 ].m_ticks == 480 && pbs[ 1 ].m_board;
			const bool others = store.pb_history( first_map, other_category, pbs.data( ), pbs.size( ) ) == 1 &&
			                    store.gold_splits( first_map, other_category, golds.data( ), golds.size( ) ) == 2 &&
			                    test.number( "select count( * ) from attempts where source = 'livesplit'" ) == 1;

			const chamber_stats_t stats = test.stats( );
			return gold && history && others && stats.m_local_pb_ticks == 900 && stats.m_board_pb_ticks == 480 &&
			       stats.m_pb_ticks == 470 && stats.m_attempts == 9;
		}

		// an id that is gone, or of a reset, a practice or an imported attempt, changes nothing; a run goes only once.
		bool test_wrong_ids( ) {
			played_t reset                = played( 200, 1000, { { "a", 90 } } );
			reset.m_attempt.m_result      = attempt_result_t::reset;
			played_t practice             = played( 100, 2000, { { "a", 50 } } );
			practice.m_attempt.m_practice = true;

			runs_store_t test{ { reset, practice, played( 900, 3000, { { "a", 400 } } ), played( 800, 4000 ) } };

			imported_attempt_t imported{ };
			imported.m_attempt = played( 1000, 9000 ).m_attempt;
			test.m_store.import_attempts( "livesplit", &imported, 1, nullptr, 0 );
			flush( test.m_store );

			const std::string before = shown( test.m_store );
			for( const std::int64_t id : { std::int64_t{ -1 }, std::int64_t{ 0 }, std::int64_t{ 99 },
			                               test.number( "select id from attempts where result = 1" ),
			                               test.number( "select id from attempts where practice = 1" ),
			                               test.number( "select id from attempts where source <> ''" ) } )
				test.m_store.forget_run( id );

			flush( test.m_store );
			if( !same( "wrong ids", shown( test.m_store ), before ) )
				return false;

			// twice in the queue.
			const std::int64_t id = run_id( test.m_store, 4000 );
			test.m_store.forget_run( id );
			test.m_store.forget_run( id );
			flush( test.m_store );

			return test.number( "select count( * ) from attempts" ) == 4 && test.stats( ).m_pb_ticks == 900;
		}

		// the id of a deleted run goes to the next attempt, which never goes in its place.
		bool test_reused_id( ) {
			runs_store_t       test{ { played( 900, 1000 ), played( 800, 2000 ) } };
			const std::int64_t id = run_id( test.m_store, 2000 );

			// deleted twice, with a new run queued between the two: nothing is written while somebody else has the file.
			sqlite3*   database{ };
			const bool locked =
			    sqlite3_open_v2( test.m_path.c_str( ), &database, SQLITE_OPEN_READWRITE, nullptr ) == SQLITE_OK &&
			    sqlite3_exec( database, "begin immediate", nullptr, nullptr, nullptr ) == SQLITE_OK;

			test.m_store.forget_run( id );
			record( test.m_store, played( 700, 3000 ) );
			test.m_store.forget_run( id );
			sqlite3_close_v2( database );
			flush( test.m_store );
			const bool queued = locked && run_id( test.m_store, 3000 ) == id;

			// another client on the same file deletes it and records one, while this one still lists the first.
			Store other;
			if( !other.open( test.m_folder.path( ) ) )
				return false;

			other.forget_run( run_id( other, 3000 ) );
			record( other, played( 600, 4000 ) );
			flush( other );
			test.forget( 3000 );

			return queued && test.number( "select id from attempts where started_at = 4000" ) == id;
		}

		// a failure while the PB history is written again leaves the file and what is shown as they were.
		bool test_failure_changes_nothing( ) {
			runs_store_t test{ { played( 900, 1000, { { "a", 400 } } ), played( 700, 2000, { { "a", 300 } } ),
			                     played( 500, 3000, { { "a", 100 } } ) } };

			if( !exec_sql( test.m_path, "create trigger fails before insert on pb_history when new.ticks = 700 "
			                            "begin select raise( abort, 'full' ); end" ) )
				return false;

			const std::string before = shown( test.m_store );
			test.forget( 3000 );
			const bool kept = same( "after a failure", shown( test.m_store ), before );

			test.m_store.close( );
			return kept && test.m_store.open( test.m_folder.path( ) ) &&
			       test.number( "select count( * ) from attempts" ) == 3 &&
			       test.number( "select count( * ) from pb_history" ) == 3 && test.stats( ).m_pb_ticks == 500 &&
			       run_id( test.m_store, 3000 ) != 0;
		}

		// two clients on one file: the slower one's PB row may stand last. the attempts left say which is the PB.
		bool test_wrong_pb_row( ) {
			runs_store_t test{ { played( 900, 1000 ), played( 600, 2000 ), played( 700, 3000 ) } };

			if( !exec_sql( test.m_path, "update pbs set ticks = 700, attempt_id = ( select id from attempts where ticks "
			                            "= 700 )" ) )
				return false;

			test.forget( 1000 );
			return test.stats( ).m_pb_ticks == 600 &&
			       test.number( "select a.ticks from pbs p join attempts a on a.id = p.attempt_id" ) == 600;
		}

		// a mod's value that waits in the queue behind the deletion is still there after it.
		bool test_queued_mod_value( ) {
			runs_store_t test{ { played( 900, 1000 ) } };
			bool         kept = true;

			for( int round = 0; round < 50 && kept; ++round ) {
				const std::string value = std::to_string( round );
				record( test.m_store, played( 800, 2000 + round * 100 ) );
				flush( test.m_store );
				test.m_store.forget_run( run_id( test.m_store, 2000 + round * 100 ) );
				test.m_store.mod_set( "mod", "key", value.c_str( ) );
				flush( test.m_store );

				std::string read;
				kept = test.m_store.mod_get( "mod", "key", read ) && read == value;
			}

			return kept;
		}

		// a chamber's run through a door, with its finish as the challenge mode timer gives it.
		played_t chamber_run( std::int32_t door, std::int32_t ticks, std::int64_t started_at ) {
			return played( ticks, started_at, { { "Door", door }, { "Exit", no_time } } );
		}

		// a chamber's finish has a gold but no split with its name: it is worked out again too.
		bool test_chamber_finish( ) {
			runs_store_t             test{ { chamber_run( 300, 500, 1000 ), chamber_run( 200, 450, 2000 ),
			                                 chamber_run( 350, 400, 3000 ) } };
			std::array< split_t, 4 > golds{ };

			const bool before = test.m_store.gold_splits( first_map, category, golds.data( ), golds.size( ) ) == 2 &&
			                    golds[ 0 ].m_ticks == 200 && golds[ 1 ].m_ticks == 50;

			test.forget( 3000 );
			return before && test.m_store.gold_splits( first_map, category, golds.data( ), golds.size( ) ) == 2 &&
			       golds[ 0 ].m_ticks == 200 && std::strcmp( golds[ 1 ].m_name, "Exit" ) == 0 && golds[ 1 ].m_ticks == 200;
		}

		// at most max_store_history runs are listed, the fastest; when one goes, the next one comes in.
		bool test_many_runs( ) {
			std::vector< played_t > many;
			for( std::int32_t index = 0; index < 70; ++index )
				many.push_back( played( 1000 - index, 1000 + index * 100 ) );

			runs_store_t                               test{ many };
			std::array< run_t, max_store_history + 8 > runs{ };
			const Store&                               store = test.m_store;

			const bool full = store.runs( first_map, category, runs.data( ), runs.size( ) ) == max_store_history &&
			                  runs[ 0 ].m_ticks == 931 && runs[ 0 ].m_pb && runs[ 63 ].m_ticks == 994;

			test.m_store.forget_run( runs[ 0 ].m_id );
			flush( store );

			const bool filled = store.runs( first_map, category, runs.data( ), runs.size( ) ) == max_store_history &&
			                    runs[ 0 ].m_ticks == 932 && runs[ 0 ].m_pb && !runs[ 1 ].m_pb && runs[ 63 ].m_ticks == 995;

			return full && filled && store.runs( first_map, category, runs.data( ), 2 ) == 2 &&
			       store.runs( nullptr, category, runs.data( ), 2 ) == 0 && store.runs( first_map, category, nullptr, 2 ) == 0;
		}

		// one with a reconnect is listed with its mark, and neither a PB, a gold nor a time of the chamber. it can go too.
		bool test_reconnected( ) {
			played_t marked                = played( 500, 2000, { { "a", 100 }, { "b", 500 } } );
			marked.m_attempt.m_reconnected = true;

			runs_store_t test{ { played( 700, 1000, { { "a", 300 }, { "b", 700 } } ), marked } };

			// as the file has it, not only the store that wrote it.
			for( const bool again : { false, true } ) {
				if( again ) {
					test.m_store.close( );
					if( !test.m_store.open( test.m_folder.path( ) ) )
						return false;
				}

				std::array< run_t, 4 >        runs{ };
				std::array< std::int32_t, 4 > times{ };
				std::array< split_t, 4 >      golds{ };
				const Store&                  store = test.m_store;

				const bool listed = store.runs( first_map, category, runs.data( ), runs.size( ) ) == 2 && runs[ 0 ].m_ticks == 500 &&
				                    runs[ 0 ].m_reconnected && !runs[ 0 ].m_pb && !runs[ 1 ].m_reconnected && runs[ 1 ].m_pb;
				const bool counts = store.history( first_map, category, times.data( ), times.size( ) ) == 1 &&
				                    times[ 0 ] == 700 && test.stats( ).m_pb_ticks == 700 && test.stats( ).m_finished == 2;
				const bool gold = store.gold_splits( first_map, category, golds.data( ), golds.size( ) ) > 0 &&
				                  golds[ 0 ].m_ticks == 300;

				if( !listed || !counts || !gold ) {
					std::printf( "  again=%d listed=%d counts=%d gold=%d\n", again, listed, counts, gold );
					return false;
				}
			}

			test.forget( 2000 );
			return run_id( test.m_store, 2000 ) == 0 && test.stats( ).m_pb_ticks == 700;
		}

		// screens learn of it, and a store that isn't open does nothing.
		bool test_revision( ) {
			runs_store_t        test{ { played( 900, 1000 ) } };
			const std::uint32_t revision = test.m_store.revision( );
			test.forget( 1000 );

			Store closed;
			closed.forget_run( 1 );

			return test.m_store.revision( ) != revision;
		}

		constexpr test_t tests[]{
		    { "store_runs_random_histories", test_random_histories },
		    { "store_runs_forget_pb", test_forget_pb },
		    { "store_runs_forget_last", test_forget_last },
		    { "store_runs_golds_of_resets", test_golds_of_resets },
		    { "store_runs_other_golds_stay", test_other_golds_stay },
		    { "store_runs_ties_and_clock", test_ties_and_clock },
		    { "store_runs_restore_board_gold", test_restore_board_gold },
		    { "store_runs_imports_stay", test_imports_stay },
		    { "store_runs_wrong_ids", test_wrong_ids },
		    { "store_runs_reused_id", test_reused_id },
		    { "store_runs_failure_changes_nothing", test_failure_changes_nothing },
		    { "store_runs_wrong_pb_row", test_wrong_pb_row },
		    { "store_runs_queued_mod_value", test_queued_mod_value },
		    { "store_runs_chamber_finish", test_chamber_finish },
		    { "store_runs_many", test_many_runs },
		    { "store_runs_reconnected", test_reconnected },
		    { "store_runs_revision", test_revision },
		};
	}

	const add_tests_t add{ tests };
}
