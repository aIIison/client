#include "store.h"

#include "checkpoints.h"
#include "clock.h"
#include "store_database.h"
#include "store_schema.h"
#include "text.h"

#include <sqlite3.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <mutex>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

// threading model. the game thread never touches the disk:
// - a write copies its record into a pooled job and appends it to the pending
//   queue. the queue lock is held only for that copy, and in steady state an
//   enqueue doesn't allocate (records are fixed size, the pool and the queue
//   are preallocated).
// - each open store has one worker thread that owns the database connection.
//   it takes the whole pending queue at once and writes it in one transaction,
//   each job in its own savepoint, then bumps the revision.
// - reads copy out of an in-memory cache. only the worker changes the cache
//   (mod_set updates its own map directly), and it holds the cache lock only
//   while it updates memory, never while SQLite runs, so a read waits at most
//   for one in-memory update.
// - cached_response is for the network worker: it waits until the queue has
//   drained and reads through a second connection.
// - durability: WAL with synchronous=normal. a committed batch survives the
//   process dying; an abrupt exit loses only the jobs still queued, which the
//   worker picks up within milliseconds.

namespace p2sr {
	using namespace store_database;

	namespace {
		// every PB history row for load_cache's two history reads: the
		// player's own and the boards' as pb_history keeps them, and
		// another timer's import as source 2, after them on a tie.
		constexpr const char* pb_rows{
		    "select map, category, ticks, previous_ticks, set_at, source, id from pb_history union all "
		    "select map, category, ticks, previous_ticks, set_at, 2, -1 - position from split_import_rows where kind = "
		    "2" };

		// the pool covers a burst of resets; more jobs are allocated only when
		// the worker is stuck behind a slow disk.
		constexpr std::size_t job_pool_size{ 32 };
		constexpr std::size_t queue_capacity{ 1024 };
	}

	struct Store::impl_t {
		enum class job_kind_t : std::uint8_t {
			session,
			attempt,
			demo,
			forget_demo,
			board,
			mod_value,
			board_import,
			splits_import,
			splits_remove,
			attempts_import,
		};

		// what import_board hands the worker: large, so it is allocated per
		// import and freed once written, never kept in the job pool.
		struct import_t {
			std::vector< board_pb_t >   m_pbs;
			std::vector< pb_t >         m_history;
			std::vector< board_gold_t > m_golds;
		};

		// what import_splits hands the worker, allocated per import like import_t.
		struct splits_data_t {
			splits_import_t        m_import;
			std::vector< split_t > m_pb_splits;
			std::vector< split_t > m_golds;
			std::vector< pb_t >    m_history;
		};

		// what import_attempts hands the worker, allocated per import like import_t.
		struct attempts_data_t {
			std::string                       m_source;
			std::vector< imported_attempt_t > m_attempts;
			std::vector< split_t >            m_splits;
		};

		// one queued write. records are fixed size, so a pooled job is reused
		// without allocating; only the leaderboard and mod jobs use strings.
		struct job_t {
			job_kind_t                              m_kind;
			std::int64_t                            m_time;  // session start, or when a response was fetched
			attempt_t                               m_attempt;
			std::array< split_t, max_store_splits > m_splits;
			std::size_t                             m_split_count;
			split_t     m_finish;  // the segment to the finish, its name empty without one (record_attempt)
			demo_t      m_demo;    // forget_demo uses m_file only
			std::string m_owner;   // board key, mod id, the imported category, or the removed import's source
			std::string m_key;     // mod key, or the removed import's category (empty: every one)
			std::string m_value;   // board body, or mod value
			bool        m_erase;   // mod value removed
			std::unique_ptr< import_t >        m_import;           // board_import only
			std::unique_ptr< splits_data_t >   m_splits_import;    // splits_import only
			std::unique_ptr< attempts_data_t > m_attempts_import;  // attempts_import only
		};

		// m_stats.m_pb_ticks is the local PB here; chamber( ) folds the
		// board's in and fills the two fields it came from.
		struct chamber_t {
			std::string                  m_map;
			std::string                  m_category;
			chamber_stats_t              m_stats;
			std::vector< std::int32_t >  m_history;  // finished run-mode times, oldest first
			std::vector< split_t >       m_pb_splits;
			std::vector< split_t >       m_golds;   // best segments, in split order
			std::vector< pb_t >          m_pbs;     // this chamber's PBs, newest first
			std::vector< std::uint32_t > m_resets;  // reset attempts by splits reached; at most max_store_splits + 1
			std::int32_t                 m_board_pb_ticks{ no_time };  // the imported board PB

			// another timer's import, kept apart so the local rows
			// stay as they are: the fastest imported PB with its splits,
			// the golds (the fastest per name) and the attempt counts.
			std::int32_t           m_import_pb_ticks{ no_time };
			std::vector< split_t > m_import_pb_splits;
			std::string            m_import_source;  // whose PB m_import_pb_ticks is
			std::vector< split_t > m_import_golds;
			std::uint32_t          m_import_attempts{ };
			std::uint32_t          m_import_finished{ };
		};

		struct cache_t {
			std::vector< chamber_t > m_chambers;
			std::vector< pb_t >      m_recent_pbs;  // newest first
			std::vector< demo_t >    m_demos;       // newest first
			session_stats_t          m_session;
			bool                     m_in_session;
		};

		// the player's board time on one chamber, from set_board_pbs.
		struct board_time_t {
			std::string  m_category;
			std::string  m_map;
			std::int32_t m_ticks;
		};

		using mod_key_t = std::pair< std::string, std::string >;

		std::string                  m_path;
		std::thread                  m_worker;
		std::atomic_bool             m_opened{ };
		std::atomic< std::uint32_t > m_revision{ };

		// the queue, guarded by m_queue_mutex.
		std::mutex                              m_queue_mutex;
		std::condition_variable                 m_wake;  // the worker: work arrived or stop
		std::condition_variable                 m_done;  // waiters: started, a batch finished, or stopped
		std::vector< std::unique_ptr< job_t > > m_jobs;  // owns every job
		std::vector< job_t* >                   m_free;
		std::vector< job_t* >                   m_pending;
		std::vector< job_t* >                   m_batch;  // the worker's, swapped with m_pending
		std::uint64_t                           m_queued{ };
		std::uint64_t                           m_completed{ };
		bool                                    m_stop{ };
		bool                                    m_started{ };
		bool                                    m_running{ };

		// the cache: the worker writes it under the lock and may read it
		// without, since nobody else writes it; everyone else reads under it.
		std::mutex m_cache_mutex;
		cache_t    m_cache{ };

		// the player's board PBs, sorted by category and map. the game thread
		// sets them under the cache lock; they live outside m_cache, so a
		// reload from disk keeps them.
		std::vector< board_time_t > m_board_pbs;

		std::mutex                         m_mod_mutex;
		std::map< mod_key_t, std::string > m_mod_values;

		// the worker's own.
		sqlite3*     m_database{ };
		std::int64_t m_session_id{ };  // 0 without a session
		std::int64_t m_session_ticks{ };

		// the second connection, for cached_response.
		std::mutex m_reader_mutex;
		sqlite3*   m_reader{ };

		static chamber_stats_t empty_stats( ) noexcept {
			return { no_time, 0, 0, 0, 0, no_time, no_time, no_time };
		}

		// the faster of two times, either of which may be no_time.
		static std::int32_t better_time( std::int32_t left, std::int32_t right ) noexcept {
			if( left == no_time )
				return right;
			if( right == no_time )
				return left;

			return std::min( left, right );
		}

		// under the cache lock.
		std::int32_t board_pb( const char* map, const char* category ) const noexcept {
			for( const board_time_t& time : m_board_pbs )
				if( time.m_map == map && time.m_category == category )
					return time.m_ticks;
			return no_time;
		}

		static chamber_t* find_chamber( cache_t& cache, const char* map, const char* category ) noexcept {
			for( chamber_t& chamber : cache.m_chambers )
				if( chamber.m_map == map && chamber.m_category == category )
					return &chamber;
			return nullptr;
		}

		static chamber_t& add_chamber( cache_t& cache, const std::string& map, const std::string& category ) {
			// rows arrive grouped by chamber, so the last one is the usual hit.
			for( auto chamber = cache.m_chambers.rbegin( ); chamber != cache.m_chambers.rend( ); ++chamber )
				if( chamber->m_map == map && chamber->m_category == category )
					return *chamber;

			chamber_t& chamber = cache.m_chambers.emplace_back( );
			chamber.m_map      = map;
			chamber.m_category = category;
			chamber.m_stats    = empty_stats( );
			return chamber;
		}

		const chamber_t* find_chamber( const char* map, const char* category ) noexcept {
			return find_chamber( m_cache, map, category );
		}

		// queue a write; dropped when the store isn't open.
		template < typename fill_t >
		void enqueue( job_kind_t kind, const fill_t& fill ) {
			if( !m_opened.load( std::memory_order_acquire ) )
				return;

			{
				const std::lock_guard lock{ m_queue_mutex };
				if( !m_running || m_stop )
					return;

				job_t* job{ };
				if( m_free.empty( ) ) {
					m_jobs.push_back( std::make_unique< job_t >( ) );
					job = m_jobs.back( ).get( );
				} else {
					job = m_free.back( );
					m_free.pop_back( );
				}

				job->m_kind = kind;
				fill( *job );
				m_pending.push_back( job );
				++m_queued;
			}
			m_wake.notify_one( );
		}

		// block until every write queued before the call is on disk.
		void wait_for_writes( ) {
			std::unique_lock    lock{ m_queue_mutex };
			const std::uint64_t target = m_queued;
			m_done.wait( lock, [ & ] { return m_completed >= target || !m_running; } );
		}

		// worker: everything from here on runs on the worker thread.

		void run( ) {
			const bool ready = start_database( );
			{
				const std::lock_guard lock{ m_queue_mutex };
				m_started = true;
				m_running = ready;
			}
			m_done.notify_all( );
			if( !ready ) {
				close_database( );
				return;
			}

			for( ;; ) {
				{
					std::unique_lock lock{ m_queue_mutex };
					m_wake.wait( lock, [ this ] { return m_stop || !m_pending.empty( ); } );
					if( m_pending.empty( ) )
						break;

					m_batch.swap( m_pending );
				}

				write_batch( );

				{
					const std::lock_guard lock{ m_queue_mutex };
					m_completed += m_batch.size( );
					for( job_t* job : m_batch ) {
						job->m_import.reset( );
						job->m_splits_import.reset( );
						job->m_attempts_import.reset( );
						m_free.push_back( job );
					}
					m_batch.clear( );
				}
				m_done.notify_all( );
			}

			{
				const std::lock_guard lock{ m_queue_mutex };
				m_running = false;
			}
			m_done.notify_all( );
			close_database( );
		}

		bool start_database( ) {
			for( int attempt = 0; attempt < 2; ++attempt ) {
				const open_result_t result = open_database( m_path, store_schema_version, m_database );
				int                 error  = SQLITE_OK;
				if( result == open_result_t::opened ) {
					error = load_cache( );
					if( error == SQLITE_OK ) {
						prune_board_cache( );
						open_reader( );
						return true;
					}

					close_database( );
				}

				const bool corrupt = result == open_result_t::corrupt ||
				                     ( result == open_result_t::opened && corrupt_code( error ) );
				const std::string moved_to = corrupt && attempt == 0 ? move_database_aside( m_path ) : std::string{ };
				if( moved_to.empty( ) )
					return false;

				record_recovery( moved_to );
			}

			return false;
		}

		void open_reader( ) {
			sqlite3* reader{ };
			if( sqlite3_open_v2( m_path.c_str( ), &reader, SQLITE_OPEN_READWRITE, nullptr ) != SQLITE_OK ) {
				sqlite3_close_v2( reader );
				return;
			}

			sqlite3_busy_timeout( reader, busy_timeout_ms );
			const std::lock_guard lock{ m_reader_mutex };
			m_reader = reader;
		}

		void close_database( ) {
			{
				const std::lock_guard lock{ m_reader_mutex };
				sqlite3_close_v2( m_reader );
				m_reader = nullptr;
			}

			// the last connection to close checkpoints the WAL into the file.
			sqlite3_close_v2( m_database );
			m_database = nullptr;
		}

		void prune_board_cache( ) {
			Statement prune{ m_database, "delete from board_cache where fetched_at < ?" };
			prune.bind( 1, unix_time( ) - board_cache_max_age );
			prune.run( );
		}

		// rebuild the cache from disk: when the store opens, and if a commit
		// failed, so the cache never shows what the disk doesn't have.
		int load_cache( ) {
			cache_t cache{ };
			cache.m_session    = { };
			cache.m_in_session = false;

			Statement chambers{ m_database, "select map, category, count( * ), sum( result = 0 ), max( started_at ) "
			                                "from attempts group by map, category" };

			int result = each_row( chambers, [ & ]( const Statement& row ) {
				chamber_t& chamber                = add_chamber( cache, row.text( 0 ), row.text( 1 ) );
				chamber.m_stats.m_attempts        = static_cast< std::uint32_t >( row.integer( 2 ) );
				chamber.m_stats.m_finished        = static_cast< std::uint32_t >( row.integer( 3 ) );
				chamber.m_stats.m_last_attempt_at = row.integer( 4 );
			} );

			if( result == SQLITE_OK ) {
				Statement pbs{ m_database, "select p.map, p.category, p.ticks, s.name, s.ticks from pbs p left join "
				                           "attempt_splits s on s.attempt_id = p.attempt_id "
				                           "order by p.map, p.category, s.position" };
				result = each_row( pbs, [ & ]( const Statement& row ) {
					chamber_t& chamber         = add_chamber( cache, row.text( 0 ), row.text( 1 ) );
					chamber.m_stats.m_pb_ticks = static_cast< std::int32_t >( row.integer( 2 ) );
					if( row.null( 3 ) || chamber.m_pb_splits.size( ) >= max_store_splits )
						return;

					split_t split{ };
					copy_text( split.m_name, sizeof( split.m_name ), row.text( 3 ) );
					split.m_ticks = static_cast< std::int32_t >( row.integer( 4 ) );
					chamber.m_pb_splits.push_back( split );
				} );
			}

			if( result == SQLITE_OK ) {
				Statement history{ m_database, "select map, category, ticks from ( select map, category, ticks, id, "
				                               "started_at, row_number( ) over "
				                               "( partition by map, category order by started_at desc, id desc ) as "
				                               "recent from attempts where result = 0 and practice = 0 ) "
				                               "where recent <= ? order by map, category, started_at, id" };
				history.bind( 1, static_cast< std::int64_t >( max_store_history ) );
				result = each_row( history, [ & ]( const Statement& row ) {
					add_chamber( cache, row.text( 0 ), row.text( 1 ) )
					    .m_history.push_back( static_cast< std::int32_t >( row.integer( 2 ) ) );
				} );
			}

			if( result == SQLITE_OK ) {
				Statement resets{ m_database, "select map, category, reached, count( * ) from ( select a.map, "
				                              "a.category, ( select count( * ) from attempt_splits s "
				                              "where s.attempt_id = a.id ) as reached from attempts a where a.result = "
				                              "? ) group by map, category, reached" };
				resets.bind( 1, static_cast< std::int64_t >( attempt_result_t::reset ) );
				result = each_row( resets, [ & ]( const Statement& row ) {
					count_reset( add_chamber( cache, row.text( 0 ), row.text( 1 ) ),
					             static_cast< std::size_t >( row.integer( 2 ) ),
					             static_cast< std::uint32_t >( row.integer( 3 ) ) );
				} );
			}

			if( result == SQLITE_OK ) {
				Statement golds{ m_database,
				                 "select map, category, name, ticks from golds order by map, category, position" };
				result = each_row( golds, [ & ]( const Statement& row ) {
					chamber_t& chamber = add_chamber( cache, row.text( 0 ), row.text( 1 ) );
					if( chamber.m_golds.size( ) >= max_store_splits )
						return;

					split_t split{ };
					copy_text( split.m_name, sizeof( split.m_name ), row.text( 2 ) );
					split.m_ticks = static_cast< std::int32_t >( row.integer( 3 ) );
					chamber.m_golds.push_back( split );
				} );
			}

			// pb_history rows: map, category, ticks, previous_ticks, set_at,
			// source. newest first by when they were set: an import
			// adds older PBs after newer local ones. another timer's imported
			// history joins them as source 2.
			const auto read_pb = []( const Statement& row ) {
				pb_t pb{ };
				copy_text( pb.m_map, sizeof( pb.m_map ), row.text( 0 ) );
				copy_text( pb.m_category, sizeof( pb.m_category ), row.text( 1 ) );
				pb.m_ticks          = static_cast< std::int32_t >( row.integer( 2 ) );
				pb.m_previous_ticks = static_cast< std::int32_t >( row.integer( 3 ) );
				pb.m_set_at         = row.integer( 4 );
				pb.m_board          = row.integer( 5 ) == 1;
				return pb;
			};

			if( result == SQLITE_OK ) {
				const std::string sql =
				    std::string{ "select map, category, ticks, previous_ticks, set_at, source from ( " } + pb_rows +
				    " ) order by set_at desc, id desc limit ?";
				Statement recent{ m_database, sql.c_str( ) };
				recent.bind( 1, static_cast< std::int64_t >( max_store_history ) );
				result = each_row( recent,
				                   [ & ]( const Statement& row ) { cache.m_recent_pbs.push_back( read_pb( row ) ); } );
			}

			if( result == SQLITE_OK ) {
				const std::string sql =
				    std::string{ "select map, category, ticks, previous_ticks, set_at, source from ( select *, "
				                 "row_number( ) over "
				                 "( partition by map, category order by set_at desc, id desc ) as recent from ( " } +
				    pb_rows + " ) ) where recent <= ? order by map, category, set_at desc, id desc";
				Statement chamber_pbs{ m_database, sql.c_str( ) };
				chamber_pbs.bind( 1, static_cast< std::int64_t >( max_store_history ) );
				result = each_row( chamber_pbs, [ & ]( const Statement& row ) {
					add_chamber( cache, row.text( 0 ), row.text( 1 ) ).m_pbs.push_back( read_pb( row ) );
				} );
			}

			if( result == SQLITE_OK ) {
				Statement board_pbs{ m_database, "select map, category, ticks from board_pbs" };
				result = each_row( board_pbs, [ & ]( const Statement& row ) {
					add_chamber( cache, row.text( 0 ), row.text( 1 ) ).m_board_pb_ticks =
					    static_cast< std::int32_t >( row.integer( 2 ) );
				} );
			}

			if( result == SQLITE_OK )
				result = load_splits_imports( cache );

			if( result == SQLITE_OK ) {
				Statement demos{
				    m_database,
				    "select file, map, ticks, recorded_at, pb from demos order by recorded_at desc, rowid desc" };
				result = each_row( demos, [ & ]( const Statement& row ) {
					demo_t demo{ };
					copy_text( demo.m_file, sizeof( demo.m_file ), row.text( 0 ) );
					copy_text( demo.m_map, sizeof( demo.m_map ), row.text( 1 ) );
					demo.m_ticks       = static_cast< std::int32_t >( row.integer( 2 ) );
					demo.m_recorded_at = row.integer( 3 );
					demo.m_pb          = row.integer( 4 ) != 0;
					cache.m_demos.push_back( demo );
				} );
			}

			std::map< mod_key_t, std::string > mod_values;
			if( result == SQLITE_OK ) {
				Statement values{ m_database, "select mod_id, key, value from mod_values" };
				result = each_row( values, [ & ]( const Statement& row ) {
					mod_values[ { row.text( 0 ), row.text( 1 ) } ] = row.text( 2 );
				} );
			}

			// a reload in the middle of a session keeps the session's numbers.
			if( result == SQLITE_OK && m_session_id )
				result = load_session( cache );

			if( result != SQLITE_OK )
				return result;

			{
				const std::lock_guard lock{ m_cache_mutex };
				m_cache = std::move( cache );
			}
			{
				const std::lock_guard lock{ m_mod_mutex };
				m_mod_values = std::move( mod_values );
			}

			return SQLITE_OK;
		}

		// another timer's imports: each chamber's attempt counts add
		// up over the sources, its PB is the fastest one's with that one's
		// splits, and its golds the fastest per name.
		int load_splits_imports( cache_t& cache ) {
			Statement imports{ m_database, "select map, category, source, pb_ticks, attempts, finished from "
			                               "split_imports order by map, category, source" };
			int       result = each_row( imports, [ & ]( const Statement& row ) {
                chamber_t& chamber = add_chamber( cache, row.text( 0 ), row.text( 1 ) );
                chamber.m_import_attempts += static_cast< std::uint32_t >( row.integer( 4 ) );
                chamber.m_import_finished += static_cast< std::uint32_t >( row.integer( 5 ) );
                const auto ticks = static_cast< std::int32_t >( row.integer( 3 ) );
                if( ticks != no_time &&
                    ( chamber.m_import_pb_ticks == no_time || ticks < chamber.m_import_pb_ticks ) ) {
                    chamber.m_import_pb_ticks = ticks;
                    chamber.m_import_source   = row.text( 2 );
                }
            } );
			if( result != SQLITE_OK )
				return result;

			Statement rows{ m_database, "select map, category, source, kind, name, ticks from split_import_rows where "
			                            "kind < 2 order by map, category, source, kind, position" };
			return each_row( rows, [ & ]( const Statement& row ) {
				chamber_t& chamber = add_chamber( cache, row.text( 0 ), row.text( 1 ) );
				split_t    split{ };
				copy_text( split.m_name, sizeof( split.m_name ), row.text( 4 ) );
				split.m_ticks = static_cast< std::int32_t >( row.integer( 5 ) );
				if( row.integer( 3 ) == 0 ) {
					if( row.text( 2 ) == chamber.m_import_source &&
					    chamber.m_import_pb_splits.size( ) < max_store_splits )
						chamber.m_import_pb_splits.push_back( split );
					return;
				}

				const auto gold = std::find_if(
				    chamber.m_import_golds.begin( ), chamber.m_import_golds.end( ),
				    [ & ]( const split_t& existing ) { return std::strcmp( existing.m_name, split.m_name ) == 0; } );
				if( gold != chamber.m_import_golds.end( ) )
					gold->m_ticks = std::min( gold->m_ticks, split.m_ticks );
				else if( chamber.m_import_golds.size( ) < max_store_splits )
					chamber.m_import_golds.push_back( split );
			} );
		}

		int load_session( cache_t& cache ) {
			cache.m_in_session = true;
			m_session_ticks    = 0;

			Statement session{ m_database, "select started_at from sessions where id = ?" };
			session.bind( 1, m_session_id );
			int result = each_row( session,
			                       [ & ]( const Statement& row ) { cache.m_session.m_started_at = row.integer( 0 ); } );

			if( result == SQLITE_OK ) {
				Statement attempts{ m_database, "select map, category, count( * ), min( case when result = 0 and "
				                                "practice = 0 then ticks end ), sum( ticks ) "
				                                "from attempts where session_id = ? group by map, category" };
				attempts.bind( 1, m_session_id );
				result = each_row( attempts, [ & ]( const Statement& row ) {
					chamber_t& chamber                 = add_chamber( cache, row.text( 0 ), row.text( 1 ) );
					chamber.m_stats.m_session_attempts = static_cast< std::uint32_t >( row.integer( 2 ) );
					chamber.m_stats.m_session_best_ticks =
					    row.null( 3 ) ? no_time : static_cast< std::int32_t >( row.integer( 3 ) );
					cache.m_session.m_attempts += chamber.m_stats.m_session_attempts;
					m_session_ticks += row.integer( 4 );
				} );
			}

			if( result == SQLITE_OK ) {
				Statement pbs{ m_database, "select count( * ) from pb_history where session_id = ?" };
				pbs.bind( 1, m_session_id );
				result = each_row( pbs, [ & ]( const Statement& row ) {
					cache.m_session.m_pbs = static_cast< std::uint32_t >( row.integer( 0 ) );
				} );
			}

			cache.m_session.m_play_seconds = m_session_ticks / store_ticks_per_second;
			return result;
		}

		void write_batch( ) {
			const bool transaction = exec( m_database, "begin immediate" ) == SQLITE_OK;
			for( const job_t* job : m_batch ) {
				// a job that fails is rolled back alone; the others still land.
				exec( m_database, "savepoint job" );
				if( write( *job ) )
					exec( m_database, "release job" );
				else
					exec( m_database, "rollback to job; release job" );
			}

			if( transaction && exec( m_database, "commit" ) != SQLITE_OK ) {
				exec( m_database, "rollback" );
				load_cache( );
			}

			m_revision.fetch_add( 1, std::memory_order_release );
		}

		bool write( const job_t& job ) {
			switch( job.m_kind ) {
			case job_kind_t::session:
				return write_session( job );
			case job_kind_t::attempt:
				return write_attempt( job );
			case job_kind_t::demo:
				return write_demo( job );
			case job_kind_t::forget_demo:
				return write_forget_demo( job );
			case job_kind_t::board:
				return write_board( job );
			case job_kind_t::mod_value:
				return write_mod_value( job );
			case job_kind_t::board_import:
				return write_import( job );
			case job_kind_t::splits_import:
				return write_splits_import( job );
			case job_kind_t::splits_remove:
				return write_splits_remove( job );
			case job_kind_t::attempts_import:
				return write_attempts_import( job );
			default:
				return false;
			}
		}

		bool write_session( const job_t& job ) {
			Statement insert{ m_database, "insert into sessions ( started_at ) values ( ? )" };
			insert.bind( 1, job.m_time );
			if( insert.run( ) != SQLITE_OK )
				return false;

			m_session_id    = sqlite3_last_insert_rowid( m_database );
			m_session_ticks = 0;

			const std::lock_guard lock{ m_cache_mutex };
			m_cache.m_session    = { job.m_time, 0, 0, 0 };
			m_cache.m_in_session = true;
			for( chamber_t& chamber : m_cache.m_chambers ) {
				chamber.m_stats.m_session_attempts   = 0;
				chamber.m_stats.m_session_best_ticks = no_time;
			}

			return true;
		}

		bool write_attempt( const job_t& job ) {
			const attempt_t&  attempt  = job.m_attempt;
			const std::string map      = field( attempt.m_map, sizeof( attempt.m_map ) );
			const std::string category = field( attempt.m_category, sizeof( attempt.m_category ) );
			const bool        finished = attempt.m_result == attempt_result_t::finished;

			// practice mode allows anything (noclip, savestates), so its times
			// never become a PB, a gold, a session best or a history bar.
			const bool timed = !attempt.m_practice;

			Statement insert{
			    m_database,
			    "insert into attempts ( session_id, map, category, result, ticks, started_at, coop, practice, demo ) "
			    "values ( ?, ?, ?, ?, ?, ?, ?, ?, ? )" };
			if( m_session_id )
				insert.bind( 1, m_session_id );
			else
				insert.bind_null( 1 );
			insert.bind( 2, map );
			insert.bind( 3, category );
			insert.bind( 4, static_cast< std::int64_t >( attempt.m_result ) );
			insert.bind( 5, static_cast< std::int64_t >( attempt.m_ticks ) );
			insert.bind( 6, attempt.m_started_at );
			insert.bind( 7, static_cast< std::int64_t >( attempt.m_coop ) );
			insert.bind( 8, static_cast< std::int64_t >( attempt.m_practice ) );
			insert.bind( 9, field( attempt.m_demo, sizeof( attempt.m_demo ) ) );
			if( insert.run( ) != SQLITE_OK )
				return false;

			const std::int64_t attempt_id = sqlite3_last_insert_rowid( m_database );
			Statement          split{ m_database,
                             "insert into attempt_splits ( attempt_id, position, name, ticks ) values ( ?, ?, ?, ? )" };
			for( std::size_t index = 0; index < job.m_split_count; ++index ) {
				split.bind( 1, attempt_id );
				split.bind( 2, static_cast< std::int64_t >( index ) );
				split.bind( 3, field( job.m_splits[ index ].m_name, sizeof( job.m_splits[ index ].m_name ) ) );
				split.bind( 4, static_cast< std::int64_t >( job.m_splits[ index ].m_ticks ) );
				if( split.run( ) != SQLITE_OK )
					return false;
			}

			const chamber_t*   chamber     = find_chamber( map.c_str( ), category.c_str( ) );
			const std::int32_t previous_pb = chamber ? chamber->m_stats.m_pb_ticks : no_time;
			const bool         pb = finished && timed && ( previous_pb == no_time || attempt.m_ticks < previous_pb );
			const std::int64_t set_at = attempt.m_started_at + attempt.m_ticks / store_ticks_per_second;
			if( pb && !write_pb( map, category, attempt_id, attempt.m_ticks, previous_pb, set_at ) )
				return false;

			std::vector< split_t > golds;
			bool                   golds_changed{ };
			if( timed ) {
				if( chamber )
					golds = chamber->m_golds;
				if( !update_golds( map, category, job, golds, golds_changed ) )
					return false;
			}

			if( m_session_id )
				m_session_ticks += attempt.m_ticks;

			const std::lock_guard lock{ m_cache_mutex };
			chamber_t&            entry = add_chamber( m_cache, map, category );
			chamber_stats_t&      stats = entry.m_stats;
			++stats.m_attempts;
			if( finished )
				++stats.m_finished;
			stats.m_last_attempt_at = std::max( stats.m_last_attempt_at, attempt.m_started_at );

			if( m_session_id ) {
				++stats.m_session_attempts;
				++m_cache.m_session.m_attempts;
				m_cache.m_session.m_play_seconds = m_session_ticks / store_ticks_per_second;
			}

			if( finished && timed ) {
				entry.m_history.push_back( attempt.m_ticks );
				if( entry.m_history.size( ) > max_store_history )
					entry.m_history.erase( entry.m_history.begin( ) );
				if( m_session_id &&
				    ( stats.m_session_best_ticks == no_time || attempt.m_ticks < stats.m_session_best_ticks ) )
					stats.m_session_best_ticks = attempt.m_ticks;
			}

			if( pb ) {
				stats.m_pb_ticks = attempt.m_ticks;
				entry.m_pb_splits.assign( job.m_splits.begin( ),
				                          job.m_splits.begin( ) + static_cast< std::ptrdiff_t >( job.m_split_count ) );

				pb_t record{ };
				copy_text( record.m_map, sizeof( record.m_map ), map );
				copy_text( record.m_category, sizeof( record.m_category ), category );
				record.m_ticks          = attempt.m_ticks;
				record.m_previous_ticks = previous_pb;
				record.m_set_at         = set_at;
				for( std::vector< pb_t >* list : { &m_cache.m_recent_pbs, &entry.m_pbs } ) {
					list->insert( list->begin( ), record );
					if( list->size( ) > max_store_history )
						list->pop_back( );
				}
				if( m_session_id )
					++m_cache.m_session.m_pbs;
			}

			if( !finished )
				count_reset( entry, job.m_split_count, 1 );

			if( golds_changed )
				entry.m_golds = std::move( golds );

			return true;
		}

		// a reset attempt that reached max_store_splits or more counts in the last entry.
		static void count_reset( chamber_t& chamber, std::size_t reached, std::uint32_t count ) {
			const std::size_t segment = std::min( reached, max_store_splits );
			if( chamber.m_resets.size( ) <= segment )
				chamber.m_resets.resize( segment + 1 );
			chamber.m_resets[ segment ] += count;
		}

		bool write_pb( const std::string& map, const std::string& category, std::int64_t attempt_id, std::int32_t ticks,
		               std::int32_t previous, std::int64_t set_at ) {
			Statement pb{
			    m_database,
			    "insert into pbs ( map, category, attempt_id, ticks, set_at ) values ( ?, ?, ?, ?, ? ) on conflict ( "
			    "map, category ) "
			    "do update set attempt_id = excluded.attempt_id, ticks = excluded.ticks, set_at = excluded.set_at" };
			pb.bind( 1, map );
			pb.bind( 2, category );
			pb.bind( 3, attempt_id );
			pb.bind( 4, static_cast< std::int64_t >( ticks ) );
			pb.bind( 5, set_at );
			if( pb.run( ) != SQLITE_OK )
				return false;

			Statement history{ m_database, "insert into pb_history ( map, category, ticks, previous_ticks, set_at, "
			                               "session_id ) values ( ?, ?, ?, ?, ?, ? )" };
			history.bind( 1, map );
			history.bind( 2, category );
			history.bind( 3, static_cast< std::int64_t >( ticks ) );
			history.bind( 4, static_cast< std::int64_t >( previous ) );
			history.bind( 5, set_at );
			if( m_session_id )
				history.bind( 6, m_session_id );
			else
				history.bind_null( 6 );
			return history.run( ) == SQLITE_OK;
		}

		// golds are the best segment per split name, from any run-mode
		// attempt that reached the split, finished or not.
		bool update_golds( const std::string& map, const std::string& category, const job_t& job,
		                   std::vector< split_t >& golds, bool& changed ) {
			// a gold this run beat is the player's own from now on, also one
			// that came from the boards.
			Statement upsert{ m_database,
			                  "insert into golds ( map, category, name, position, ticks ) values ( ?, ?, ?, ?, ? ) "
			                  "on conflict ( map, category, name ) do update set ticks = excluded.ticks, source = 0" };

			std::array< split_t, max_run_segments > segments{ };
			const std::size_t count = run_segments( job.m_splits.data( ), job.m_split_count, job.m_finish,
			                                        segments.data( ), segments.size( ) );
			for( std::size_t index = 0; index < count; ++index ) {
				const std::int32_t segment = segments[ index ].m_ticks;
				const std::string  name    = field( segments[ index ].m_name, sizeof( segments[ index ].m_name ) );

				auto gold = std::find_if( golds.begin( ), golds.end( ),
				                          [ & ]( const split_t& existing ) { return name == existing.m_name; } );
				if( gold != golds.end( ) && gold->m_ticks <= segment )
					continue;
				if( gold == golds.end( ) ) {
					if( golds.size( ) >= max_store_splits )
						continue;

					split_t added{ };
					copy_text( added.m_name, sizeof( added.m_name ), name );
					golds.push_back( added );
					gold = golds.end( ) - 1;
				}

				gold->m_ticks = segment;
				upsert.bind( 1, map );
				upsert.bind( 2, category );
				upsert.bind( 3, name );
				upsert.bind( 4, static_cast< std::int64_t >( gold - golds.begin( ) ) );
				upsert.bind( 5, static_cast< std::int64_t >( segment ) );
				if( upsert.run( ) != SQLITE_OK )
					return false;

				changed = true;
			}

			return true;
		}

		bool write_demo( const job_t& job ) {
			const demo_t&     demo = job.m_demo;
			const std::string file = field( demo.m_file, sizeof( demo.m_file ) );
			Statement         upsert{
                m_database,
                "insert into demos ( file, map, ticks, recorded_at, pb ) values ( ?, ?, ?, ?, ? ) on conflict ( file ) "
			            "do update set map = excluded.map, ticks = excluded.ticks, recorded_at = excluded.recorded_at, pb = "
			            "excluded.pb" };
			upsert.bind( 1, file );
			upsert.bind( 2, field( demo.m_map, sizeof( demo.m_map ) ) );
			upsert.bind( 3, static_cast< std::int64_t >( demo.m_ticks ) );
			upsert.bind( 4, demo.m_recorded_at );
			upsert.bind( 5, static_cast< std::int64_t >( demo.m_pb ) );
			if( upsert.run( ) != SQLITE_OK )
				return false;

			const std::lock_guard lock{ m_cache_mutex };
			erase_demo( file );
			demo_t stored = demo;
			copy_text( stored.m_file, sizeof( stored.m_file ), file );
			copy_text( stored.m_map, sizeof( stored.m_map ), field( demo.m_map, sizeof( demo.m_map ) ) );

			// newest first; among equal times the latest recorded comes first.
			const auto position = std::find_if(
			    m_cache.m_demos.begin( ), m_cache.m_demos.end( ),
			    [ & ]( const demo_t& existing ) { return existing.m_recorded_at <= stored.m_recorded_at; } );
			m_cache.m_demos.insert( position, stored );
			return true;
		}

		bool write_forget_demo( const job_t& job ) {
			const std::string file = field( job.m_demo.m_file, sizeof( job.m_demo.m_file ) );
			Statement         remove{ m_database, "delete from demos where file = ?" };
			remove.bind( 1, file );
			if( remove.run( ) != SQLITE_OK )
				return false;

			const std::lock_guard lock{ m_cache_mutex };
			erase_demo( file );
			return true;
		}

		void erase_demo( const std::string& file ) {
			m_cache.m_demos.erase( std::remove_if( m_cache.m_demos.begin( ), m_cache.m_demos.end( ),
			                                       [ & ]( const demo_t& demo ) { return file == demo.m_file; } ),
			                       m_cache.m_demos.end( ) );
		}

		bool write_board( const job_t& job ) {
			Statement upsert{
			    m_database,
			    "insert into board_cache ( key, body, fetched_at ) values ( ?, ?, ? ) "
			    "on conflict ( key ) do update set body = excluded.body, fetched_at = excluded.fetched_at" };
			upsert.bind( 1, job.m_owner );
			upsert.bind_blob( 2, job.m_value );
			upsert.bind( 3, job.m_time );
			return upsert.run( ) == SQLITE_OK;
		}

		// the boards' PBs and PB history of a category are replaced as a
		// whole, so an import run again leaves one copy of each; local rows
		// stay. golds are one row per split name anyway: an imported one
		// takes the new import's time and keeps its place. the cache is
		// rebuilt from disk afterwards: an import is rare and touches every
		// chamber.
		bool write_import( const job_t& job ) {
			if( !job.m_import )
				return false;

			const std::string& category = job.m_owner;
			for( const char* sql : { "delete from board_pbs where category = ?",
			                         "delete from pb_history where category = ? and source = 1" } ) {
				Statement remove{ m_database, sql };
				remove.bind( 1, category );
				if( remove.run( ) != SQLITE_OK )
					return false;
			}

			Statement pb{ m_database, "insert into board_pbs ( map, category, ticks, set_at ) values ( ?, ?, ?, ? ) on "
			                          "conflict ( map, category ) "
			                          "do update set ticks = excluded.ticks, set_at = excluded.set_at where "
			                          "excluded.ticks < board_pbs.ticks" };
			for( const board_pb_t& board : job.m_import->m_pbs ) {
				pb.bind( 1, field( board.m_map, sizeof( board.m_map ) ) );
				pb.bind( 2, category );
				pb.bind( 3, static_cast< std::int64_t >( board.m_ticks ) );
				pb.bind( 4, board.m_set_at );
				if( pb.run( ) != SQLITE_OK )
					return false;
			}

			Statement history{ m_database, "insert into pb_history ( map, category, ticks, previous_ticks, set_at, "
			                               "session_id, source ) values ( ?, ?, ?, ?, ?, null, 1 )" };
			for( const pb_t& record : job.m_import->m_history ) {
				history.bind( 1, field( record.m_map, sizeof( record.m_map ) ) );
				history.bind( 2, category );
				history.bind( 3, static_cast< std::int64_t >( record.m_ticks ) );
				history.bind( 4, static_cast< std::int64_t >( record.m_previous_ticks ) );
				history.bind( 5, record.m_set_at );
				if( history.run( ) != SQLITE_OK )
					return false;
			}

			// a local gold as good or better stays the player's own; a new
			// name goes after the chamber's other golds.
			Statement gold{
			    m_database,
			    "insert into golds ( map, category, name, position, ticks, source ) values ( ?1, ?2, ?3, "
			    "coalesce( ( select max( position ) + 1 from golds where map = ?1 and category = ?2 ), 0 ), ?4, 1 ) "
			    "on conflict ( map, category, name ) do update set ticks = excluded.ticks, source = 1 where "
			    "golds.source = 1 or excluded.ticks < golds.ticks" };
			for( const board_gold_t& board : job.m_import->m_golds ) {
				gold.bind( 1, field( board.m_map, sizeof( board.m_map ) ) );
				gold.bind( 2, category );
				gold.bind( 3, field( board.m_segment.m_name, sizeof( board.m_segment.m_name ) ) );
				gold.bind( 4, static_cast< std::int64_t >( board.m_segment.m_ticks ) );
				if( gold.run( ) != SQLITE_OK )
					return false;
			}

			return load_cache( ) == SQLITE_OK;
		}

		// another timer's import replaces that source's earlier one for the
		// category as a whole; the player's own rows are never touched.
		// the cache is rebuilt from disk afterwards, as for import_board.
		bool write_splits_import( const job_t& job ) {
			if( !job.m_splits_import )
				return false;

			const splits_data_t& data     = *job.m_splits_import;
			const std::string    source   = field( data.m_import.m_source, sizeof( data.m_import.m_source ) );
			const std::string    map      = field( data.m_import.m_map, sizeof( data.m_import.m_map ) );
			const std::string    category = field( data.m_import.m_category, sizeof( data.m_import.m_category ) );
			if( !delete_splits_import( source, category ) )
				return false;

			Statement import{ m_database, "insert into split_imports ( source, map, category, pb_ticks, attempts, "
			                              "finished ) values ( ?, ?, ?, ?, ?, ? )" };
			import.bind( 1, source );
			import.bind( 2, map );
			import.bind( 3, category );
			import.bind( 4, static_cast< std::int64_t >( data.m_import.m_pb_ticks ) );
			import.bind( 5, static_cast< std::int64_t >( data.m_import.m_attempts ) );
			import.bind( 6, static_cast< std::int64_t >( data.m_import.m_finished ) );
			if( import.run( ) != SQLITE_OK )
				return false;

			Statement  row{ m_database, "insert into split_import_rows ( source, map, category, kind, position, name, "
			                            "ticks, previous_ticks, set_at ) values ( ?, ?, ?, ?, ?, ?, ?, ?, ? )" };
			const auto add = [ & ]( std::int64_t kind, std::size_t position, const std::string& name,
			                        std::int32_t ticks, std::int32_t previous, std::int64_t set_at ) {
				row.bind( 1, source );
				row.bind( 2, map );
				row.bind( 3, category );
				row.bind( 4, kind );
				row.bind( 5, static_cast< std::int64_t >( position ) );
				row.bind( 6, name );
				row.bind( 7, static_cast< std::int64_t >( ticks ) );
				row.bind( 8, static_cast< std::int64_t >( previous ) );
				row.bind( 9, set_at );
				return row.run( ) == SQLITE_OK;
			};
			for( std::size_t index = 0; index < data.m_pb_splits.size( ); ++index ) {
				const split_t& split = data.m_pb_splits[ index ];
				if( !add( 0, index, field( split.m_name, sizeof( split.m_name ) ), split.m_ticks, no_time, 0 ) )
					return false;
			}
			for( std::size_t index = 0; index < data.m_golds.size( ); ++index ) {
				const split_t& gold = data.m_golds[ index ];
				if( !add( 1, index, field( gold.m_name, sizeof( gold.m_name ) ), gold.m_ticks, no_time, 0 ) )
					return false;
			}
			for( std::size_t index = 0; index < data.m_history.size( ); ++index ) {
				const pb_t& pb = data.m_history[ index ];
				if( !add( 2, index, std::string{ }, pb.m_ticks, pb.m_previous_ticks, pb.m_set_at ) )
					return false;
			}

			return load_cache( ) == SQLITE_OK;
		}

		bool write_splits_remove( const job_t& job ) {
			return delete_splits_import( job.m_owner, job.m_key ) && load_cache( ) == SQLITE_OK;
		}

		// an empty category removes every one of the source's imports, with
		// its attempts (their splits go with them) and the sessions left empty.
		bool delete_splits_import( const std::string& source, const std::string& category ) {
			for( const char* sql : { "delete from split_imports where source = ?1 and ( ?2 = '' or category = ?2 )",
			                         "delete from split_import_rows where source = ?1 and ( ?2 = '' or category = ?2 )",
			                         "delete from attempts where source = ?1 and ( ?2 = '' or category = ?2 )",
			                         "delete from sessions where source = ?1 and not exists ( select 1 from attempts a "
			                         "where a.session_id = sessions.id )" } ) {
				Statement remove{ m_database, sql };
				remove.bind( 1, source );
				remove.bind( 2, category );
				if( remove.run( ) != SQLITE_OK )
					return false;
			}

			return true;
		}

		// another timer's attempts replace its earlier ones for each chamber
		// they name. the player's own attempts near each start are looked up
		// once per chamber, sorted, so a long history doesn't scan them per
		// attempt. the cache is rebuilt from disk afterwards.
		bool write_attempts_import( const job_t& job ) {
			if( !job.m_attempts_import )
				return false;

			const attempts_data_t& data = *job.m_attempts_import;
			using chamber_key_t         = std::pair< std::string, std::string >;
			std::map< chamber_key_t, std::vector< std::int64_t > > own;
			for( const imported_attempt_t& imported : data.m_attempts ) {
				const attempt_t& attempt = imported.m_attempt;
				own.emplace( chamber_key_t{ field( attempt.m_map, sizeof( attempt.m_map ) ),
				                            field( attempt.m_category, sizeof( attempt.m_category ) ) },
				             std::vector< std::int64_t >{ } );
			}

			Statement remove{ m_database, "delete from attempts where source = ? and map = ? and category = ?" };
			for( auto& [ chamber, times ] : own ) {
				remove.bind( 1, data.m_source );
				remove.bind( 2, chamber.first );
				remove.bind( 3, chamber.second );
				if( remove.run( ) != SQLITE_OK )
					return false;

				Statement starts{ m_database, "select started_at from attempts where source = '' and map = ? and "
				                              "category = ? order by started_at" };
				starts.bind( 1, chamber.first );
				starts.bind( 2, chamber.second );
				std::vector< std::int64_t >& list = times;
				if( each_row( starts, [ & ]( const Statement& row ) { list.push_back( row.integer( 0 ) ); } ) !=
				    SQLITE_OK )
					return false;
			}

			Statement orphans{ m_database, "delete from sessions where source = ? and not exists ( select 1 from "
			                               "attempts a where a.session_id = sessions.id )" };
			orphans.bind( 1, data.m_source );
			if( orphans.run( ) != SQLITE_OK )
				return false;

			Statement session{ m_database, "insert into sessions ( started_at, source ) values ( ?, ? )" };
			Statement insert{ m_database, "insert into attempts ( session_id, map, category, result, ticks, "
			                              "started_at, coop, practice, demo, source ) "
			                              "values ( ?, ?, ?, ?, ?, ?, ?, 0, '', ? )" };
			Statement split{ m_database,
			                 "insert into attempt_splits ( attempt_id, position, name, ticks ) values ( ?, ?, ?, ? )" };

			// the import's session numbers to the rows made for them, each
			// made with its first attempt kept (they come oldest first).
			std::map< std::uint32_t, std::int64_t > sessions;
			for( const imported_attempt_t& imported : data.m_attempts ) {
				const attempt_t&  attempt  = imported.m_attempt;
				const std::string map      = field( attempt.m_map, sizeof( attempt.m_map ) );
				const std::string category = field( attempt.m_category, sizeof( attempt.m_category ) );

				const std::vector< std::int64_t >& times = own[ { map, category } ];
				const auto                         near  = std::lower_bound( times.begin( ), times.end( ),
				                                                             attempt.m_started_at - import_overlap_seconds );
				if( near != times.end( ) && *near <= attempt.m_started_at + import_overlap_seconds )
					continue;

				auto known = sessions.find( imported.m_session );
				if( known == sessions.end( ) ) {
					session.bind( 1, attempt.m_started_at );
					session.bind( 2, data.m_source );
					if( session.run( ) != SQLITE_OK )
						return false;
					known = sessions.emplace( imported.m_session, sqlite3_last_insert_rowid( m_database ) ).first;
				}

				insert.bind( 1, known->second );
				insert.bind( 2, map );
				insert.bind( 3, category );
				insert.bind( 4, static_cast< std::int64_t >( attempt.m_result ) );
				insert.bind( 5, static_cast< std::int64_t >( attempt.m_ticks ) );
				insert.bind( 6, attempt.m_started_at );
				insert.bind( 7, static_cast< std::int64_t >( attempt.m_coop ) );
				insert.bind( 8, data.m_source );
				if( insert.run( ) != SQLITE_OK )
					return false;

				const std::int64_t attempt_id = sqlite3_last_insert_rowid( m_database );
				for( std::uint32_t index = 0; index < imported.m_split_count; ++index ) {
					const split_t& reached = data.m_splits[ imported.m_first_split + index ];
					split.bind( 1, attempt_id );
					split.bind( 2, static_cast< std::int64_t >( index ) );
					split.bind( 3, field( reached.m_name, sizeof( reached.m_name ) ) );
					split.bind( 4, static_cast< std::int64_t >( reached.m_ticks ) );
					if( split.run( ) != SQLITE_OK )
						return false;
				}
			}

			return load_cache( ) == SQLITE_OK;
		}

		bool write_mod_value( const job_t& job ) {
			if( job.m_erase ) {
				Statement remove{ m_database, "delete from mod_values where mod_id = ? and key = ?" };
				remove.bind( 1, job.m_owner );
				remove.bind( 2, job.m_key );
				return remove.run( ) == SQLITE_OK;
			}

			Statement upsert{ m_database, "insert into mod_values ( mod_id, key, value ) values ( ?, ?, ? ) on "
			                              "conflict ( mod_id, key ) do update set value = excluded.value" };
			upsert.bind( 1, job.m_owner );
			upsert.bind( 2, job.m_key );
			upsert.bind( 3, job.m_value );
			return upsert.run( ) == SQLITE_OK;
		}
	};

	Store::~Store( ) {
		close( );
	}

	Store::Store( ) : m_impl{ std::make_unique< impl_t >( ) } {
	}

	bool Store::open( const char* folder ) {
		close( );
		if( !folder || !folder[ 0 ] )
			return false;

		// the caller owns the user data folder and creates it; a folder that
		// isn't there is a wrong path, not a place to start a new history.
		std::error_code             error;
		const std::filesystem::path directory = std::filesystem::u8path( folder );
		if( !std::filesystem::is_directory( directory, error ) )
			return false;

		impl_t& impl = *m_impl;
		impl.m_path  = ( directory / store_file_name ).u8string( );
		if( impl.m_jobs.empty( ) ) {
			impl.m_jobs.reserve( job_pool_size );
			impl.m_free.reserve( queue_capacity );
			impl.m_pending.reserve( queue_capacity );
			impl.m_batch.reserve( queue_capacity );
			for( std::size_t index = 0; index < job_pool_size; ++index ) {
				impl.m_jobs.push_back( std::make_unique< impl_t::job_t >( ) );
				impl.m_free.push_back( impl.m_jobs.back( ).get( ) );
			}
		}

		{
			const std::lock_guard lock{ impl.m_queue_mutex };
			impl.m_stop      = false;
			impl.m_started   = false;
			impl.m_running   = false;
			impl.m_queued    = 0;
			impl.m_completed = 0;
		}
		impl.m_session_id    = 0;
		impl.m_session_ticks = 0;

		try {
			impl.m_worker = std::thread{ [ &impl ] { impl.run( ); } };
		} catch( const std::system_error& ) {
			return false;
		}

		bool running{ };
		{
			std::unique_lock lock{ impl.m_queue_mutex };
			impl.m_done.wait( lock, [ &impl ] { return impl.m_started; } );
			running = impl.m_running;
		}
		if( !running ) {
			impl.m_worker.join( );
			return false;
		}

		impl.m_opened.store( true, std::memory_order_release );
		impl.m_revision.fetch_add( 1, std::memory_order_release );
		return true;
	}

	void Store::close( ) {
		impl_t& impl = *m_impl;
		if( !impl.m_worker.joinable( ) )
			return;

		// new writes are dropped from here on; queued ones still land.
		impl.m_opened.store( false, std::memory_order_release );
		{
			const std::lock_guard lock{ impl.m_queue_mutex };
			impl.m_stop = true;
		}
		impl.m_wake.notify_all( );
		impl.m_worker.join( );

		{
			const std::lock_guard lock{ impl.m_cache_mutex };
			impl.m_cache = { };
			impl.m_board_pbs.clear( );
		}
		{
			const std::lock_guard lock{ impl.m_mod_mutex };
			impl.m_mod_values.clear( );
		}
		impl.m_revision.fetch_add( 1, std::memory_order_release );
	}

	bool Store::opened( ) const noexcept {
		return m_impl->m_opened.load( std::memory_order_acquire );
	}

	std::uint32_t Store::revision( ) const noexcept {
		return m_impl->m_revision.load( std::memory_order_acquire );
	}

	void Store::begin_session( std::int64_t started_at ) {
		m_impl->enqueue( impl_t::job_kind_t::session, [ & ]( impl_t::job_t& job ) { job.m_time = started_at; } );
	}

	void Store::record_attempt( const attempt_t& attempt, const split_t* splits, std::size_t split_count ) {
		// an attempt needs a chamber and a time; splits beyond the record's
		// capacity are dropped rather than the whole attempt.
		if( !attempt.m_map[ 0 ] || !attempt.m_category[ 0 ] || attempt.m_ticks < 0 || ( split_count && !splits ) )
			return;

		// a finished attempt's last split without a time of its own is the
		// finish: no split, but the segment up to it has a gold.
		split_t finish{ };
		if( split_count > 1 && splits[ split_count - 1 ].m_ticks == no_time &&
		    attempt.m_result == attempt_result_t::finished ) {
			finish         = splits[ --split_count ];
			finish.m_ticks = attempt.m_ticks;
		}

		const std::size_t count = std::min( split_count, max_store_splits );
		m_impl->enqueue( impl_t::job_kind_t::attempt, [ & ]( impl_t::job_t& job ) {
			job.m_finish  = count == split_count ? finish : split_t{ };
			job.m_attempt = attempt;
			std::copy( splits, splits + count, job.m_splits.begin( ) );
			job.m_split_count = count;
		} );
	}

	void Store::record_demo( const demo_t& demo ) {
		if( !demo.m_file[ 0 ] )
			return;

		m_impl->enqueue( impl_t::job_kind_t::demo, [ & ]( impl_t::job_t& job ) { job.m_demo = demo; } );
	}

	void Store::forget_demo( const char* file ) {
		if( !file || !file[ 0 ] )
			return;

		m_impl->enqueue( impl_t::job_kind_t::forget_demo, [ & ]( impl_t::job_t& job ) {
			job.m_demo = { };
			copy_text( job.m_demo.m_file, sizeof( job.m_demo.m_file ), file );
		} );
	}

	bool Store::chamber( const char* map, const char* category, chamber_stats_t& stats ) const {
		stats = impl_t::empty_stats( );
		if( !map || !category )
			return false;

		const std::lock_guard    lock{ m_impl->m_cache_mutex };
		const impl_t::chamber_t* chamber = m_impl->find_chamber( map, category );
		if( chamber ) {
			stats = chamber->m_stats;
			stats.m_attempts += chamber->m_import_attempts;
			stats.m_finished += chamber->m_import_finished;
		}

		// the PB is the best of the local one, the board's (the boards'
		// answer of this start or the imported one) and another timer's
		// imported one.
		stats.m_local_pb_ticks = stats.m_pb_ticks;
		stats.m_board_pb_ticks = impl_t::better_time( m_impl->board_pb( map, category ),
		                                              chamber ? chamber->m_board_pb_ticks : no_time );
		stats.m_pb_ticks = impl_t::better_time( impl_t::better_time( stats.m_local_pb_ticks, stats.m_board_pb_ticks ),
		                                        chamber ? chamber->m_import_pb_ticks : no_time );
		return chamber || stats.m_board_pb_ticks != no_time;
	}

	bool Store::session( session_stats_t& stats ) const {
		const std::lock_guard lock{ m_impl->m_cache_mutex };
		stats = m_impl->m_cache.m_in_session ? m_impl->m_cache.m_session : session_stats_t{ };
		return m_impl->m_cache.m_in_session;
	}

	std::size_t Store::history( const char* map, const char* category, std::int32_t* ticks,
	                            std::size_t capacity ) const {
		if( !map || !category || !ticks )
			return 0;

		const std::lock_guard    lock{ m_impl->m_cache_mutex };
		const impl_t::chamber_t* chamber = m_impl->find_chamber( map, category );
		if( !chamber )
			return 0;

		// the newest capacity times, still oldest first.
		const std::size_t count = std::min( capacity, chamber->m_history.size( ) );
		std::copy( chamber->m_history.end( ) - static_cast< std::ptrdiff_t >( count ), chamber->m_history.end( ),
		           ticks );
		return count;
	}

	std::size_t Store::reset_segments( const char* map, const char* category, std::uint32_t* counts,
	                                   std::size_t capacity ) const {
		if( !map || !category || !counts || !capacity )
			return 0;

		const std::lock_guard    lock{ m_impl->m_cache_mutex };
		const impl_t::chamber_t* chamber = m_impl->find_chamber( map, category );
		if( !chamber )
			return 0;

		// segments past capacity fold into the last one.
		const std::vector< std::uint32_t >& resets = chamber->m_resets;
		const std::size_t                   count  = std::min( capacity, resets.size( ) );
		std::fill( counts, counts + count, 0u );
		for( std::size_t segment = 0; segment < resets.size( ); ++segment )
			counts[ std::min( segment, count - 1 ) ] += resets[ segment ];
		return count;
	}

	std::size_t Store::pb_splits( const char* map, const char* category, split_t* splits, std::size_t capacity ) const {
		if( !map || !category || !splits )
			return 0;

		const std::lock_guard    lock{ m_impl->m_cache_mutex };
		const impl_t::chamber_t* chamber = m_impl->find_chamber( map, category );
		if( !chamber )
			return 0;

		// an imported PB's splits while it is faster than the local one.
		const std::int32_t local    = chamber->m_stats.m_pb_ticks;
		const bool         imported = chamber->m_import_pb_ticks != no_time &&
		                      ( local == no_time || chamber->m_import_pb_ticks < local );
		const std::vector< split_t >& pb    = imported ? chamber->m_import_pb_splits : chamber->m_pb_splits;
		const std::size_t             count = std::min( capacity, pb.size( ) );
		std::copy_n( pb.begin( ), count, splits );
		return count;
	}

	std::size_t Store::gold_splits( const char* map, const char* category, split_t* splits,
	                                std::size_t capacity ) const {
		if( !map || !category || !splits )
			return 0;

		const std::lock_guard    lock{ m_impl->m_cache_mutex };
		const impl_t::chamber_t* chamber = m_impl->find_chamber( map, category );
		if( !chamber )
			return 0;

		// the local golds in their order, each the faster of it and an
		// imported one of its name; imported names after them.
		std::size_t count = std::min( capacity, chamber->m_golds.size( ) );
		std::copy_n( chamber->m_golds.begin( ), count, splits );
		const std::size_t local = count;
		for( const split_t& gold : chamber->m_import_golds ) {
			split_t* const end   = splits + local;
			split_t* const found = std::find_if(
			    splits, end, [ & ]( const split_t& split ) { return std::strcmp( split.m_name, gold.m_name ) == 0; } );
			if( found != end )
				found->m_ticks = std::min( found->m_ticks, gold.m_ticks );
			else if( count < capacity )
				splits[ count++ ] = gold;
		}

		return count;
	}

	std::size_t Store::pb_history( const char* map, const char* category, pb_t* pbs, std::size_t capacity ) const {
		if( !map || !category || !pbs )
			return 0;

		const std::lock_guard    lock{ m_impl->m_cache_mutex };
		const impl_t::chamber_t* chamber = m_impl->find_chamber( map, category );
		if( !chamber )
			return 0;

		const std::size_t count = std::min( capacity, chamber->m_pbs.size( ) );
		std::copy_n( chamber->m_pbs.begin( ), count, pbs );
		return count;
	}

	std::size_t Store::recent_pbs( pb_t* pbs, std::size_t capacity ) const {
		if( !pbs )
			return 0;

		const std::lock_guard lock{ m_impl->m_cache_mutex };
		const std::size_t     count = std::min( capacity, m_impl->m_cache.m_recent_pbs.size( ) );
		std::copy_n( m_impl->m_cache.m_recent_pbs.begin( ), count, pbs );
		return count;
	}

	std::size_t Store::demos( const char* map, demo_t* demos, std::size_t capacity ) const {
		if( !demos )
			return 0;

		const std::lock_guard lock{ m_impl->m_cache_mutex };
		std::size_t           count{ };
		for( const demo_t& demo : m_impl->m_cache.m_demos ) {
			if( count == capacity )
				break;
			if( !map || std::strcmp( demo.m_map, map ) == 0 )
				demos[ count++ ] = demo;
		}

		return count;
	}

	void Store::cache_response( const char* key, const char* body, std::size_t size, std::int64_t fetched_at ) {
		if( !key || !key[ 0 ] || ( size && !body ) )
			return;

		m_impl->enqueue( impl_t::job_kind_t::board, [ & ]( impl_t::job_t& job ) {
			job.m_owner = key;
			job.m_value.assign( body ? body : "", size );
			job.m_time = fetched_at;
		} );
	}

	bool Store::cached_response( const char* key, std::string& body, std::int64_t& fetched_at ) const {
		body.clear( );
		fetched_at = 0;
		if( !key || !key[ 0 ] || !opened( ) )
			return false;

		// a response cached just before must be found.
		m_impl->wait_for_writes( );

		const std::lock_guard lock{ m_impl->m_reader_mutex };
		if( !m_impl->m_reader )
			return false;

		Statement select{ m_impl->m_reader, "select body, fetched_at from board_cache where key = ?" };
		select.bind( 1, std::string{ key } );
		if( select.step( ) != SQLITE_ROW )
			return false;

		body       = select.blob( 0 );
		fetched_at = select.integer( 1 );
		return true;
	}

	void Store::mod_set( const char* mod_id, const char* key, const char* value ) {
		if( !mod_id || !mod_id[ 0 ] || !key || !key[ 0 ] || !opened( ) )
			return;

		// the mod's own map changes right away, so its next mod_get sees the
		// value; the disk catches up on the worker.
		{
			const impl_t::mod_key_t name{ mod_id, key };
			const std::lock_guard   lock{ m_impl->m_mod_mutex };
			if( value )
				m_impl->m_mod_values[ name ] = value;
			else
				m_impl->m_mod_values.erase( name );
		}

		m_impl->enqueue( impl_t::job_kind_t::mod_value, [ & ]( impl_t::job_t& job ) {
			job.m_owner = mod_id;
			job.m_key   = key;
			job.m_value = value ? value : "";
			job.m_erase = !value;
		} );
		m_impl->m_revision.fetch_add( 1, std::memory_order_release );
	}

	bool Store::mod_get( const char* mod_id, const char* key, std::string& value ) const {
		value.clear( );
		if( !mod_id || !key )
			return false;

		const impl_t::mod_key_t name{ mod_id, key };
		const std::lock_guard   lock{ m_impl->m_mod_mutex };
		const auto              found = m_impl->m_mod_values.find( name );
		if( found == m_impl->m_mod_values.end( ) )
			return false;

		value = found->second;
		return true;
	}

	void Store::set_board_pbs( const char* category, const board_pb_t* pbs, std::size_t count ) {
		if( !category || !category[ 0 ] || ( count && !pbs ) || !opened( ) )
			return;

		// the other categories' times stay; this one's are replaced, each
		// map once at its best time.
		std::vector< impl_t::board_time_t > times;
		{
			const std::lock_guard lock{ m_impl->m_cache_mutex };
			for( const impl_t::board_time_t& time : m_impl->m_board_pbs )
				if( time.m_category != category )
					times.push_back( time );
		}
		for( std::size_t index = 0; index < count; ++index ) {
			const board_pb_t& pb = pbs[ index ];
			if( !pb.m_map[ 0 ] || pb.m_ticks < 0 )
				continue;

			const std::string map = field( pb.m_map, sizeof( pb.m_map ) );
			const auto known = std::find_if( times.begin( ), times.end( ), [ & ]( const impl_t::board_time_t& time ) {
				return time.m_category == category && time.m_map == map;
			} );
			if( known == times.end( ) )
				times.push_back( { category, map, pb.m_ticks } );
			else
				known->m_ticks = std::min( known->m_ticks, pb.m_ticks );
		}
		std::sort( times.begin( ), times.end( ),
		           []( const impl_t::board_time_t& left, const impl_t::board_time_t& right ) {
			           return left.m_category != right.m_category ? left.m_category < right.m_category
			                                                      : left.m_map < right.m_map;
		           } );

		// screens rebuild only when a time changed.
		{
			const std::lock_guard lock{ m_impl->m_cache_mutex };
			const bool            same = std::equal( times.begin( ), times.end( ), m_impl->m_board_pbs.begin( ),
			                                         m_impl->m_board_pbs.end( ),
			                                         []( const impl_t::board_time_t& left, const impl_t::board_time_t& right ) {
                                              return left.m_category == right.m_category && left.m_map == right.m_map &&
                                                     left.m_ticks == right.m_ticks;
                                          } );
			if( same )
				return;

			m_impl->m_board_pbs = std::move( times );
		}
		m_impl->m_revision.fetch_add( 1, std::memory_order_release );
	}

	void Store::import_board( const char* category, const board_pb_t* pbs, std::size_t pb_count, const pb_t* history,
	                          std::size_t history_count, const board_gold_t* golds, std::size_t gold_count ) {
		if( !category || !category[ 0 ] || ( pb_count && !pbs ) || ( history_count && !history ) ||
		    ( gold_count && !golds ) || !opened( ) )
			return;

		// rows without a chamber, a time or a name are left out.
		auto data = std::make_unique< impl_t::import_t >( );
		for( std::size_t index = 0; index < pb_count; ++index ) {
			if( pbs[ index ].m_map[ 0 ] && pbs[ index ].m_ticks >= 0 )
				data->m_pbs.push_back( pbs[ index ] );
		}
		for( std::size_t index = 0; index < history_count; ++index ) {
			if( history[ index ].m_map[ 0 ] && history[ index ].m_ticks >= 0 )
				data->m_history.push_back( history[ index ] );
		}
		for( std::size_t index = 0; index < gold_count; ++index ) {
			if( golds[ index ].m_map[ 0 ] && golds[ index ].m_segment.m_name[ 0 ] &&
			    golds[ index ].m_segment.m_ticks >= 0 )
				data->m_golds.push_back( golds[ index ] );
		}

		m_impl->enqueue( impl_t::job_kind_t::board_import, [ & ]( impl_t::job_t& job ) {
			job.m_owner  = category;
			job.m_import = std::move( data );
		} );
	}

	void Store::import_splits( const splits_import_t& import, const split_t* pb_splits, std::size_t pb_count,
	                           const split_t* golds, std::size_t gold_count, const pb_t* history,
	                           std::size_t history_count ) {
		if( !import.m_source[ 0 ] || !import.m_map[ 0 ] || !import.m_category[ 0 ] || ( pb_count && !pb_splits ) ||
		    ( gold_count && !golds ) || ( history_count && !history ) || !opened( ) )
			return;

		// rows without a name or a time are left out, and splits past what a chamber keeps.
		auto data      = std::make_unique< impl_t::splits_data_t >( );
		data->m_import = import;
		for( std::size_t index = 0; index < pb_count && data->m_pb_splits.size( ) < max_store_splits; ++index ) {
			if( pb_splits[ index ].m_name[ 0 ] && pb_splits[ index ].m_ticks >= 0 )
				data->m_pb_splits.push_back( pb_splits[ index ] );
		}
		for( std::size_t index = 0; index < gold_count && data->m_golds.size( ) < max_store_splits; ++index ) {
			if( golds[ index ].m_name[ 0 ] && golds[ index ].m_ticks >= 0 )
				data->m_golds.push_back( golds[ index ] );
		}
		for( std::size_t index = 0; index < history_count && data->m_history.size( ) < max_store_history; ++index ) {
			if( history[ index ].m_ticks >= 0 )
				data->m_history.push_back( history[ index ] );
		}

		m_impl->enqueue( impl_t::job_kind_t::splits_import,
		                 [ & ]( impl_t::job_t& job ) { job.m_splits_import = std::move( data ); } );
	}

	void Store::import_attempts( const char* source, const imported_attempt_t* attempts, std::size_t attempt_count,
	                             const split_t* splits, std::size_t split_count ) {
		if( !source || !source[ 0 ] || ( attempt_count && !attempts ) || ( split_count && !splits ) || !opened( ) )
			return;

		// attempts without a chamber or a time, or whose splits aren't all
		// there, are left out, and splits past what an attempt keeps.
		auto data      = std::make_unique< impl_t::attempts_data_t >( );
		data->m_source = source;
		data->m_attempts.reserve( attempt_count );
		data->m_splits.reserve( split_count );
		for( std::size_t index = 0; index < attempt_count; ++index ) {
			imported_attempt_t attempt = attempts[ index ];
			if( !attempt.m_attempt.m_map[ 0 ] || !attempt.m_attempt.m_category[ 0 ] || attempt.m_attempt.m_ticks < 0 ||
			    static_cast< std::size_t >( attempt.m_first_split ) + attempt.m_split_count > split_count )
				continue;

			const std::uint32_t first = attempt.m_first_split;
			attempt.m_first_split     = static_cast< std::uint32_t >( data->m_splits.size( ) );
			attempt.m_split_count     = std::min< std::uint32_t >( attempt.m_split_count,
			                                                       static_cast< std::uint32_t >( max_store_splits ) );
			data->m_splits.insert( data->m_splits.end( ), splits + first, splits + first + attempt.m_split_count );
			data->m_attempts.push_back( attempt );
		}

		m_impl->enqueue( impl_t::job_kind_t::attempts_import,
		                 [ & ]( impl_t::job_t& job ) { job.m_attempts_import = std::move( data ); } );
	}

	void Store::remove_splits_import( const char* source, const char* category ) {
		if( !source || !source[ 0 ] )
			return;

		m_impl->enqueue( impl_t::job_kind_t::splits_remove, [ & ]( impl_t::job_t& job ) {
			job.m_owner = source;
			job.m_key   = category ? category : "";
		} );
	}

}
