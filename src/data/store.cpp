#include "store.h"

#include "clock.h"
#include "files.h"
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

	namespace {
		// the pool covers a burst of resets; more jobs are allocated only when
		// the worker is stuck behind a slow disk.
		constexpr std::size_t job_pool_size{ 32 };
		constexpr std::size_t queue_capacity{ 1024 };

		// another process holding the database (a second game instance) is
		// waited for, on the worker, this long before a write gives up.
		constexpr int busy_timeout_ms{ 5000 };

		// forward migrations: entry n takes a store from version n to n + 1.
		// a released migration never changes; a schema change appends one.
		constexpr const char* migrations[]{
		    // 1: the run history. attempts keep their splits; pbs points at the
		    // attempt that holds the PB splits; golds are best segments by name.
		    "create table sessions ( id integer primary key, started_at integer not null );"
		    "create table attempts ( id integer primary key, session_id integer references sessions( id ), map text not null, category text not null,"
		    " result integer not null, ticks integer not null, started_at integer not null, coop integer not null, practice integer not null, demo text not null );"
		    "create index attempts_by_chamber on attempts( map, category, id );"
		    "create index attempts_by_session on attempts( session_id );"
		    "create table attempt_splits ( attempt_id integer not null references attempts( id ) on delete cascade, position integer not null,"
		    " name text not null, ticks integer not null, primary key ( attempt_id, position ) ) without rowid;"
		    "create table pbs ( map text not null, category text not null, attempt_id integer not null references attempts( id ), ticks integer not null,"
		    " set_at integer not null, primary key ( map, category ) ) without rowid;"
		    "create table pb_history ( id integer primary key, map text not null, category text not null, ticks integer not null,"
		    " previous_ticks integer not null, set_at integer not null, session_id integer references sessions( id ) );"
		    "create table golds ( map text not null, category text not null, name text not null, position integer not null, ticks integer not null,"
		    " primary key ( map, category, name ) ) without rowid;",
		    // 2: the demo index, the leaderboard cache and each mod's values.
		    "create table demos ( file text primary key, map text not null, ticks integer not null, recorded_at integer not null, pb integer not null );"
		    "create index demos_by_map on demos( map, recorded_at );"
		    "create table board_cache ( key text primary key, body blob not null, fetched_at integer not null );"
		    "create table mod_values ( mod_id text not null, key text not null, value text not null, primary key ( mod_id, key ) ) without rowid;",
		};
		static_assert( sizeof( migrations ) / sizeof( migrations[ 0 ] ) == store_schema_version, "one migration per schema version" );

		std::mutex  g_recovery_mutex;
		std::string g_recovery;

		bool corrupt_code( int result ) noexcept {
			const int primary = result & 0xFF;
			return primary == SQLITE_CORRUPT || primary == SQLITE_NOTADB;
		}

		int exec( sqlite3* database, const char* sql ) noexcept {
			return sqlite3_exec( database, sql, nullptr, nullptr, nullptr );
		}

		// a fixed record field as a string; the field may fill its buffer
		// without a terminator.
		std::string field( const char* text, std::size_t size ) {
			const void* end = std::memchr( text, '\0', size );
			return { text, end ? static_cast< const char* >( end ) : text + size };
		}

		// a prepared statement that finalizes itself.
		class Statement {
		public:
			~Statement( ) {
				sqlite3_finalize( m_statement );
			}

			Statement( sqlite3* database, const char* sql ) {
				m_error = database ? sqlite3_prepare_v2( database, sql, -1, &m_statement, nullptr ) : SQLITE_MISUSE;
			}

			Statement( const Statement& )            = delete;
			Statement& operator=( const Statement& ) = delete;

			// the prepare error, or SQLITE_OK.
			int error( ) const noexcept {
				return m_error;
			}

			void bind( int index, std::int64_t value ) noexcept {
				sqlite3_bind_int64( m_statement, index, value );
			}

			void bind( int index, const std::string& text ) noexcept {
				sqlite3_bind_text( m_statement, index, text.data( ), static_cast< int >( text.size( ) ), SQLITE_TRANSIENT );
			}

			void bind_blob( int index, const std::string& data ) noexcept {
				sqlite3_bind_blob( m_statement, index, data.data( ), static_cast< int >( data.size( ) ), SQLITE_TRANSIENT );
			}

			void bind_null( int index ) noexcept {
				sqlite3_bind_null( m_statement, index );
			}

			// SQLITE_ROW, SQLITE_DONE or an error.
			int step( ) noexcept {
				return m_statement ? sqlite3_step( m_statement ) : m_error;
			}

			// run a statement without results and make it ready to bind again.
			int run( ) noexcept {
				const int result = step( );
				if( m_statement ) {
					sqlite3_reset( m_statement );
					sqlite3_clear_bindings( m_statement );
				}

				return result == SQLITE_DONE ? SQLITE_OK : result;
			}

			std::int64_t integer( int column ) const noexcept {
				return sqlite3_column_int64( m_statement, column );
			}

			bool null( int column ) const noexcept {
				return sqlite3_column_type( m_statement, column ) == SQLITE_NULL;
			}

			std::string text( int column ) const {
				const auto* text = reinterpret_cast< const char* >( sqlite3_column_text( m_statement, column ) );
				return text ? std::string{ text, static_cast< std::size_t >( sqlite3_column_bytes( m_statement, column ) ) } : std::string{ };
			}

			std::string blob( int column ) const {
				const auto* data = static_cast< const char* >( sqlite3_column_blob( m_statement, column ) );
				return data ? std::string{ data, static_cast< std::size_t >( sqlite3_column_bytes( m_statement, column ) ) } : std::string{ };
			}

		private:
			sqlite3_stmt* m_statement{ };
			int           m_error{ };
		};

		// call row( statement ) for every result; SQLITE_OK or the error.
		template < typename row_t >
		int each_row( Statement& statement, const row_t& row ) {
			if( statement.error( ) != SQLITE_OK )
				return statement.error( );

			for( ;; ) {
				const int result = statement.step( );
				if( result == SQLITE_DONE )
					return SQLITE_OK;
				if( result != SQLITE_ROW )
					return result;

				row( statement );
			}
		}

		int read_version( sqlite3* database, std::uint32_t& version ) {
			version = 0;
			Statement select{ database, "pragma user_version" };
			const int result = each_row( select, [ & ]( const Statement& row ) {
				version = static_cast< std::uint32_t >( row.integer( 0 ) );
			} );
			return result;
		}

		int migrate( sqlite3* database, std::uint32_t from, std::uint32_t to ) {
			for( std::uint32_t version = from; version < to; ++version ) {
				char set_version[ 64 ]{ };
				std::snprintf( set_version, sizeof( set_version ), "pragma user_version = %u", static_cast< unsigned >( version + 1 ) );

				int result = exec( database, "begin immediate" );
				if( result == SQLITE_OK )
					result = exec( database, migrations[ version ] );
				if( result == SQLITE_OK )
					result = exec( database, set_version );
				if( result == SQLITE_OK )
					result = exec( database, "commit" );
				if( result != SQLITE_OK ) {
					exec( database, "rollback" );
					return result;
				}
			}

			return SQLITE_OK;
		}

		enum class open_result_t : std::uint8_t {
			opened,
			corrupt,  // not a database, or damaged: moved aside and started fresh
			newer,    // written by a newer client: left alone, the store stays closed
			failed,   // anything else (no access, disk full): left alone
		};

		open_result_t classify( int result ) noexcept {
			return corrupt_code( result ) ? open_result_t::corrupt : open_result_t::failed;
		}

		// open the database at path in WAL mode and migrate it to version.
		open_result_t open_database( const std::string& path, std::uint32_t version, sqlite3*& database ) {
			database = nullptr;
			sqlite3* handle{ };
			int      result = sqlite3_open_v2( path.c_str( ), &handle, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr );
			if( result != SQLITE_OK ) {
				sqlite3_close_v2( handle );
				return classify( result );
			}

			sqlite3_busy_timeout( handle, busy_timeout_ms );

			// the version comes first: a newer client's file isn't touched,
			// not even its journal mode.
			std::uint32_t current{ };
			result = read_version( handle, current );
			if( result == SQLITE_OK && current > version ) {
				sqlite3_close_v2( handle );
				return open_result_t::newer;
			}

			// WAL keeps every committed transaction across a crash and never
			// blocks the reader connection; normal sync is durable against
			// the process dying, which is what a game crash is.
			if( result == SQLITE_OK )
				result = exec( handle, "pragma journal_mode = wal" );
			if( result == SQLITE_OK )
				result = exec( handle, "pragma synchronous = normal; pragma foreign_keys = on" );
			if( result == SQLITE_OK )
				result = migrate( handle, current, version );
			if( result != SQLITE_OK ) {
				sqlite3_close_v2( handle );
				return classify( result );
			}

			database = handle;
			return open_result_t::opened;
		}

		// move a corrupt database and its WAL aside, so the old history stays
		// on disk for recovery while a fresh store starts. the moved path, or
		// empty when it couldn't be moved.
		std::string move_database_aside( const std::string& path ) {
			namespace fs = std::filesystem;

			const std::string moved = move_aside( path );
			if( moved.empty( ) )
				return { };

			// the WAL may hold the newest transactions, so it goes with the
			// file; the shared-memory index is rebuilt from it.
			std::error_code error;
			const fs::path  wal = fs::u8path( path + "-wal" );
			if( fs::exists( wal, error ) )
				fs::rename( wal, fs::u8path( moved + "-wal" ), error );
			fs::remove( fs::u8path( path + "-shm" ), error );

			return moved;
		}

		void record_recovery( const std::string& moved_to ) {
			const std::lock_guard lock{ g_recovery_mutex };
			g_recovery = moved_to;
		}
	}

	bool migrate_store_database( const char* path, std::uint32_t version ) {
		if( !path || !path[ 0 ] || version > store_schema_version )
			return false;

		sqlite3*            database{ };
		const open_result_t result = open_database( path, version, database );
		sqlite3_close_v2( database );
		return result == open_result_t::opened;
	}

	std::uint32_t store_database_version( const char* path ) {
		if( !path || !path[ 0 ] )
			return 0;

		// read-write without create: a WAL database needs its index to be
		// read, and a missing file must stay missing.
		sqlite3* database{ };
		if( sqlite3_open_v2( path, &database, SQLITE_OPEN_READWRITE, nullptr ) != SQLITE_OK ) {
			sqlite3_close_v2( database );
			return 0;
		}

		std::uint32_t version{ };
		if( read_version( database, version ) != SQLITE_OK )
			version = 0;
		sqlite3_close_v2( database );
		return version;
	}

	bool last_store_recovery( std::string& moved_to ) {
		const std::lock_guard lock{ g_recovery_mutex };
		moved_to = g_recovery;
		return !moved_to.empty( );
	}

	struct Store::impl_t {
		enum class job_kind_t : std::uint8_t {
			session,
			attempt,
			demo,
			forget_demo,
			board,
			mod_value,
		};

		// one queued write. records are fixed size, so a pooled job is reused
		// without allocating; only the leaderboard and mod jobs use strings.
		struct job_t {
			job_kind_t                              m_kind;
			std::int64_t                            m_time;  // session start, or when a response was fetched
			attempt_t                               m_attempt;
			std::array< split_t, max_store_splits > m_splits;
			std::size_t                             m_split_count;
			demo_t                                  m_demo;   // forget_demo uses m_file only
			std::string                             m_owner;  // board key, or mod id
			std::string                             m_key;    // mod key
			std::string                             m_value;  // board body, or mod value
			bool                                    m_erase;  // mod value removed
		};

		// m_stats.m_pb_ticks is the local PB here; chamber( ) folds the
		// board's in and fills the two fields it came from.
		struct chamber_t {
			std::string                 m_map;
			std::string                 m_category;
			chamber_stats_t             m_stats;
			std::vector< std::int32_t > m_history;  // finished run-mode times, oldest first
			std::vector< split_t >      m_pb_splits;
			std::vector< split_t >      m_golds;  // best segments, in split order
			std::vector< pb_t >         m_pbs;    // this chamber's PBs, newest first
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
			m_done.wait( lock, [ & ] {
				return m_completed >= target || !m_running;
			} );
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
					m_wake.wait( lock, [ this ] {
						return m_stop || !m_pending.empty( );
					} );
					if( m_pending.empty( ) )
						break;

					m_batch.swap( m_pending );
				}

				write_batch( );

				{
					const std::lock_guard lock{ m_queue_mutex };
					m_completed += m_batch.size( );
					for( job_t* job : m_batch )
						m_free.push_back( job );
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

				const bool        corrupt  = result == open_result_t::corrupt || ( result == open_result_t::opened && corrupt_code( error ) );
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

			Statement chambers{ m_database, "select map, category, count( * ), sum( result = 0 ), max( started_at ) from attempts group by map, category" };

			int result = each_row( chambers, [ & ]( const Statement& row ) {
				chamber_t& chamber                = add_chamber( cache, row.text( 0 ), row.text( 1 ) );
				chamber.m_stats.m_attempts        = static_cast< std::uint32_t >( row.integer( 2 ) );
				chamber.m_stats.m_finished        = static_cast< std::uint32_t >( row.integer( 3 ) );
				chamber.m_stats.m_last_attempt_at = row.integer( 4 );
			} );

			if( result == SQLITE_OK ) {
				Statement pbs{ m_database, "select p.map, p.category, p.ticks, s.name, s.ticks from pbs p left join attempt_splits s on s.attempt_id = p.attempt_id "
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
				Statement history{ m_database, "select map, category, ticks from ( select map, category, ticks, id, row_number( ) over "
				                               "( partition by map, category order by id desc ) as recent from attempts where result = 0 and practice = 0 ) "
				                               "where recent <= ? order by map, category, id" };
				history.bind( 1, static_cast< std::int64_t >( max_store_history ) );
				result = each_row( history, [ & ]( const Statement& row ) {
					add_chamber( cache, row.text( 0 ), row.text( 1 ) ).m_history.push_back( static_cast< std::int32_t >( row.integer( 2 ) ) );
				} );
			}

			if( result == SQLITE_OK ) {
				Statement golds{ m_database, "select map, category, name, ticks from golds order by map, category, position" };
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

			// pb_history rows: map, category, ticks, previous_ticks, set_at.
			const auto read_pb = []( const Statement& row ) {
				pb_t pb{ };
				copy_text( pb.m_map, sizeof( pb.m_map ), row.text( 0 ) );
				copy_text( pb.m_category, sizeof( pb.m_category ), row.text( 1 ) );
				pb.m_ticks          = static_cast< std::int32_t >( row.integer( 2 ) );
				pb.m_previous_ticks = static_cast< std::int32_t >( row.integer( 3 ) );
				pb.m_set_at         = row.integer( 4 );
				return pb;
			};

			if( result == SQLITE_OK ) {
				Statement recent{ m_database, "select map, category, ticks, previous_ticks, set_at from pb_history order by id desc limit ?" };
				recent.bind( 1, static_cast< std::int64_t >( max_store_history ) );
				result = each_row( recent, [ & ]( const Statement& row ) {
					cache.m_recent_pbs.push_back( read_pb( row ) );
				} );
			}

			if( result == SQLITE_OK ) {
				Statement chamber_pbs{ m_database, "select map, category, ticks, previous_ticks, set_at from ( select *, row_number( ) over "
				                                   "( partition by map, category order by id desc ) as recent from pb_history ) "
				                                   "where recent <= ? order by map, category, id desc" };
				chamber_pbs.bind( 1, static_cast< std::int64_t >( max_store_history ) );
				result = each_row( chamber_pbs, [ & ]( const Statement& row ) {
					add_chamber( cache, row.text( 0 ), row.text( 1 ) ).m_pbs.push_back( read_pb( row ) );
				} );
			}

			if( result == SQLITE_OK ) {
				Statement demos{ m_database, "select file, map, ticks, recorded_at, pb from demos order by recorded_at desc, rowid desc" };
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

		int load_session( cache_t& cache ) {
			cache.m_in_session = true;
			m_session_ticks    = 0;

			Statement session{ m_database, "select started_at from sessions where id = ?" };
			session.bind( 1, m_session_id );
			int result = each_row( session, [ & ]( const Statement& row ) {
				cache.m_session.m_started_at = row.integer( 0 );
			} );

			if( result == SQLITE_OK ) {
				Statement attempts{ m_database, "select map, category, count( * ), min( case when result = 0 and practice = 0 then ticks end ), sum( ticks ) "
				                                "from attempts where session_id = ? group by map, category" };
				attempts.bind( 1, m_session_id );
				result = each_row( attempts, [ & ]( const Statement& row ) {
					chamber_t& chamber                   = add_chamber( cache, row.text( 0 ), row.text( 1 ) );
					chamber.m_stats.m_session_attempts   = static_cast< std::uint32_t >( row.integer( 2 ) );
					chamber.m_stats.m_session_best_ticks = row.null( 3 ) ? no_time : static_cast< std::int32_t >( row.integer( 3 ) );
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

			Statement insert{ m_database, "insert into attempts ( session_id, map, category, result, ticks, started_at, coop, practice, demo ) "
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
			Statement          split{ m_database, "insert into attempt_splits ( attempt_id, position, name, ticks ) values ( ?, ?, ?, ? )" };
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
			const bool         pb          = finished && timed && ( previous_pb == no_time || attempt.m_ticks < previous_pb );
			const std::int64_t set_at      = attempt.m_started_at + attempt.m_ticks / store_ticks_per_second;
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
				if( m_session_id && ( stats.m_session_best_ticks == no_time || attempt.m_ticks < stats.m_session_best_ticks ) )
					stats.m_session_best_ticks = attempt.m_ticks;
			}

			if( pb ) {
				stats.m_pb_ticks = attempt.m_ticks;
				entry.m_pb_splits.assign( job.m_splits.begin( ), job.m_splits.begin( ) + static_cast< std::ptrdiff_t >( job.m_split_count ) );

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

			if( golds_changed )
				entry.m_golds = std::move( golds );

			return true;
		}

		bool write_pb( const std::string& map, const std::string& category, std::int64_t attempt_id, std::int32_t ticks, std::int32_t previous, std::int64_t set_at ) {
			Statement pb{ m_database, "insert into pbs ( map, category, attempt_id, ticks, set_at ) values ( ?, ?, ?, ?, ? ) on conflict ( map, category ) "
			                          "do update set attempt_id = excluded.attempt_id, ticks = excluded.ticks, set_at = excluded.set_at" };
			pb.bind( 1, map );
			pb.bind( 2, category );
			pb.bind( 3, attempt_id );
			pb.bind( 4, static_cast< std::int64_t >( ticks ) );
			pb.bind( 5, set_at );
			if( pb.run( ) != SQLITE_OK )
				return false;

			Statement history{ m_database, "insert into pb_history ( map, category, ticks, previous_ticks, set_at, session_id ) values ( ?, ?, ?, ?, ?, ? )" };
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
		bool update_golds( const std::string& map, const std::string& category, const job_t& job, std::vector< split_t >& golds, bool& changed ) {
			Statement upsert{ m_database, "insert into golds ( map, category, name, position, ticks ) values ( ?, ?, ?, ?, ? ) "
			                              "on conflict ( map, category, name ) do update set ticks = excluded.ticks" };

			std::int32_t previous{ };
			for( std::size_t index = 0; index < job.m_split_count; ++index ) {
				const split_t&     split   = job.m_splits[ index ];
				const std::int32_t segment = split.m_ticks - previous;
				previous                   = split.m_ticks;
				if( segment < 0 || !split.m_name[ 0 ] )
					continue;

				const std::string name = field( split.m_name, sizeof( split.m_name ) );

				auto gold = std::find_if( golds.begin( ), golds.end( ), [ & ]( const split_t& existing ) {
					return name == existing.m_name;
				} );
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
			Statement         upsert{ m_database, "insert into demos ( file, map, ticks, recorded_at, pb ) values ( ?, ?, ?, ?, ? ) on conflict ( file ) "
			                                      "do update set map = excluded.map, ticks = excluded.ticks, recorded_at = excluded.recorded_at, pb = excluded.pb" };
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
			const auto position = std::find_if( m_cache.m_demos.begin( ), m_cache.m_demos.end( ), [ & ]( const demo_t& existing ) {
				return existing.m_recorded_at <= stored.m_recorded_at;
			} );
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
			m_cache.m_demos.erase( std::remove_if( m_cache.m_demos.begin( ), m_cache.m_demos.end( ), [ & ]( const demo_t& demo ) {
				                       return file == demo.m_file;
			                       } ),
			                       m_cache.m_demos.end( ) );
		}

		bool write_board( const job_t& job ) {
			Statement upsert{ m_database, "insert into board_cache ( key, body, fetched_at ) values ( ?, ?, ? ) "
			                              "on conflict ( key ) do update set body = excluded.body, fetched_at = excluded.fetched_at" };
			upsert.bind( 1, job.m_owner );
			upsert.bind_blob( 2, job.m_value );
			upsert.bind( 3, job.m_time );
			return upsert.run( ) == SQLITE_OK;
		}

		bool write_mod_value( const job_t& job ) {
			if( job.m_erase ) {
				Statement remove{ m_database, "delete from mod_values where mod_id = ? and key = ?" };
				remove.bind( 1, job.m_owner );
				remove.bind( 2, job.m_key );
				return remove.run( ) == SQLITE_OK;
			}

			Statement upsert{ m_database, "insert into mod_values ( mod_id, key, value ) values ( ?, ?, ? ) on conflict ( mod_id, key ) do update set value = excluded.value" };
			upsert.bind( 1, job.m_owner );
			upsert.bind( 2, job.m_key );
			upsert.bind( 3, job.m_value );
			return upsert.run( ) == SQLITE_OK;
		}
	};

	Store::~Store( ) {
		close( );
	}

	Store::Store( )
	    : m_impl{ std::make_unique< impl_t >( ) } {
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
			impl.m_worker = std::thread{ [ &impl ] {
				impl.run( );
			} };
		} catch( const std::system_error& ) {
			return false;
		}

		bool running{ };
		{
			std::unique_lock lock{ impl.m_queue_mutex };
			impl.m_done.wait( lock, [ &impl ] {
				return impl.m_started;
			} );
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
		m_impl->enqueue( impl_t::job_kind_t::session, [ & ]( impl_t::job_t& job ) {
			job.m_time = started_at;
		} );
	}

	void Store::record_attempt( const attempt_t& attempt, const split_t* splits, std::size_t split_count ) {
		// an attempt needs a chamber and a time; splits beyond the record's
		// capacity are dropped rather than the whole attempt.
		if( !attempt.m_map[ 0 ] || !attempt.m_category[ 0 ] || attempt.m_ticks < 0 || ( split_count && !splits ) )
			return;

		const std::size_t count = std::min( split_count, max_store_splits );
		m_impl->enqueue( impl_t::job_kind_t::attempt, [ & ]( impl_t::job_t& job ) {
			job.m_attempt = attempt;
			std::copy( splits, splits + count, job.m_splits.begin( ) );
			job.m_split_count = count;
		} );
	}

	void Store::record_demo( const demo_t& demo ) {
		if( !demo.m_file[ 0 ] )
			return;

		m_impl->enqueue( impl_t::job_kind_t::demo, [ & ]( impl_t::job_t& job ) {
			job.m_demo = demo;
		} );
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
		if( chamber )
			stats = chamber->m_stats;

		// the PB is the better of the local one and the board's.
		stats.m_local_pb_ticks = stats.m_pb_ticks;
		stats.m_board_pb_ticks = m_impl->board_pb( map, category );
		stats.m_pb_ticks       = impl_t::better_time( stats.m_local_pb_ticks, stats.m_board_pb_ticks );
		return chamber || stats.m_board_pb_ticks != no_time;
	}

	bool Store::session( session_stats_t& stats ) const {
		const std::lock_guard lock{ m_impl->m_cache_mutex };
		stats = m_impl->m_cache.m_in_session ? m_impl->m_cache.m_session : session_stats_t{ };
		return m_impl->m_cache.m_in_session;
	}

	std::size_t Store::history( const char* map, const char* category, std::int32_t* ticks, std::size_t capacity ) const {
		if( !map || !category || !ticks )
			return 0;

		const std::lock_guard    lock{ m_impl->m_cache_mutex };
		const impl_t::chamber_t* chamber = m_impl->find_chamber( map, category );
		if( !chamber )
			return 0;

		// the newest capacity times, still oldest first.
		const std::size_t count = std::min( capacity, chamber->m_history.size( ) );
		std::copy( chamber->m_history.end( ) - static_cast< std::ptrdiff_t >( count ), chamber->m_history.end( ), ticks );
		return count;
	}

	std::size_t Store::pb_splits( const char* map, const char* category, split_t* splits, std::size_t capacity ) const {
		if( !map || !category || !splits )
			return 0;

		const std::lock_guard    lock{ m_impl->m_cache_mutex };
		const impl_t::chamber_t* chamber = m_impl->find_chamber( map, category );
		if( !chamber )
			return 0;

		const std::size_t count = std::min( capacity, chamber->m_pb_splits.size( ) );
		std::copy_n( chamber->m_pb_splits.begin( ), count, splits );
		return count;
	}

	std::size_t Store::gold_splits( const char* map, const char* category, split_t* splits, std::size_t capacity ) const {
		if( !map || !category || !splits )
			return 0;

		const std::lock_guard    lock{ m_impl->m_cache_mutex };
		const impl_t::chamber_t* chamber = m_impl->find_chamber( map, category );
		if( !chamber )
			return 0;

		const std::size_t count = std::min( capacity, chamber->m_golds.size( ) );
		std::copy_n( chamber->m_golds.begin( ), count, splits );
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

			const std::string map   = field( pb.m_map, sizeof( pb.m_map ) );
			const auto        known = std::find_if( times.begin( ), times.end( ), [ & ]( const impl_t::board_time_t& time ) {
                return time.m_category == category && time.m_map == map;
            } );
			if( known == times.end( ) )
				times.push_back( { category, map, pb.m_ticks } );
			else
				known->m_ticks = std::min( known->m_ticks, pb.m_ticks );
		}
		std::sort( times.begin( ), times.end( ), []( const impl_t::board_time_t& left, const impl_t::board_time_t& right ) {
			return left.m_category != right.m_category ? left.m_category < right.m_category : left.m_map < right.m_map;
		} );

		// screens rebuild only when a time changed.
		{
			const std::lock_guard lock{ m_impl->m_cache_mutex };
			const bool            same = std::equal( times.begin( ), times.end( ), m_impl->m_board_pbs.begin( ), m_impl->m_board_pbs.end( ), []( const impl_t::board_time_t& left, const impl_t::board_time_t& right ) {
                return left.m_category == right.m_category && left.m_map == right.m_map && left.m_ticks == right.m_ticks;
            } );
			if( same )
				return;

			m_impl->m_board_pbs = std::move( times );
		}
		m_impl->m_revision.fetch_add( 1, std::memory_order_release );
	}

}
