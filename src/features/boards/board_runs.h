#pragma once

#include "board.h"
#include "demo_files/demo_positions.h"
#include "store.h"
#include "run/timer.h"

#include <array>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace p2sr::triggers {
	struct trigger_set_t;
}

// the split times of a run from a chamber's board. First the
// boards' own: the segments they read from the run's demo when it carries
// SAR's mtrigger data, matched to the chamber's split rules by name. Else
// worked out from its demo the way #256 does it: where the player was on
// each tick, replayed through the chamber's split triggers, which works for
// zone rules only. Else, for the pace, the path the player took in the
// demo. The timer compares against them when it compares against the WR or
// a run chosen on the Board tab. Matching, reading and replaying run on
// RunReader's worker; the game thread only hands it the boards' answer or a
// downloaded demo and picks the result up, and keeps the results in a
// RunCache that never allocates.
namespace p2sr::boards {
	// how far a run's splits got. anything but ready leaves the comparison
	// at the run's final time, with "-" for every split; path_only adds the
	// pace against where the run went.
	enum class run_status_t : std::uint8_t {
		unknown,          // never asked for
		fetching,         // the boards are asked for its segments
		matching,         // the worker matches the boards' segments to the split rules
		downloading,      // its demo is downloading
		reading,          // the worker reads and replays it
		ready,            // the splits are known (m_from_board says from where)
		path_only,        // no splits, but its path: the timer shows the pace
		no_demo,          // the board has no demo of it
		offline,          // the demo couldn't be downloaded: the boards are offline
		download_failed,  // the board didn't send a demo
		unreadable,       // the file isn't a demo that can be read
		no_triggers,      // the chamber has no split triggers
		not_replayable,   // its split triggers need more than where the player was
		unmatched,        // the boards' segments name none of the split rules; the demo is next
	};

	// what the Board tab says about a run's splits: "3 splits from the
	// board", "3 splits from the run's demo", "Downloading the run's demo",
	// or why only the final time compares. never empty.
	void format_run_status( run_status_t status, std::size_t split_count, bool from_board, char* buffer,
	                        std::size_t size ) noexcept;

	// a run on a chamber's board: the chamber (into cm_maps), the demo that
	// holds it on the board it came from, and its changelog id there (the
	// new boards keep its segments under it). a run without a demo has demo
	// id 0.
	struct run_key_t {
		std::int32_t          m_map;
		std::int64_t          m_demo;
		leaderboard::source_t m_source;
		std::int64_t          m_changelog;
	};

	inline bool same_run( const run_key_t& left, const run_key_t& right ) noexcept {
		return left.m_map == right.m_map && left.m_demo == right.m_demo && left.m_source == right.m_source &&
		       left.m_changelog == right.m_changelog;
	}

	// one run's splits as the cache keeps them.
	struct cached_run_t {
		run_key_t                               m_key;
		run_status_t                            m_status;
		std::array< split_t, max_store_splits > m_splits;
		std::size_t                             m_count;
		bool                                    m_from_board;  // the splits are the boards' segments
		std::vector< timer::path_point_t >      m_path;        // path_only: where the run went
		std::uint32_t                           m_used;        // 0: the slot is free
	};

	// the boards' segments of a run as splits of a chamber's set: a
	// segment named "<set name> - <rule>" (or "<any category> - <rule>", or
	// just "<rule>") is the split of that split rule, at the segments' ticks
	// added up to its end, so segments the set doesn't have (an older or
	// newer category) still count toward the time. an older category's
	// name for one coop player's split ("Ground B", "Ground O", "<rule> -
	// Blue") matches that player's rule. when no name matches but
	// there is one segment per split rule plus the final one, they match in
	// order, unless the set is one a demo replays (triggers::replayable),
	// whose demo gives the times instead of a guess, or has one coop
	// player's rules, whose order changes from run to run. returns the
	// split count in run order; 0 when nothing matches.
	std::size_t match_segments( const triggers::trigger_set_t& set, const leaderboard::segment_t* segments,
	                            std::size_t count, split_t* splits, std::size_t capacity );

	// whether a set has a rule that splits (its own action, or the set's
	// default for one that inherits): only then do segments match anything.
	bool has_split_rules( const triggers::trigger_set_t& set ) noexcept;

	// the same with the map's set (user file, else base, as
	// triggers::load_for_map). reads files: never on the game thread.
	run_status_t board_splits( const char* user_data, const char* map, const leaderboard::segment_t* segments,
	                           std::size_t count, split_t* splits, std::size_t capacity, std::size_t& split_count );

	// the runs whose splits are known or on their way, per map and run,
	// least recently used out first. a fixed table: the paths are moved in,
	// never copied.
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

	// the path a player took in a demo, for the pace: ticks from the first
	// position, feet, at most timer::max_path_points (every few positions
	// kept for a longer run). path is replaced.
	void demo_path( const demos::demo_position_t* positions, std::size_t count,
	                std::vector< timer::path_point_t >& path );

	// works out a demo's split times for a map: reads where the player was
	// on each tick (demos::read_run_positions_file) and replays the map's split set (user file, else base, as
	// triggers::load_for_map) for challenge mode. when no split can be
	// replayed, path gets the run's path (path_only). a single player run
	// is placed in its demo by its own timer, a coop run on its
	// commands' ticks from its timer's start (demos::coop_positions);
	// without the timer final_ticks, the run's time, places it; no_time when
	// unknown. run_start, when given, gets the tick the run starts on once
	// the demo is read: the demo's own in single player, the server's in
	// coop. with game_root (the folder holding bin), the set's entity and
	// portal rules are judged from the demo's entity data and the map's
	// outputs (demo_rules.h): the splits of the rules judged, when
	// the unjudged ones only split; unjudged, when given, gets their names
	// ("" for none), and every name when none of the splits are right.
	// reads files: never on the game thread.
	run_status_t replay_demo( const char* path, const char* user_data, const char* map, std::int32_t final_ticks,
	                          split_t* splits, std::size_t capacity, std::size_t& count,
	                          std::vector< timer::path_point_t >& run_path, std::int32_t* run_start = nullptr,
	                          const char* game_root = nullptr, std::string* unjudged = nullptr );

	// matches the boards' segments and reads and replays downloaded demos
	// on its own thread, one at a time, in order. the game thread never
	// waits on it.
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
		// copied. final_ticks as for replay_demo. false when not started, the
		// queue is full or the thread can't start.
		bool read( const run_key_t& key, std::string& path, std::int32_t final_ticks );

		// queues the boards' segments of a run to match with the map's
		// split rules; swapped in like read's path.
		bool match( const run_key_t& key, std::vector< leaderboard::segment_t >& segments );

		// moves a finished job, oldest first, into its run's cache entry and
		// says which run it was. false when none is done, or the worker
		// happens to hold the queue.
		bool take( RunCache& cache, run_key_t& key );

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
			std::string                             m_path;      // a demo to read; empty for segments
			std::vector< leaderboard::segment_t >   m_segments;  // the boards' segments to match
			std::int32_t                            m_final_ticks;
			run_status_t                            m_status;
			std::array< split_t, max_store_splits > m_splits;
			std::size_t                             m_count;
			std::vector< timer::path_point_t >      m_run_path;
		};

		bool queue( const run_key_t& key, std::string& path, std::vector< leaderboard::segment_t >& segments,
		            std::int32_t final_ticks );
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
