#pragma once

#include "store.h"
#include "store_database.h"

#include <sqlite3.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// the store behind Store (store.h): what store.cpp, store_worker.cpp, store_runs.cpp, store_imports.cpp and
// store_cache.cpp share.
// the game thread never touches the disk: it queues writes for one worker thread and reads from memory.

// reads copy out of an in-memory cache. only the worker changes it (mod_set updates its own map directly), and never
// holds its lock while SQLite runs. cached_response is the exception: it is for the network worker, waits until the
// queue has drained and reads through a second connection.

namespace p2sr {
	struct Store::impl_t {
		enum class job_kind_t : std::uint8_t {
			session,
			attempt,
			demo,
			forget_demo,
			forget_run,
			board,
			mod_value,
			board_import,
			splits_import,
			splits_remove,
			attempts_import,
		};

		// what import_board hands the worker: large, so it is allocated per import and freed once written,
		// never kept in the job pool.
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

		// one queued write. records are fixed size and a pooled job keeps the room of its splits, so it is reused
		// without allocating; only the leaderboard, mod and import jobs use strings.
		struct job_t {
			job_kind_t   m_kind;
			std::int64_t m_time;  // session start, or when a response was fetched
			run_t        m_run;   // forget_run only: as it was listed

			// an attempt with its splits.
			attempt_t              m_attempt;
			std::vector< split_t > m_splits;
			split_t                m_finish;  // the segment to the finish, its name empty without one (record_attempt)

			demo_t m_demo;  // forget_demo uses m_file only

			// a board response, a mod's value, or the names of an import.
			std::string m_owner;  // board key, mod id, the imported category, or the removed import's source
			std::string m_key;    // mod key, or the removed import's category (empty: every one)
			std::string m_value;  // board body, or mod value
			bool        m_erase;  // mod value removed

			// an import's rows.
			std::unique_ptr< import_t >        m_import;           // board_import only
			std::unique_ptr< splits_data_t >   m_splits_import;    // splits_import only
			std::unique_ptr< attempts_data_t > m_attempts_import;  // attempts_import only

			// what store.cpp fills them with.
			void set_attempt( const attempt_t& attempt, const split_t* splits, std::size_t split_count,
			                  const split_t& finish );
			void set_response( const char* key, const char* body, std::size_t size, std::int64_t fetched_at );
			void set_mod_value( const char* mod_id, const char* key, const char* value );
			void set_board_import( const char* category, std::unique_ptr< import_t > import );
			void set_removed_import( const char* source, const char* category );
		};

		// what is known about one chamber in one category.
		struct chamber_t {
			std::string m_map;
			std::string m_category;

			// m_pb_ticks is the local PB here; Store::chamber( ) folds the others in.
			chamber_stats_t m_stats;

			// the player's own.
			std::vector< std::int32_t >  m_history;  // finished run-mode times, oldest first
			std::vector< split_t >       m_pb_splits;
			std::vector< split_t >       m_golds;   // best segments, in split order
			std::vector< pb_t >          m_pbs;     // this chamber's PBs, newest first
			std::vector< run_t >         m_runs;    // finished run-mode attempts, fastest first
			std::vector< std::uint32_t > m_resets;  // reset attempts by splits reached; at most max_store_splits + 1

			std::int32_t m_board_pb_ticks{ no_time };  // the imported board PB

			// another timer's import, kept apart so the local rows stay as they are: the fastest imported PB
			// with its splits, the golds (the fastest per name) and the attempt counts.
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

			// the order they are kept in.
			static bool before( const board_time_t& left, const board_time_t& right ) noexcept {
				if( left.m_category != right.m_category )
					return left.m_category < right.m_category;

				return left.m_map < right.m_map;
			}

			static bool same( const board_time_t& left, const board_time_t& right ) noexcept {
				return left.m_category == right.m_category && left.m_map == right.m_map &&
				       left.m_ticks == right.m_ticks;
			}
		};

		// a mod's id and one of its keys.
		using mod_key_t = std::pair< std::string, std::string >;

		// what writing one attempt found out, for the cache.
		struct written_attempt_t {
			std::string            m_map;
			std::string            m_category;
			std::int64_t           m_id;
			std::int64_t           m_session_id;  // 0 without a session
			std::int64_t           m_set_at;      // when it ended
			bool                   m_pb;
			std::int32_t           m_previous_pb;
			std::vector< split_t > m_golds;  // the chamber's, this attempt's included
			bool                   m_golds_changed;
		};

		// one of an attempt's splits (insert_splits).
		static constexpr const char* insert_split_sql{
		    "insert into attempt_splits ( attempt_id, position, name, ticks ) values ( ?, ?, ?, ? )" };

		// when the player's own attempts started, sorted, by map and category.
		using own_starts_t = std::map< std::pair< std::string, std::string >, std::vector< std::int64_t > >;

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

		// the cache: the worker writes it under the lock and may read it without, since nobody else writes
		// it; everyone else reads under it.
		std::mutex m_cache_mutex;
		cache_t    m_cache{ };

		// the player's board PBs, sorted by category and map. the game thread sets them under the cache
		// lock; they live outside m_cache, so a reload from disk keeps them.
		std::vector< board_time_t > m_board_pbs;

		// the mods' values.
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

		// whether a time is faster than another, which may be no_time.
		static bool beats( std::int32_t ticks, std::int32_t other ) noexcept {
			return other == no_time || ticks < other;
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

		// queue a write: fill copies it into a pooled job, and the lock is held only for that copy. dropped when the
		// store isn't open. store.cpp
		template < typename fill_t >
		void enqueue( job_kind_t kind, const fill_t& fill );
		bool listed_run( std::int64_t id, run_t& found );
		void wait_for_writes( );

		// everything from here on runs on the worker thread, which owns the database connection. a committed batch
		// survives the process dying (WAL, synchronous=normal); an abrupt exit loses only the jobs still queued, a few
		// milliseconds' worth.

		// store_worker.cpp: the thread, the database and what the player's own play writes.
		void run( );
		bool start_database( );
		void open_reader( );
		void close_database( );
		void prune_board_cache( );
		void write_batch( );  // the whole queue in one transaction, each job in its own savepoint
		bool write( const job_t& job );
		bool write_session( const job_t& job );
		bool write_attempt( const job_t& job );
		bool insert_attempt( const job_t& job, written_attempt_t& written );
		bool insert_splits( store_database::Statement& insert, std::int64_t attempt_id, const split_t* splits,
		                    std::size_t count );
		bool write_bests( const job_t& job, written_attempt_t& written );
		bool write_pb( const written_attempt_t& written, std::int32_t ticks );
		bool update_golds( const job_t& job, written_attempt_t& written );
		void cache_attempt( const job_t& job, written_attempt_t& written );
		void cache_run( const job_t& job, const written_attempt_t& written, chamber_t& chamber );
		void cache_pb( const job_t& job, const written_attempt_t& written, chamber_t& chamber );
		bool write_demo( const job_t& job );
		bool write_forget_demo( const job_t& job );
		void erase_demo( const std::string& file );
		bool write_board( const job_t& job );
		bool write_mod_value( const job_t& job );

		// store_runs.cpp: deleting a run of the player's own.
		bool        write_forget_run( const job_t& job );
		bool        find_run( const run_t& listed, job_t& run, written_attempt_t& written );
		bool        read_attempt( const store_database::Statement& row, job_t& job, written_attempt_t& written );
		std::string finish_name( const written_attempt_t& chamber, const job_t& run );
		bool        reopen_golds( const written_attempt_t& chamber, const job_t& run );
		bool        delete_run( const written_attempt_t& chamber );
		bool        write_bests_again( written_attempt_t& written, const std::string& finish );

		// store_imports.cpp: writing what comes from the boards or another timer.
		bool        write_import( const job_t& job );
		bool        write_splits_import( const job_t& job );
		bool        write_splits_remove( const job_t& job );
		bool        delete_splits_import( const std::string& source, const std::string& category );
		bool        write_attempts_import( const job_t& job );
		bool        replace_attempts( const attempts_data_t& data, own_starts_t& own );
		bool        write_board_pbs( const std::string& category, const std::vector< board_pb_t >& pbs );
		bool        write_board_history( const std::string& category, const std::vector< pb_t >& history );
		bool        write_board_golds( const std::string& category, const std::vector< board_gold_t >& golds );
		bool        insert_import( const splits_import_t& import );
		bool        insert_import_rows( const splits_data_t& data );
		static bool recorded_here( const std::vector< std::int64_t >& starts, std::int64_t started_at );

		// store_cache.cpp: rebuilding the cache from disk. each load gives SQLite's result.
		int load_cache( );
		int load_records( );  // all but the mods' values
		int load_attempt_counts( cache_t& cache );
		int load_pbs( cache_t& cache );
		int load_times( cache_t& cache );
		int load_runs( cache_t& cache );
		int load_resets( cache_t& cache );
		int load_golds( cache_t& cache );
		int load_recent_pbs( cache_t& cache );
		int load_chamber_pbs( cache_t& cache );
		int load_board_pbs( cache_t& cache );
		int load_splits_imports( cache_t& cache );
		int load_demos( cache_t& cache );
		int load_mod_values( std::map< mod_key_t, std::string >& values );
		int load_session( cache_t& cache );

		// a split of a row, from its name and ticks columns.
		static split_t read_split( const store_database::Statement& row, int name, int ticks );

		static void add_import_gold( chamber_t& chamber, const split_t& gold );
		static void count_reset( chamber_t& chamber, std::size_t reached, std::uint32_t count );
	};
}
