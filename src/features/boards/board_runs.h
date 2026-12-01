#pragma once

#include "board.h"
#include "store.h"

#include <array>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

// the split times of a run from a chamber's board (#304), worked out from its
// demo the way #256 does it: where the player was on each tick of the demo,
// replayed through the chamber's split triggers. The timer compares against
// them when it compares against the WR or a run chosen on the Board tab.
// Reading and replaying run on RunReader's worker; the game thread only hands
// it a downloaded demo and picks the answer up, and keeps the answers in a
// RunCache it never grows.
namespace p2sr::boards {
	// how far a run's splits got. anything but ready leaves the comparison
	// at the run's final time, with "-" for every split.
	enum class run_status_t : std::uint8_t {
		unknown,          // never asked for
		downloading,      // its demo is downloading
		reading,          // the worker reads and replays it
		ready,            // the splits are known
		no_demo,          // the board has no demo of it
		offline,          // the demo couldn't be downloaded: the boards are offline
		download_failed,  // the board didn't send a demo
		unreadable,       // the file isn't a demo that can be read
		no_triggers,      // the chamber has no split triggers
		not_replayable,   // its split triggers need more than where the player was
	};

	// what the Board tab says about a run's splits: "3 splits from the run's
	// demo", "Downloading the run's demo", or why only the final time
	// compares. never empty.
	void format_run_status( run_status_t status, std::size_t split_count, char* buffer, std::size_t size ) noexcept;

	// a run on a chamber's board: the chamber (into cm_maps), and the demo
	// that holds it on the board it came from. a run without a demo has
	// demo id 0.
	struct run_key_t {
		std::int32_t          m_map;
		std::int64_t          m_demo;
		leaderboard::source_t m_source;
	};

	inline bool same_run( const run_key_t& left, const run_key_t& right ) noexcept {
		return left.m_map == right.m_map && left.m_demo == right.m_demo && left.m_source == right.m_source;
	}

	// one run's splits as the cache keeps them.
	struct cached_run_t {
		run_key_t                               m_key;
		run_status_t                            m_status;
		std::array< split_t, max_store_splits > m_splits;
		std::size_t                             m_count;
		std::uint32_t                           m_used;  // 0: the slot is free
	};

	// the runs whose splits are known or on their way, per map and run,
	// least recently used out first. a fixed table: it never allocates.
	class RunCache {
	public:
		static constexpr std::size_t capacity = 8;

		// the run's entry; null when it isn't kept.
		const cached_run_t* find( const run_key_t& key ) const noexcept;

		// the run's entry, made from the least recently used one (cleared to
		// unknown) when it isn't kept yet. marks it used.
		cached_run_t& take( const run_key_t& key ) noexcept;

		// forgets one run, or every run.
		void forget( const run_key_t& key ) noexcept;
		void clear( ) noexcept;

	private:
		std::array< cached_run_t, capacity > m_runs{ };
		std::uint32_t                        m_clock{ };
	};

	// works out a demo's split times for a map: reads where the player was
	// on each tick (demos::read_positions_file), takes the standing eye
	// height off, and replays the map's split set (user file, else base, as
	// triggers::load_for_map) for challenge mode. reads files: never on the
	// game thread.
	run_status_t replay_demo( const char* path, const char* user_data, const char* map, split_t* splits, std::size_t capacity, std::size_t& count );

	// reads and replays downloaded demos on its own thread, one at a time,
	// in order. the game thread never waits on it.
	class RunReader {
	public:
		static constexpr std::size_t queue_size = 4;

		RunReader( ) = default;
		~RunReader( );
		RunReader( const RunReader& )            = delete;
		RunReader& operator=( const RunReader& ) = delete;

		// ready to read; user_data holds the trigger sets. the thread
		// starts with the first read. false without a user data folder.
		bool start( const char* user_data );
		void stop( );

		// queues a demo of a run; path is swapped into the queue, so it isn't
		// copied. false when not started, the queue is full or the thread
		// can't start.
		bool read( const run_key_t& key, std::string& path );

		// moves a finished read, oldest first, into its run's cache entry.
		// false when none is done, or the worker happens to hold the queue.
		bool take( RunCache& cache );

		// reads queued or running.
		std::size_t pending( ) const noexcept {
			return m_pending;
		}

	private:
		enum class slot_t : std::uint8_t {
			free,
			queued,
			working,
			done,
		};

		struct job_t {
			slot_t                                  m_state;
			std::uint32_t                           m_order;
			run_key_t                               m_key;
			std::string                             m_path;
			run_status_t                            m_status;
			std::array< split_t, max_store_splits > m_splits;
			std::size_t                             m_count;
		};

		void work( );

		std::string                     m_user_data;
		std::thread                     m_worker;
		std::mutex                      m_mutex;
		std::condition_variable         m_wake;
		bool                            m_stop{ };
		std::uint32_t                   m_order{ };
		std::size_t                     m_pending{ };  // game thread only
		std::array< job_t, queue_size > m_jobs{ };
	};
}
