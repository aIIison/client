#pragma once

#include "board.h"
#include "stamp_format.h"
#include "store.h"
#include "timer/timer.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

// a challenge mode demo the client plays shows its run on the CM timer, and
// so on the HUD, the way a live attempt does (#530): the time, the splits as
// they are reached and the comparison with its deltas. Its run comes from the
// demo file: the final time from the demo index for one of the player's own
// demos (else the demo's length), and the splits the client wrote into the
// demo as it recorded the run (recorded_splits, #1128); a board run's demo
// without them has the run's segments on the boards (boards::board_splits,
// #1146); any other has them replayed from where the player was on each tick
// through the chamber's split triggers, as a board run's are
// (boards::replay_demo, #256), its entity and portal rules judged from the
// demo's entity data and the map's outputs (boards/demo_rules.h, #1146). The file is read on a thread of its own; the
// timer follows the game's tick while the demo plays. Nothing about a
// watched demo is ever stored.
namespace p2sr::demos {
	// a demo's file as the demo index names it: relative to folder (the
	// demos folder); "" for a demo outside it.
	std::string index_name( const char* path, const char* folder );

	// a challenge mode run's demo: of a chamber's map, and either one of the
	// player's attempts (index_name without a '/': a fullgame or chapter
	// run's demos sit in their run's folder) or, outside the demo folder
	// (index_name ""), a run the boards have (board_run). a fullgame run's
	// demo downloaded from speedrun.com is neither (#1475).
	bool challenge_mode_demo( const char* map, const std::string& index_name, bool board_run ) noexcept;

	// the watched run's times, before its splits are read: final_ticks is
	// the run's time from the demo index or the board (no_time when unknown), and the
	// demo holds demo_ticks. a demo ends with its run, so the run's time at
	// its first tick is about the difference, until the read places the run
	// to the tick (a single player demo by its own timer, #923); without a
	// time the demo's end is the finish. a reset demo has no final time.
	timer::watched_run_t run_times( std::int32_t final_ticks, std::int32_t demo_ticks, bool reset ) noexcept;

	// the challenge mode splits the client wrote into a demo as it recorded
	// it (DemoStamps' timer entries): those of its last run, in order, at
	// the run's time, under the names the timer stored, so a coop player's
	// own split ("Ground Blue") keeps its player. a replay from positions
	// only works for a split set of zones, and most chambers' sets split on
	// entities, so this is what gives a watched run its splits (#1128).
	// returns the split count; 0 for a demo the client didn't record.
	std::size_t recorded_splits( const stamp::report_t& report, split_t* splits, std::size_t capacity );

	struct watched_run_sources_t {
		timer::Timer* m_timer;
		const Store*  m_store;      // may be null: the run's time is the demo's length
		std::string   m_folder;     // <user data>/demos
		std::string   m_user_data;  // the trigger sets the splits are replayed with
		// the game's folder, which has the maps whose outputs judge a split
		// set's entity rules (#1146); null or "": positions only.
		std::string ( *m_game_root )( ){ };
		// the time of a board run's demo, as the board has it, and the run's
		// segments on the boards (none when they have none); no_time, and no
		// segments, for any other. null: none is known.
		std::int32_t ( *m_board_run )( void* context, const char* path, std::vector< leaderboard::segment_t >& segments ){ };
		void* m_context{ };
	};

	class WatchedRun {
	public:
		WatchedRun( ) = default;
		~WatchedRun( );
		WatchedRun( const WatchedRun& )            = delete;
		WatchedRun& operator=( const WatchedRun& ) = delete;

		// false without a timer. it listens to no event: the timer asks it
		// for the splits on its own frames (timer::watched_poll_fn_t).
		bool install( const watched_run_sources_t& sources );
		void remove( );

		// the demo at path counts as started (demo_start.h): the timer
		// watches it when it is a challenge mode run's demo, and its splits
		// follow once read. start_tick is the demo's playback tick on the
		// frame the timer starts following it (0: its first), as a start
		// aligned by DemoStart is a few ticks in. false for any other demo, or
		// one whose header can't be read; a watch still running then ends.
		bool watch( const char* path, std::int32_t start_tick = 0 );

		// waits until the splits are read (tests); the timer takes them at
		// its next frame.
		void flush( );

		// where the watched run's splits came from, and the split rules no
		// data of the demo judges (#1146), for p2sr_status: "sp_a1_intro3: 5
		// splits from the demo; can't judge Exit". empty before any watch.
		void status( char* line, std::size_t size ) const;

	private:
		// the worker: the demo's splits, in the run's time.
		void read( );

		// the timer's poll: the run once the read is done.
		static bool poll( void* context, timer::watched_run_t& run );

		watched_run_sources_t m_sources{ };

		// the read: its input set before the thread starts, its output read
		// once m_done is set.
		std::thread                             m_thread;
		std::atomic_bool                        m_done{ };
		bool                                    m_reading{ };
		std::string                             m_path;
		std::string                             m_map;
		timer::watched_run_t                    m_run{ };    // the timer's: its offset counts from start_tick
		std::int32_t                            m_shift{ };  // watch( )'s start_tick
		bool                                    m_coop{ };   // a coop board run's: timed by the server's ticks
		std::vector< leaderboard::segment_t >   m_segments;  // a board run's segments
		std::string                             m_game_root;
		char                                    m_status[ 256 ]{ };
		std::array< split_t, max_store_splits > m_splits{ };
	};
}
