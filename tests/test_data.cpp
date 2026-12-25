#include "cm_maps.h"
#include "files.h"
#include "json.h"
#include "linux_build.h"
#include "store.h"
#include "store_schema.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"

#include <sqlite3.h>

#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <set>
#include <string>
#include <system_error>
#include <thread>
#include <type_traits>

namespace p2sr::tests {
	namespace {
		namespace fs = std::filesystem;

		bool exec_sql( const std::string& path, const char* sql ) {
			// runs the statements on the file, created when missing.
			sqlite3* database{ };
			bool     ok = sqlite3_open_v2( path.c_str( ), &database, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE,
			                               nullptr ) == SQLITE_OK &&
			          sqlite3_exec( database, sql, nullptr, nullptr, nullptr ) == SQLITE_OK;
			sqlite3_close_v2( database );

			return ok;
		}

		// cached_response waits until every queued write has landed, which
		// makes it the tests' barrier against the worker.
		void flush( const Store& store ) {
			std::string  body;
			std::int64_t fetched_at{ };
			store.cached_response( "flush", body, fetched_at );
		}

		attempt_t make_attempt( const char* map, const char* category, attempt_result_t result, std::int32_t ticks,
		                        std::int64_t started_at, bool practice ) {
			attempt_t attempt{ };
			copy_text( attempt.m_map, map );
			copy_text( attempt.m_category, category );
			attempt.m_result     = result;
			attempt.m_ticks      = ticks;
			attempt.m_started_at = started_at;
			attempt.m_practice   = practice;

			return attempt;
		}

		// an attempt with three splits a, b and exit; zero ticks means not reached.
		void record( Store& store, attempt_result_t result, std::int32_t a, std::int32_t b, std::int32_t exit,
		             std::int64_t started_at, bool practice = false ) {
			const split_t splits[]{ { "a", a }, { "b", b }, { "exit", exit } };
			std::size_t   count = 1;
			std::int32_t  ticks = a;

			if( b ) {
				count = 2;
				ticks = b;
			}

			if( exit ) {
				count = 3;
				ticks = exit;
			}

			store.record_attempt( make_attempt( "sp_a2_column_blocker", "cm", result, ticks, started_at, practice ),
			                      splits, count );
		}

		bool same_splits( const split_t* splits, std::size_t count, const char* const* names,
		                  const std::int32_t* ticks ) {
			for( std::size_t index = 0; index < count; ++index )
				if( std::strcmp( splits[ index ].m_name, names[ index ] ) != 0 ||
				    splits[ index ].m_ticks != ticks[ index ] )
					return false;

			return true;
		}

		// records are plain data, so the game thread hands them to the worker
		// by copy; a store that isn't open drops writes and reads empty.
		bool test_store_closed( ) {
			static_assert( std::is_trivially_copyable_v< attempt_t > );
			static_assert( std::is_trivially_copyable_v< split_t > );
			static_assert( std::is_trivially_copyable_v< chamber_stats_t > );
			static_assert( std::is_trivially_copyable_v< demo_t > );
			static_assert( std::is_trivially_copyable_v< pb_t > );
			static_assert( std::is_trivially_copyable_v< board_pb_t > );

			Store store;

			if( store.open( nullptr ) || store.open( "" ) || store.open( "p2sr_test_data_missing_folder" ) ||
			    store.opened( ) )
				return false;

			const attempt_t attempt = make_attempt( "sp_a2_column_blocker", "cm", attempt_result_t::finished, 565, 0,
			                                        false );
			const split_t   split{ "exit", 565 };
			store.record_attempt( attempt, &split, 1 );
			store.mod_set( "test", "key", "value" );
			const board_pb_t board{ "sp_a2_column_blocker", 500, 0 };
			store.set_board_pbs( "cm", &board, 1 );
			store.close( );

			chamber_stats_t stats{ };
			std::int32_t    history[ max_store_history ]{ };
			std::string     body;
			std::int64_t    fetched_at{ };

			return !store.chamber( "sp_a2_column_blocker", "cm", stats ) && stats.m_pb_ticks == no_time &&
			       stats.m_session_best_ticks == no_time && stats.m_local_pb_ticks == no_time &&
			       stats.m_board_pb_ticks == no_time &&
			       store.history( "sp_a2_column_blocker", "cm", history, max_store_history ) == 0 &&
			       !store.cached_response( "map/sp/1", body, fetched_at ) && !store.mod_get( "test", "key", body );
		}

		// the splits, the session and the PBs those runs leave.
		bool history_splits_and_pbs( const Store& store ) {
			// the PB's splits and the best segments.
			split_t            splits[ max_store_splits ]{ };
			const char* const  names[]{ "a", "b", "exit" };
			const std::int32_t pb[]{ 110, 250, 560 };
			const std::int32_t golds[]{ 90, 140, 300 };

			if( store.pb_splits( "sp_a2_column_blocker", "cm", splits, max_store_splits ) != 3 ||
			    !same_splits( splits, 3, names, pb ) )
				return false;

			if( store.gold_splits( "sp_a2_column_blocker", "cm", splits, max_store_splits ) != 3 ||
			    !same_splits( splits, 3, names, golds ) )
				return false;

			// the session's totals.
			session_stats_t session{ };
			if( !store.session( session ) || session.m_started_at != 1000 || session.m_attempts != 6 ||
			    session.m_pbs != 3 || session.m_play_seconds != ( 250 + 600 + 400 + 650 + 560 + 900 ) / 60 )
				return false;

			// the PBs set, newest first.
			pb_t pbs[ 8 ]{ };

			if( store.recent_pbs( pbs, 8 ) != 3 || std::strcmp( pbs[ 0 ].m_category, "glitchless" ) != 0 ||
			    pbs[ 1 ].m_ticks != 560 || pbs[ 1 ].m_previous_ticks != 600 || pbs[ 2 ].m_ticks != 600 ||
			    pbs[ 2 ].m_previous_ticks != no_time || pbs[ 1 ].m_set_at != 1040 + 560 / 60 )
				return false;

			return true;
		}

		// a session of runs gives the counts, history, splits and PBs.
		bool history_fills( const TempFolder& folder ) {
			// a new store at the current schema.
			Store store;

			if( !store.open( folder.path( ) ) || !store.opened( ) ||
			    store_database_version( folder.file( store_file_name ).c_str( ) ) != store_schema_version )
				return false;

			// a session of runs, resets and one practice run.
			const std::uint32_t revision = store.revision( );
			store.begin_session( 1000 );
			record( store, attempt_result_t::reset, 100, 250, 0, 1001 );
			record( store, attempt_result_t::finished, 120, 300, 600, 1010 );
			record( store, attempt_result_t::finished, 50, 100, 400, 1020,
			        true );  // practice: counted, never timed
			record( store, attempt_result_t::finished, 90, 260, 650, 1030 );
			record( store, attempt_result_t::finished, 110, 250, 560, 1040 );
			store.record_attempt(
			    make_attempt( "sp_a2_column_blocker", "glitchless", attempt_result_t::finished, 900, 1050, false ),
			    nullptr, 0 );
			flush( store );

			if( store.revision( ) == revision )
				return false;

			// the counts and times of the chamber.
			chamber_stats_t stats{ };
			if( !store.chamber( "sp_a2_column_blocker", "cm", stats ) || stats.m_pb_ticks != 560 ||
			    stats.m_attempts != 5 || stats.m_finished != 4 || stats.m_last_attempt_at != 1040 ||
			    stats.m_session_attempts != 5 || stats.m_session_best_ticks != 560 )
				return false;

			// finished run times, oldest first.
			std::int32_t history[ max_store_history ]{ };

			if( store.history( "sp_a2_column_blocker", "cm", history, max_store_history ) != 3 || history[ 0 ] != 600 ||
			    history[ 1 ] != 650 || history[ 2 ] != 560 )
				return false;

			if( !history_splits_and_pbs( store ) )
				return false;

			// categories are apart, and an unplayed map has nothing.
			if( !store.chamber( "sp_a2_column_blocker", "glitchless", stats ) || stats.m_pb_ticks != 900 ||
			    store.chamber( "sp_a2_laser_intro", "cm", stats ) )
				return false;

			return true;
		}

		// a reopened store reads the same, and a new session counts from zero.
		bool history_survives_reopen( const TempFolder& folder ) {
			Store store;

			if( !store.open( folder.path( ) ) )
				return false;

			// everything but the session is read back from disk.
			chamber_stats_t stats{ };
			session_stats_t session{ };

			if( !store.chamber( "sp_a2_column_blocker", "cm", stats ) || stats.m_pb_ticks != 560 ||
			    stats.m_attempts != 5 || stats.m_finished != 4 || stats.m_last_attempt_at != 1040 ||
			    stats.m_session_attempts != 0 || stats.m_session_best_ticks != no_time || store.session( session ) )
				return false;

			std::int32_t       history[ max_store_history ]{ };
			split_t            splits[ max_store_splits ]{ };
			const char* const  names[]{ "a", "b", "exit" };
			const std::int32_t pb[]{ 110, 250, 560 };
			const std::int32_t golds[]{ 90, 140, 300 };
			pb_t               pbs[ 8 ]{ };

			if( store.history( "sp_a2_column_blocker", "cm", history, max_store_history ) != 3 || history[ 2 ] != 560 ||
			    store.pb_splits( "sp_a2_column_blocker", "cm", splits, max_store_splits ) != 3 ||
			    !same_splits( splits, 3, names, pb ) ||
			    store.gold_splits( "sp_a2_column_blocker", "cm", splits, max_store_splits ) != 3 ||
			    !same_splits( splits, 3, names, golds ) || store.recent_pbs( pbs, 8 ) != 3 ||
			    pbs[ 1 ].m_previous_ticks != 600 )
				return false;

			// a new session starts its counts from zero; the PB stands.
			store.begin_session( 2000 );
			record( store, attempt_result_t::finished, 100, 300, 700, 2001 );
			flush( store );

			return store.chamber( "sp_a2_column_blocker", "cm", stats ) && stats.m_session_attempts == 1 &&
			       stats.m_session_best_ticks == 700 && stats.m_pb_ticks == 560 && stats.m_attempts == 6 &&
			       store.session( session ) && session.m_started_at == 2000 && session.m_pbs == 0;
		}

		// attempts become counts, history bars, PBs (run mode only), golds
		// (best segments, from resets too) and session stats; all of it is
		// rebuilt from disk on reopen except the session, which is per start.
		bool test_store_history( ) {
			TempFolder folder{ "history" };

			// the first store is closed before the second one opens the file.
			return history_fills( folder ) && history_survives_reopen( folder );
		}

		// the history keeps the newest max_store_history finished times, and a
		// smaller buffer gets the newest ones, still oldest first.
		bool test_store_history_window( ) {
			TempFolder folder{ "window" };

			// 70 finished runs, read before and after a reopen.
			for( int pass = 0; pass < 2; ++pass ) {
				Store store;

				if( !store.open( folder.path( ) ) )
					return false;

				if( pass == 0 ) {
					for( std::int32_t index = 0; index < 70; ++index )
						store.record_attempt( make_attempt( "sp_a1_intro3", "cm", attempt_result_t::finished,
						                                    1000 + index, index, false ),
						                      nullptr, 0 );

					flush( store );
				}

				// the newest times that fit, oldest first.
				std::int32_t history[ max_store_history ]{ };

				if( store.history( "sp_a1_intro3", "cm", history, max_store_history ) != max_store_history ||
				    history[ 0 ] != 1006 || history[ max_store_history - 1 ] != 1069 )
					return false;

				if( store.history( "sp_a1_intro3", "cm", history, 3 ) != 3 || history[ 0 ] != 1067 ||
				    history[ 2 ] != 1069 )
					return false;
			}

			return true;
		}

		// a run of 200 splits keeps each of them, as its PB's and as golds, and the split where a reset of it ended,
		// the same from the live cache as after a reopen.
		bool test_store_long_run( ) {
			TempFolder        folder{ "long_run" };
			const char* const map      = "sp_a1_intro1";
			const char* const category = "fullgame:rti";

			// split n is at n times 100 ticks.
			std::array< split_t, 200 > run{ };

			for( std::size_t index = 0; index < run.size( ); ++index ) {
				copy_text( run[ index ].m_name, "Map " + std::to_string( index + 1 ) );
				run[ index ].m_ticks = 100 * static_cast< std::int32_t >( index + 1 );
			}

			// read before and after a reopen.
			for( int pass = 0; pass < 2; ++pass ) {
				Store store;

				if( !store.open( folder.path( ) ) )
					return false;

				// one finished run, and one reset after 150 splits.
				if( pass == 0 ) {
					store.record_attempt( make_attempt( map, category, attempt_result_t::finished, 20000, 1, false ),
					                      run.data( ), run.size( ) );
					store.record_attempt( make_attempt( map, category, attempt_result_t::reset, 15050, 2, false ),
					                      run.data( ), 150 );
					flush( store );
				}

				split_t pb[ max_store_splits ]{ };
				split_t golds[ max_store_splits ]{ };
				if( store.pb_splits( map, category, pb, max_store_splits ) != run.size( ) ||
				    store.gold_splits( map, category, golds, max_store_splits ) != run.size( ) )
					return false;

				// in the run's order, each segment 100 ticks long.
				for( std::size_t index = 0; index < run.size( ); ++index ) {
					const split_t& split = run[ index ];
					if( !text_is( pb[ index ].m_name, split.m_name ) || pb[ index ].m_ticks != split.m_ticks ||
					    !text_is( golds[ index ].m_name, split.m_name ) || golds[ index ].m_ticks != 100 )
						return false;
				}

				std::uint32_t resets[ max_store_splits + 1 ]{ };
				if( store.reset_segments( map, category, resets, max_store_splits + 1 ) != 151 || resets[ 150 ] != 1 )
					return false;
			}

			return true;
		}

		// more splits than the store keeps count in its last entry.
		bool long_reset_segments( ) {
			TempFolder        long_folder{ "reset_segments_long" };
			Store             store;
			split_t           splits[ max_store_splits + 3 ]{ };
			const std::size_t many = sizeof( splits ) / sizeof( splits[ 0 ] );

			// an attempt with more splits than fit.
			if( !store.open( long_folder.path( ) ) )
				return false;

			store.record_attempt( make_attempt( "sp_a1_intro1", "cm", attempt_result_t::reset, 5, 1, false ), splits,
			                      many );
			flush( store );
			std::uint32_t all[ max_store_splits + 3 ]{ };
			const bool    live = store.reset_segments( "sp_a1_intro1", "cm", all, many ) == max_store_splits + 1 &&
			                  all[ max_store_splits ] == 1;
			store.close( );

			if( !store.open( long_folder.path( ) ) )
				return false;

			// the same after a reopen.
			std::uint32_t reopened[ max_store_splits + 3 ]{ };
			return live && store.reset_segments( "sp_a1_intro1", "cm", reopened, many ) == max_store_splits + 1 &&
			       reopened[ max_store_splits ] == 1;
		}

		// where reset attempts ended: by the splits they reached, run
		// and practice alike, the same from the live cache as after a reopen;
		// a short capacity folds the furthest into its last count.
		bool test_store_reset_segments( ) {
			TempFolder folder{ "reset_segments" };

			// read before and after a reopen.
			for( int pass = 0; pass < 2; ++pass ) {
				Store store;

				if( !store.open( folder.path( ) ) )
					return false;

				if( pass == 0 ) {
					record( store, attempt_result_t::reset, 10, 0, 0, 1 );   // 1 split
					record( store, attempt_result_t::reset, 10, 20, 0, 2 );  // 2 splits
					record( store, attempt_result_t::reset, 10, 20, 0, 3, true );
					record( store, attempt_result_t::finished, 10, 20, 30, 4 );  // finished: not a reset
					store.record_attempt(
					    make_attempt( "sp_a2_column_blocker", "cm", attempt_result_t::reset, 5, 5, false ), nullptr,
					    0 );
					store.record_attempt(
					    make_attempt( "sp_a2_column_blocker", "other", attempt_result_t::reset, 5, 6, false ), nullptr,
					    0 );
					flush( store );
				}

				// resets by the number of splits reached.
				std::uint32_t counts[ 4 ]{ 9, 9, 9, 9 };

				if( store.reset_segments( "sp_a2_column_blocker", "cm", counts, 4 ) != 3 || counts[ 0 ] != 1 ||
				    counts[ 1 ] != 1 || counts[ 2 ] != 2 )
					return false;

				std::uint32_t folded[ 2 ]{ };

				if( store.reset_segments( "sp_a2_column_blocker", "cm", folded, 2 ) != 2 || folded[ 0 ] != 1 ||
				    folded[ 1 ] != 3 )
					return false;

				chamber_stats_t stats{ };
				if( !store.chamber( "sp_a2_column_blocker", "cm", stats ) || stats.m_attempts - stats.m_finished != 4 )
					return false;

				if( store.reset_segments( "sp_a2_column_blocker", "other", counts, 4 ) != 1 || counts[ 0 ] != 1 ||
				    store.reset_segments( "sp_a1_intro1", "cm", counts, 4 ) != 0 ||
				    store.reset_segments( "sp_a2_column_blocker", "cm", counts, 0 ) != 0 ||
				    store.reset_segments( nullptr, "cm", counts, 4 ) != 0 )
					return false;
			}

			return long_reset_segments( );
		}

		// close( ) finishes everything queued before it returns, so a burst of
		// writes right before shutdown is never lost.
		bool test_store_flush_on_close( ) {
			TempFolder folder{ "flush" };
			{
				// 300 attempts, then close at once.
				Store store;

				if( !store.open( folder.path( ) ) )
					return false;

				const split_t splits[]{ { "a", 10 }, { "exit", 20 } };

				for( int index = 0; index < 300; ++index )
					store.record_attempt(
					    make_attempt( "mp_coop_doors", "cm",
					                  index % 2 ? attempt_result_t::finished : attempt_result_t::reset, 20 + index,
					                  index, false ),
					    splits, 2 );

				store.close( );
				store.close( );

				// writes after close are dropped.
				store.record_attempt( make_attempt( "mp_coop_doors", "cm", attempt_result_t::finished, 5, 0, false ),
				                      splits, 2 );
			}

			// all of them are there.
			Store           store;
			chamber_stats_t stats{ };

			return store.open( folder.path( ) ) && store.chamber( "mp_coop_doors", "cm", stats ) &&
			       stats.m_attempts == 300 && stats.m_finished == 150 && stats.m_pb_ticks == 21;
		}

		// a write is committed to disk once the worker has taken it, before
		// close: another connection sees it while the first store is open, so
		// an abrupt exit loses at most what was still queued.
		bool test_store_committed_before_close( ) {
			TempFolder folder{ "committed" };
			Store      writer;

			if( !writer.open( folder.path( ) ) )
				return false;

			// one attempt and one mod value.
			writer.record_attempt( make_attempt( "sp_a4_finale4", "cm", attempt_result_t::finished, 3000, 1, false ),
			                       nullptr, 0 );
			writer.mod_set( "timer_mod", "theme", "dark" );
			flush( writer );

			// a second connection reads them while the first is open.
			Store           reader;
			chamber_stats_t stats{ };
			std::string     value;
			const bool      seen = reader.open( folder.path( ) ) && reader.chamber( "sp_a4_finale4", "cm", stats ) &&
			                  stats.m_pb_ticks == 3000 && reader.mod_get( "timer_mod", "theme", value ) &&
			                  value == "dark";
			reader.close( );
			writer.close( );

			return seen;
		}

		// a store at an older schema version migrates forward and keeps its
		// rows; a version beyond the newest can't be targeted.
		bool test_store_migrations( ) {
			TempFolder        folder{ "migrations" };
			const std::string path = folder.file( store_file_name );
			if( !migrate_store_database( path.c_str( ), 1 ) || store_database_version( path.c_str( ) ) != 1 ||
			    migrate_store_database( path.c_str( ), store_schema_version + 1 ) )
				return false;

			// a version 1 store has no demo index yet.
			if( exec_sql( path, "select count( * ) from demos" ) )
				return false;

			if( !exec_sql(
			        path,

			        // rows in the old schema.
			        "insert into sessions ( id, started_at ) values ( 1, 100 );"
			        "insert into attempts ( id, session_id, map, category, result, ticks, started_at, coop, practice, "
			        "demo ) "
			        "values ( 1, 1, 'sp_a2_bts1', 'cm', 0, 500, 100, 0, 0, '' );"
			        "insert into attempt_splits ( attempt_id, position, name, ticks ) values ( 1, 0, 'exit', 500 );"
			        "insert into pbs ( map, category, attempt_id, ticks, set_at ) values ( 'sp_a2_bts1', 'cm', 1, 500, "
			        "108 );"
			        "insert into pb_history ( map, category, ticks, previous_ticks, set_at, session_id ) values ( "
			        "'sp_a2_bts1', 'cm', 500, -1, 108, 1 );" ) )
				return false;

			{
				Store store;

				if( !store.open( folder.path( ) ) || store_database_version( path.c_str( ) ) != store_schema_version )
					return false;

				// the old rows are there, and the new tables take writes.
				chamber_stats_t stats{ };
				split_t         splits[ 4 ]{ };

				if( !store.chamber( "sp_a2_bts1", "cm", stats ) || stats.m_pb_ticks != 500 || stats.m_attempts != 1 ||
				    store.pb_splits( "sp_a2_bts1", "cm", splits, 4 ) != 1 || splits[ 0 ].m_ticks != 500 )
					return false;

				demo_t demo{ "sp_a2_bts1_pb.dem", "sp_a2_bts1", 500, 120, true };
				store.record_demo( demo );
				store.mod_set( "mod", "key", "value" );
			}

			Store       store;
			demo_t      demos[ 2 ]{ };
			std::string value;

			return store.open( folder.path( ) ) && store.demos( nullptr, demos, 2 ) == 1 && demos[ 0 ].m_pb &&
			       store.mod_get( "mod", "key", value ) && value == "value";
		}

		// a store written by a newer client is left alone (not even switched
		// to WAL), and the store stays closed rather than guessing its schema.
		bool test_store_newer_schema( ) {
			// a database from a newer schema.
			TempFolder        folder{ "newer" };
			const std::string path = folder.file( store_file_name );
			if( !exec_sql( path, "create table future ( x ); pragma user_version = 99;" ) )
				return false;

			Store store;
			return !store.open( folder.path( ) ) && !store.opened( ) && store_database_version( path.c_str( ) ) == 99 &&
			       folder.count( "history.db.corrupt" ) == 0 && folder.count( "history.db-wal" ) == 0;
		}

		// a file that isn't a database, or one cut short, is moved aside and
		// reported, and a fresh store starts in its place.
		bool test_store_corrupt( ) {
			TempFolder        folder{ "corrupt" };
			const std::string path = folder.file( store_file_name );
			std::string       garbage;

			// a file that isn't a database.
			for( int index = 0; index < 512; ++index )
				garbage += "this is not a database. ";

			write_file( path, garbage );

			{
				// it is moved aside and the new store takes writes.
				Store       store;
				std::string moved_to;

				if( !store.open( folder.path( ) ) || !last_store_recovery( moved_to ) ||
				    folder.count( "history.db.corrupt-" ) != 1 || read_text( moved_to ) != garbage )
					return false;

				store.record_attempt( make_attempt( "sp_a3_end", "cm", attempt_result_t::finished, 1200, 1, false ),
				                      nullptr, 0 );
				store.begin_session( 5 );

				for( int index = 0; index < 50; ++index )
					store.record_attempt(
					    make_attempt( "sp_a3_end", "cm", attempt_result_t::reset, 10 + index, index, false ), nullptr,
					    0 );

				flush( store );

				chamber_stats_t stats{ };
				if( !store.chamber( "sp_a3_end", "cm", stats ) || stats.m_pb_ticks != 1200 || stats.m_attempts != 51 )
					return false;
			}

			// keep the first pages (the schema) and drop the tables they
			// point at.
			std::error_code error;
			fs::resize_file( fs::u8path( path ), 4096 * 2, error );

			if( error )
				return false;

			// the cut file is moved aside too.
			Store           store;
			chamber_stats_t stats{ };

			return store.open( folder.path( ) ) && folder.count( "history.db.corrupt-" ) == 2 &&
			       !store.chamber( "sp_a3_end", "cm", stats ) &&
			       store_database_version( path.c_str( ) ) == store_schema_version;
		}

		// the demo index: newest first, replaced by file name, forgotten on
		// request, filtered by map.
		bool test_store_demos( ) {
			TempFolder folder{ "demos" };

			// read before and after a reopen.
			for( int pass = 0; pass < 2; ++pass ) {
				Store store;

				if( !store.open( folder.path( ) ) )
					return false;

				if( pass == 0 ) {
					store.record_demo( { "a_1.dem", "sp_a1_intro3", 500, 100, false } );
					store.record_demo( { "b_1.dem", "sp_a1_intro4", 600, 300, false } );
					store.record_demo( { "a_2.dem", "sp_a1_intro3", 450, 200, false } );
					store.record_demo( { "a_1.dem", "sp_a1_intro3", 400, 400, true } );
					store.record_demo( { "", "sp_a1_intro3", 1, 1, false } );
					store.forget_demo( "b_1.dem" );
					store.forget_demo( nullptr );
					flush( store );
				}

				// newest first, the replaced and forgotten ones gone.
				demo_t demos[ 4 ]{ };

				if( store.demos( nullptr, demos, 4 ) != 2 || std::strcmp( demos[ 0 ].m_file, "a_1.dem" ) != 0 ||
				    !demos[ 0 ].m_pb || demos[ 0 ].m_ticks != 400 || std::strcmp( demos[ 1 ].m_file, "a_2.dem" ) != 0 )
					return false;

				if( store.demos( "sp_a1_intro3", demos, 1 ) != 1 || store.demos( "sp_a1_intro4", demos, 4 ) != 0 ||
				    store.demos( nullptr, nullptr, 4 ) != 0 )
					return false;
			}

			return true;
		}

		// leaderboard responses are raw bytes by key; ones older than the
		// maximum age are dropped when the store opens.
		bool test_store_board_cache( ) {
			TempFolder         folder{ "board" };
			const std::int64_t now = static_cast< std::int64_t >( std::time( nullptr ) );
			const char         body[]{ 'a', 'b', '\0', 'c', 'd' };
			{
				Store store;

				// one response, one too old and one without a key.
				if( !store.open( folder.path( ) ) )
					return false;

				store.cache_response( "map/sp/47458", body, sizeof( body ), now );
				store.cache_response( "old", "x", 1, now - board_cache_max_age - 10 );
				store.cache_response( nullptr, "x", 1, now );

				std::string  cached;
				std::int64_t fetched_at{ };
				if( !store.cached_response( "map/sp/47458", cached, fetched_at ) ||
				    cached != std::string( body, sizeof( body ) ) || fetched_at != now ||
				    store.cached_response( "missing", cached, fetched_at ) || !cached.empty( ) || fetched_at != 0 )
					return false;

				// a newer response replaces it.
				store.cache_response( "map/sp/47458", "new", 3, now + 1 );

				if( !store.cached_response( "map/sp/47458", cached, fetched_at ) || cached != "new" ||
				    fetched_at != now + 1 )
					return false;
			}

			// the old one is gone after a reopen.
			Store       store;
			std::string cached;

			std::int64_t fetched_at{ };
			if( !store.open( folder.path( ) ) || store.cached_response( "old", cached, fetched_at ) ||
			    !store.cached_response( "map/sp/47458", cached, fetched_at ) )
				return false;

			// fresh only within the time to live, and never from the future.
			return board_cache_fresh( now - 10, now, board_cache_ttl ) &&
			       !board_cache_fresh( now - board_cache_ttl, now, board_cache_ttl ) &&
			       !board_cache_fresh( now + 60, now, board_cache_ttl ) &&
			       !board_cache_fresh( 0, now, board_cache_ttl );
		}

		// each mod has its own namespace; a value is readable right after it
		// is set, survives a reopen, and a null value removes it.
		bool test_store_mod_values( ) {
			TempFolder folder{ "mods" };
			{
				Store store;

				if( !store.open( folder.path( ) ) )
					return false;

				// two mods, one removed value and two bad writes.
				const std::uint32_t revision = store.revision( );
				std::string         value;
				store.mod_set( "splits_plus", "layout", "compact" );
				store.mod_set( "other_mod", "layout", "wide" );
				store.mod_set( "splits_plus", "gone", "soon" );
				store.mod_set( "splits_plus", "gone", nullptr );
				store.mod_set( "", "layout", "x" );
				store.mod_set( "splits_plus", nullptr, "x" );

				if( !store.mod_get( "splits_plus", "layout", value ) || value != "compact" ||
				    !store.mod_get( "other_mod", "layout", value ) || value != "wide" ||
				    store.mod_get( "splits_plus", "gone", value ) || store.revision( ) == revision )
					return false;
			}

			Store       store;
			std::string value;

			return store.open( folder.path( ) ) && store.mod_get( "splits_plus", "layout", value ) &&
			       value == "compact" && store.mod_get( "other_mod", "layout", value ) && value == "wide" &&
			       !store.mod_get( "splits_plus", "gone", value ) && !store.mod_get( nullptr, "layout", value );
		}

		// bad writes are dropped and bad reads are empty; nothing crashes.
		bool test_store_bad_input( ) {
			TempFolder folder{ "bad_input" };
			Store      store;

			if( !store.open( folder.path( ) ) )
				return false;

			// more splits than fit, and empty or impossible attempts.
			split_t splits[ max_store_splits + 40 ]{ };

			for( std::size_t index = 0; index < std::size( splits ); ++index ) {
				std::snprintf( splits[ index ].m_name, sizeof( splits[ index ].m_name ), "split %u",
				               static_cast< unsigned >( index ) );
				splits[ index ].m_ticks = static_cast< std::int32_t >( index + 1 );
			}

			store.record_attempt( make_attempt( "", "cm", attempt_result_t::finished, 10, 0, false ), nullptr, 0 );
			store.record_attempt( make_attempt( "sp_a1_intro1", "", attempt_result_t::finished, 10, 0, false ), nullptr,
			                      0 );
			store.record_attempt( make_attempt( "sp_a1_intro1", "cm", attempt_result_t::finished, -5, 0, false ),
			                      nullptr, 0 );
			store.record_attempt( make_attempt( "sp_a1_intro1", "cm", attempt_result_t::finished, 10, 0, false ),
			                      nullptr, 3 );
			store.record_attempt( make_attempt( "sp_a1_intro1", "cm", attempt_result_t::finished, 100, 0, false ),
			                      splits, std::size( splits ) );

			// a full-width field without a terminator is cut, never overread.
			attempt_t wide = make_attempt( "x", "cm", attempt_result_t::reset, 1, 0, false );
			std::memset( wide.m_map, 'w', sizeof( wide.m_map ) );
			store.record_attempt( wide, nullptr, 0 );
			flush( store );

			// only the good ones were kept.
			chamber_stats_t   stats{ };
			split_t           read[ max_store_splits ]{ };
			std::int32_t      ticks[ 4 ]{ };
			const std::string wide_map( sizeof( wide.m_map ), 'w' );

			return store.chamber( "sp_a1_intro1", "cm", stats ) && stats.m_attempts == 1 &&
			       store.pb_splits( "sp_a1_intro1", "cm", read, max_store_splits ) == max_store_splits &&
			       read[ max_store_splits - 1 ].m_ticks == static_cast< std::int32_t >( max_store_splits ) &&
			       store.chamber( wide_map.c_str( ), "cm", stats ) && !store.chamber( nullptr, "cm", stats ) &&
			       store.history( "sp_a1_intro1", "cm", nullptr, 4 ) == 0 &&
			       store.history( "sp_a1_intro1", nullptr, ticks, 4 ) == 0 && store.recent_pbs( nullptr, 4 ) == 0;
		}

		// the official CM chambers: 60 single player and 48 coop, unique
		// file names and the right chapter sizes.
		bool test_cm_maps( ) {
			const std::size_t sp_chapters[]{ 9, 8, 9, 5, 4, 6, 4, 11, 4 };
			const std::size_t coop_chapters[]{ 6, 8, 8, 9, 8, 9 };

			std::set< std::string > files;
			std::size_t             sp_counts[ 10 ]{ };
			std::size_t             coop_counts[ 7 ]{ };

			// every map has a unique file, a name and a chapter.
			for( const cm_map_t& map : cm_maps ) {
				if( !files.insert( map.m_file ).second || !map.m_name[ 0 ] ||
				    !cm_chapter_name( map.m_mode, map.m_chapter ) )
					return false;

				const bool coop = map.m_mode == cm_mode_t::coop;
				if( coop != ( std::strncmp( map.m_file, "mp_coop_", 8 ) == 0 ) || map.m_chapter > ( coop ? 6 : 9 ) )
					return false;

				++( coop ? coop_counts : sp_counts )[ map.m_chapter ];
			}

			// each chapter has its size.
			for( std::size_t chapter = 0; chapter < 9; ++chapter )
				if( sp_counts[ chapter + 1 ] != sp_chapters[ chapter ] )
					return false;

			for( std::size_t chapter = 0; chapter < 6; ++chapter )
				if( coop_counts[ chapter + 1 ] != coop_chapters[ chapter ] )
					return false;

			// lookups by file name.
			const cm_map_t* blocker = find_cm_map( "sp_a2_column_blocker" );
			return blocker && std::strcmp( blocker->m_name, "Column Blocker" ) == 0 && blocker->m_chapter == 4 &&
			       !find_cm_map( "sp_a2_bts6" ) && !find_cm_map( "mp_coop_lobby_3" ) && !find_cm_map( nullptr ) &&
			       std::strcmp( cm_chapter_name( cm_mode_t::coop, 6 ), "Art Therapy" ) == 0 &&
			       !cm_chapter_name( cm_mode_t::single_player, 10 );
		}

		// both personal bests of the history, newest first, and only for their own chamber and category.
		bool history_reads_back( const Store& store ) {
			pb_t pbs[ 4 ]{ };
			return store.pb_history( "sp_a2_column_blocker", "cm", pbs, 4 ) == 2 && pbs[ 0 ].m_ticks == 560 &&
			       pbs[ 0 ].m_previous_ticks == 600 && pbs[ 1 ].m_ticks == 600 &&
			       pbs[ 1 ].m_previous_ticks == no_time &&
			       store.pb_history( "sp_a2_column_blocker", "cm", pbs, 1 ) == 1 && pbs[ 0 ].m_ticks == 560 &&
			       store.pb_history( "sp_a2_column_blocker", "glitchless", pbs, 4 ) == 0 &&
			       store.pb_history( "sp_a2_laser_intro", "cm", pbs, 4 ) == 0 &&
			       store.pb_history( nullptr, "cm", pbs, 4 ) == 0;
		}

		// a chamber's PBs, newest first, from the cache and again after a
		// reopen; practice attempts never add one.
		bool test_store_pb_history( ) {

			TempFolder folder{ "pb_history" };
			{
				Store store;

				// runs, after one practice run.
				pb_t pbs[ 4 ]{ };

				if( store.pb_history( "sp_a2_column_blocker", "cm", pbs, 4 ) != 0 || !store.open( folder.path( ) ) )
					return false;

				record( store, attempt_result_t::finished, 50, 100, 400, 1000, true );  // practice: never a PB
				record( store, attempt_result_t::finished, 120, 300, 600, 1010 );
				record( store, attempt_result_t::finished, 90, 260, 650, 1020 );
				record( store, attempt_result_t::finished, 110, 250, 560, 1030 );
				flush( store );

				if( !history_reads_back( store ) )
					return false;
			}

			Store store;
			return store.open( folder.path( ) ) && history_reads_back( store );
		}

		// a local run slower than the board PB keeps the board's; a faster one becomes the PB.
		bool local_run_against_board( Store& store ) {
			chamber_stats_t stats{ };

			// a local run between the two is a local PB with its splits and
			// history, yet the PB stays the board's; a faster one is the PB.
			record( store, attempt_result_t::finished, 110, 280, 580, 1020 );
			flush( store );
			split_t    splits[ max_store_splits ]{ };
			pb_t       history[ 4 ]{ };
			const bool slower = store.chamber( "sp_a2_column_blocker", "cm", stats ) && stats.m_pb_ticks == 560 &&
			                    stats.m_local_pb_ticks == 580 &&
			                    store.pb_splits( "sp_a2_column_blocker", "cm", splits, max_store_splits ) == 3 &&
			                    splits[ 2 ].m_ticks == 580 &&
			                    store.pb_history( "sp_a2_column_blocker", "cm", history, 4 ) == 2 &&
			                    history[ 0 ].m_ticks == 580;
			record( store, attempt_result_t::finished, 100, 250, 540, 1030 );
			flush( store );
			const bool faster = store.chamber( "sp_a2_column_blocker", "cm", stats ) && stats.m_pb_ticks == 540 &&
			                    stats.m_local_pb_ticks == 540 && stats.m_board_pb_ticks == 560;

			return slower && faster;
		}

		// count 0 clears the board PBs, and they are never written to disk.
		bool board_pbs_clear( Store& store, const TempFolder& folder, const board_pb_t* pbs ) {
			chamber_stats_t stats{ };

			// count 0: local only again, and a revision for the screens.
			const std::uint32_t cleared_from = store.revision( );
			store.set_board_pbs( "cm", nullptr, 0 );
			const bool cleared = store.revision( ) != cleared_from &&
			                     !store.chamber( "sp_a2_laser_intro", "cm", stats ) &&
			                     store.chamber( "sp_a2_column_blocker", "cm", stats ) && stats.m_pb_ticks == 540 &&
			                     stats.m_board_pb_ticks == no_time &&
			                     store.chamber( "sp_a2_column_blocker", "glitchless", stats ) &&
			                     stats.m_pb_ticks == 900;

			// in memory only: a reopened store has none until the boards
			// push them again, and a closed one ignores them.
			store.set_board_pbs( "cm", pbs, 5 );
			store.close( );
			store.set_board_pbs( "cm", pbs, 5 );
			const bool closed   = !store.chamber( "sp_a2_laser_intro", "cm", stats );
			const bool reopened = store.open( folder.path( ) ) && !store.chamber( "sp_a2_laser_intro", "cm", stats ) &&
			                      store.chamber( "sp_a2_column_blocker", "cm", stats ) && stats.m_pb_ticks == 540 &&
			                      stats.m_local_pb_ticks == 540 && stats.m_board_pb_ticks == no_time;

			return cleared && closed && reopened;
		}

		// the player's board PBs: chamber( ) gives the better of the local and board PB, and both on their own. local
		// runs stay the client's own; count 0 brings back the local-only PBs; board times live in memory.
		bool test_store_board_pbs( ) {
			TempFolder folder{ "board_pbs" };
			Store      store;

			// a local PB of 600.
			if( !store.open( folder.path( ) ) )
				return false;

			record( store, attempt_result_t::finished, 120, 300, 600, 1000 );
			flush( store );

			// a board-only chamber, a repeated map (its best counts) and
			// entries without a map or a time, which are skipped.
			const std::uint32_t before = store.revision( );
			const board_pb_t    pbs[]{ { "sp_a2_column_blocker", 560, 1700000000 },
			                           { "sp_a2_laser_intro", 700, 1700000000 },
			                           { "", 100, 0 },
			                           { "sp_a2_laser_intro", 650, 1700000100 },
			                           { "sp_a2_bts1", no_time, 0 } };
			store.set_board_pbs( "cm", pbs, 5 );
			const std::uint32_t after = store.revision( );

			chamber_stats_t stats{ };
			const bool      board = store.chamber( "sp_a2_column_blocker", "cm", stats ) && stats.m_pb_ticks == 560 &&
			                   stats.m_local_pb_ticks == 600 && stats.m_board_pb_ticks == 560 &&
			                   stats.m_attempts == 1 && store.chamber( "sp_a2_laser_intro", "cm", stats ) &&
			                   stats.m_pb_ticks == 650 && stats.m_local_pb_ticks == no_time &&
			                   stats.m_board_pb_ticks == 650 && stats.m_attempts == 0 &&
			                   !store.chamber( "sp_a2_bts1", "cm", stats ) && stats.m_pb_ticks == no_time &&
			                   !store.chamber( "sp_a2_column_blocker", "glitchless", stats );

			// the same times again change nothing; another category leaves
			// "cm" alone.
			store.set_board_pbs( "cm", pbs, 5 );
			const bool       same = after != before && store.revision( ) == after;
			const board_pb_t other{ "sp_a2_column_blocker", 900, 0 };
			const split_t    exit{ "exit", 950 };
			store.set_board_pbs( "glitchless", &other, 1 );
			store.record_attempt(
			    make_attempt( "sp_a2_column_blocker", "glitchless", attempt_result_t::finished, 950, 1010, false ),
			    &exit, 1 );
			flush( store );
			const bool categories = store.chamber( "sp_a2_column_blocker", "glitchless", stats ) &&
			                        stats.m_pb_ticks == 900 && stats.m_local_pb_ticks == 950 &&
			                        store.chamber( "sp_a2_column_blocker", "cm", stats ) &&
			                        stats.m_board_pb_ticks == 560;

			const bool local = local_run_against_board( store );

			// bad input is ignored.
			store.set_board_pbs( nullptr, pbs, 1 );
			store.set_board_pbs( "", pbs, 1 );
			store.set_board_pbs( "cm", nullptr, 3 );
			const bool ignored = store.chamber( "sp_a2_laser_intro", "cm", stats ) && stats.m_pb_ticks == 650;

			return board && same && categories && local && ignored && board_pbs_clear( store, folder, pbs );
		}

		// what the boards' import hands the store: the player's board
		// PBs, their PB history and the golds of their board runs.
		struct import_data_t {
			board_pb_t   m_pbs[ 2 ];
			pb_t         m_history[ 3 ];
			board_gold_t m_golds[ 3 ];
		};

		import_data_t import_data( ) {
			import_data_t data{ };

			// two board PBs and three history rows.
			data.m_pbs[ 0 ] = { "sp_a2_column_blocker", 500, 3000 };
			data.m_pbs[ 1 ] = { "sp_a1_intro1", 800, 2500 };
			const char* const  maps[]{ "sp_a2_column_blocker", "sp_a2_column_blocker", "sp_a1_intro1" };
			const std::int32_t ticks[]{ 500, 520, 800 };
			const std::int32_t previous[]{ 520, no_time, no_time };
			const std::int64_t set_at[]{ 3000, 2000, 2500 };

			for( std::size_t index = 0; index < 3; ++index ) {
				pb_t& pb = data.m_history[ index ];
				copy_text( pb.m_map, maps[ index ] );
				copy_text( pb.m_category, "cm" );
				pb.m_ticks          = ticks[ index ];
				pb.m_previous_ticks = previous[ index ];
				pb.m_set_at         = set_at[ index ];
				pb.m_board          = true;
			}

			// a beats the local gold, b doesn't, c is new.
			const char* const  names[]{ "a", "b", "c" };
			const std::int32_t segments[]{ 80, 200, 50 };

			for( std::size_t index = 0; index < 3; ++index ) {
				copy_text( data.m_golds[ index ].m_map, "sp_a2_column_blocker" );
				copy_text( data.m_golds[ index ].m_segment.m_name, names[ index ] );
				data.m_golds[ index ].m_segment.m_ticks = segments[ index ];
			}

			return data;
		}

		void import( Store& store, const import_data_t& data ) {
			store.import_board( "cm", { data.m_pbs, 2 }, { data.m_history, 3 }, { data.m_golds, 3 } );
		}

		bool local_run_beats_import( Store& store, const std::string& path ) {
			chamber_stats_t stats{ };
			split_t         golds[ 8 ]{ };
			pb_t            history[ 8 ]{ };

			// a local run that beats the board PB and gold a: the player's own now.
			record( store, attempt_result_t::finished, 70, 210, 450, 4000 );
			flush( store );
			return store.chamber( "sp_a2_column_blocker", "cm", stats ) && stats.m_pb_ticks == 450 &&
			       stats.m_local_pb_ticks == 450 && store.gold_splits( "sp_a2_column_blocker", "cm", golds, 8 ) == 4 &&
			       golds[ 0 ].m_ticks == 70 && query_number( path, "select source from golds where name = 'a'" ) == 0 &&
			       store.pb_history( "sp_a2_column_blocker", "cm", history, 8 ) == 4 && history[ 0 ].m_ticks == 450 &&
			       !history[ 0 ].m_board;
		}

		// the import into a store with a local run, imported twice, then beaten by a faster run.
		bool board_import_lands( const TempFolder& folder, const import_data_t& data ) {
			const std::string path = folder.file( store_file_name );
			Store             store;

			if( !store.open( folder.path( ) ) )
				return false;

			// a local run first: golds a 110, b 140, exit 310; PB 560.
			record( store, attempt_result_t::finished, 110, 250, 560, 1000 );
			flush( store );
			const std::uint32_t revision = store.revision( );
			import( store, data );
			flush( store );

			chamber_stats_t stats{ };

			const bool pbs = store.revision( ) != revision && store.chamber( "sp_a2_column_blocker", "cm", stats ) &&
			                 stats.m_pb_ticks == 500 && stats.m_local_pb_ticks == 560 &&
			                 stats.m_board_pb_ticks == 500 && stats.m_attempts == 1 &&
			                 store.chamber( "sp_a1_intro1", "cm", stats ) && stats.m_pb_ticks == 800 &&
			                 stats.m_local_pb_ticks == no_time && stats.m_attempts == 0;

			// newest first by when they were set, the local PB among them.
			pb_t       history[ 8 ]{ };
			const bool histories = store.pb_history( "sp_a2_column_blocker", "cm", history, 8 ) == 3 &&
			                       history[ 0 ].m_ticks == 500 && history[ 0 ].m_board &&
			                       history[ 0 ].m_previous_ticks == 520 && history[ 1 ].m_ticks == 520 &&
			                       history[ 1 ].m_board && history[ 2 ].m_ticks == 560 && !history[ 2 ].m_board &&
			                       store.recent_pbs( history, 8 ) == 4 && history[ 0 ].m_ticks == 500 &&
			                       history[ 1 ].m_ticks == 800;

			split_t            golds[ 8 ]{ };
			const char* const  names[]{ "a", "b", "exit", "c" };
			const std::int32_t ticks[]{ 80, 140, 310, 50 };
			const bool         gold = store.gold_splits( "sp_a2_column_blocker", "cm", golds, 8 ) == 4 &&
			                  same_splits( golds, 4, names, ticks );

			const bool sources = query_number( path, "select count( * ) from golds where source = 1" ) == 2 &&
			                     query_number( path, "select source from golds where name = 'b'" ) == 0 &&
			                     query_number( path, "select count( * ) from pb_history where source = 1" ) == 3 &&
			                     query_number( path, "select count( * ) from pb_history where source = 0" ) == 1 &&
			                     query_number( path, "select count( * ) from board_pbs" ) == 2;

			// again: no row twice.
			import( store, data );
			flush( store );
			const bool once = query_number( path, "select count( * ) from golds" ) == 4 &&
			                  query_number( path, "select count( * ) from pb_history" ) == 4 &&
			                  query_number( path, "select count( * ) from board_pbs" ) == 2 &&
			                  store.pb_history( "sp_a2_column_blocker", "cm", history, 8 ) == 3;

			const bool local = local_run_beats_import( store, path );

			// bad input is ignored.
			store.import_board( nullptr, { data.m_pbs, 2 }, { }, { } );
			store.import_board( "cm", { nullptr, 2 }, { }, { } );
			flush( store );
			const bool ignored = query_number( path, "select count( * ) from board_pbs" ) == 2;

			return pbs && histories && gold && sources && once && local && ignored;
		}

		// the imported rows are still there after a reopen.
		bool board_import_survives_reopen( const TempFolder& folder ) {
			Store           store;
			chamber_stats_t stats{ };
			pb_t            history[ 8 ]{ };
			split_t         golds[ 8 ]{ };

			return store.open( folder.path( ) ) && store.chamber( "sp_a1_intro1", "cm", stats ) &&
			       stats.m_board_pb_ticks == 800 && stats.m_pb_ticks == 800 &&
			       store.pb_history( "sp_a2_column_blocker", "cm", history, 8 ) == 4 && history[ 1 ].m_board &&
			       history[ 1 ].m_ticks == 500 && store.gold_splits( "sp_a2_column_blocker", "cm", golds, 8 ) == 4 &&
			       golds[ 3 ].m_ticks == 50;
		}

		// an import lands on disk marked as from the boards, takes a gold only where it beats the local one, and
		// replaces an earlier import's rows; a later faster local run wins, and everything survives a reopen.
		bool test_store_board_import( ) {
			TempFolder          folder{ "import" };
			const import_data_t data = import_data( );

			// the first store is closed before the second one opens the file.
			return board_import_lands( folder, data ) && board_import_survives_reopen( folder );
		}

		// the writer's output is pretty, ordered, escaped, and parses back.
		bool test_json_writer( ) {
			// one of each kind of value.
			json::writer_t writer;
			writer.begin_object( );
			writer.member( "name", "a \"b\"\n" );
			writer.member( "count", std::int64_t{ -7 } );
			writer.member( "on", true );
			writer.key( "list" );
			writer.begin_array( );
			writer.integer( 1 );
			writer.number( 0.1 );
			writer.begin_object( );
			writer.end_object( );
			writer.end_array( );
			writer.key( "empty" );
			writer.begin_array( );
			writer.end_array( );
			writer.key( "nothing" );
			writer.null( );
			writer.end_object( );

			// the text, and what parsing it gives back.
			const std::string expected =
			    "{\n  \"name\": \"a \\\"b\\\"\\u000a\",\n  \"count\": -7,\n  \"on\": true,\n  \"list\": [\n    1,\n    "
			    "0.1,\n    {}\n  ],\n  \"empty\": [],\n  \"nothing\": null\n}";
			json::value_t parsed;

			return writer.str( ) == expected && json::parse( writer.str( ).data( ), writer.str( ).size( ), parsed ) &&
			       json::text( parsed, "name" ) == "a \"b\"\n" && json::integer( parsed, "count" ) == -7 &&
			       json::member( parsed, "list" )->m_items.size( ) == 3 &&
			       json::member( parsed, "list" )->m_items[ 1 ].m_number == 0.1;
		}

		// the durable write replaces the file, leaves no temporary and
		// refuses a folder that isn't there.
		bool test_write_file_durable( ) {
			TempFolder        folder{ "durable" };
			const std::string path = folder.file( "state.ini" );
			std::string       back;

			// written and replaced.
			if( !write_file_durable( path, "one" ) || !write_file_durable( path, "two" ) || !read_file( path, back ) ||
			    back != "two" || folder.count( "state.ini.tmp" ) != 0 )
				return false;

			// no folder, no file.
			return !write_file_durable( folder.file( "missing/state.ini" ), "x" );
		}

		void let_go_later( std::ifstream& held ) {
			std::this_thread::sleep_for( std::chrono::milliseconds{ 30 } );
			held.close( );
		}

		// saves over a file that another program lets go of a moment later.
		bool save_while_held( const std::string& path, const char* text ) {
			std::ifstream held{ fs::u8path( path ) };
			std::thread   other{ let_go_later, std::ref( held ) };
			const bool    saved = write_file( path, text );
			other.join( );

			return saved && read_text( path ) == text;
		}

		// an antivirus holds a file for a moment after a save. the next save waits for it, and leaves the old file whole
		// when it stays held, which only Windows cares about.
		bool test_write_file_held( ) {
			TempFolder        folder{ "held_file" };
			const std::string path  = folder.file( "state.ini" );
			bool              saved = false;

			// a busy PC may let go of it too late, so one of ten is enough.
			for( int attempt = 0; attempt < 10 && !saved; ++attempt )
				saved = write_file( path, "old" ) && save_while_held( path, "new" );

			// held for good.
			std::ifstream held{ fs::u8path( path ) };
			const bool    replaced = write_file( path, "newer" );
			const bool    whole    = read_text( path ) == ( replaced ? "newer" : "new" );

			return saved && held && replaced == os::linux_build && whole && folder.count( "state.ini.tmp" ) == 0;
		}

		constexpr test_t tests[]{
		    { "store_closed", test_store_closed },
		    { "store_history", test_store_history },
		    { "store_history_window", test_store_history_window },
		    { "store_reset_segments", test_store_reset_segments },
		    { "store_long_run", test_store_long_run },
		    { "store_pb_history", test_store_pb_history },
		    { "store_flush_on_close", test_store_flush_on_close },
		    { "store_committed_before_close", test_store_committed_before_close },
		    { "store_migrations", test_store_migrations },
		    { "store_newer_schema", test_store_newer_schema },
		    { "store_corrupt", test_store_corrupt },
		    { "store_demos", test_store_demos },
		    { "store_board_cache", test_store_board_cache },
		    { "store_mod_values", test_store_mod_values },
		    { "store_bad_input", test_store_bad_input },
		    { "store_board_pbs", test_store_board_pbs },
		    { "store_board_import", test_store_board_import },
		    { "cm_maps", test_cm_maps },
		    { "json_writer", test_json_writer },
		    { "write_file_durable", test_write_file_durable },
		    { "write_file_held", test_write_file_held },
		};
	}

	test_table_t data_tests( ) noexcept {
		return make_table( tests );
	}
}
