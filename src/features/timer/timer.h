#pragma once

#include "config.h"
#include "events.h"
#include "store.h"
#include "ticks.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

// the challenge mode timer: time in game ticks from the engine's events,
// splits, comparison to the PB and to golds, sum of best. No UI; the HUD, the
// CM browser and the mod API read it. Every algorithm is a free function
// below so the tests check it directly; Timer only wires them to the events
// and the store. Everything runs on the game thread and nothing allocates
// after install.
namespace p2sr::triggers {
	class Matcher;
}

namespace p2sr::timer {
	// the category challenge mode attempts are stored under.
	inline constexpr const char* cm_category = "cm";

	// ---- times --------------------------------------------------------------

	// times show in hundredths truncated like the game's own result
	// (ticks_to_centiseconds in ticks.h): 565 ticks at 1/60 s is 941.67,
	// shown 9.41. A tick is 1.67 hundredths, so not every hundredth is a
	// possible time.

	// the difference between two times as they are shown: each truncated to
	// hundredths first, so a split shown 9.41 against a PB shown 8.83 reads
	// +0.58, the gap a reader works out from the two shown times. false when
	// either time is no_time.
	bool delta_centiseconds( std::int32_t current, std::int32_t reference, std::int64_t& centiseconds, float interval_per_tick = default_interval_per_tick ) noexcept;

	// a time into a caller's buffer: "9.42", "1:35.13", "1:02:03.45"; "-"
	// for no_time. returns the characters written (without the terminator),
	// 0 when the buffer is too small; the buffer is always terminated when
	// size > 0. never allocates.
	std::size_t format_time( std::int32_t ticks, char* buffer, std::size_t size, float interval_per_tick = default_interval_per_tick ) noexcept;

	// a difference in hundredths with its sign: "+0.59", "-0.14", "-1:02.30";
	// "0.00" when it is zero.
	std::size_t format_delta_centiseconds( std::int64_t centiseconds, char* buffer, std::size_t size ) noexcept;

	// a tick difference, truncated toward zero like a time.
	std::size_t format_delta( std::int32_t ticks, char* buffer, std::size_t size, float interval_per_tick = default_interval_per_tick ) noexcept;

	// ---- comparisons ----------------------------------------------------------

	// current minus reference, or no_time when either is missing. negative
	// means ahead.
	inline std::int32_t delta( std::int32_t current, std::int32_t reference ) noexcept {
		return current == no_time || reference == no_time ? no_time : current - reference;
	}

	// the segment ending at split index: its cumulative time minus the one
	// before (the first segment starts at 0). no_time when either is missing.
	std::int32_t segment_ticks( const split_t* splits, std::size_t count, std::size_t index ) noexcept;

	// the split with this name, or null.
	const split_t* find_split( const split_t* splits, std::size_t count, const char* name ) noexcept;

	// a segment beats the gold when there is no gold yet, or it is faster.
	inline bool is_gold( std::int32_t segment, std::int32_t gold ) noexcept {
		return segment != no_time && segment >= 0 && ( gold == no_time || segment < gold );
	}

	// LiveSplit's possible time save (#613): how much faster a segment could
	// have been, its time minus the gold for it, never below 0 (a segment
	// that sets a new gold has nothing left to save). no_time when either is
	// missing.
	inline std::int32_t time_save( std::int32_t segment, std::int32_t gold ) noexcept {
		if( segment == no_time || segment < 0 || gold == no_time )
			return no_time;

		return segment > gold ? segment - gold : 0;
	}

	// the possible time save of a run's split named name (its splits
	// cumulative, in route order) against the golds: the PB's for a split
	// the attempt hasn't reached yet. no_time when the run or the golds
	// don't have it.
	std::int32_t time_save( const split_t* splits, std::size_t count, const split_t* golds, std::size_t gold_count, const char* name ) noexcept;

	// ---- the PB --------------------------------------------------------------

	// whether the player's board time is their PB rather than the client's
	// local PB (#360): a local PB counts only when it beats the board run. a
	// tie is the same run, kept local, which has its splits for sure.
	inline bool board_pb_wins( std::int32_t local, std::int32_t board ) noexcept {
		return board != no_time && ( local == no_time || board < local );
	}

	// ---- what the splits compare against ------------------------------------

	// the setting that picks it (Settings, Timer; the CM browser's panel;
	// p2sr_compare). its choices are comparison_choices( ), stored by id.
	inline constexpr const char* compare_setting = "timer_compare";

	enum class comparison_t : std::uint8_t {
		personal_best,  // the PB run's splits and final time ("pb", the default): the faster of the local PB and the player's board run
		best_segments,  // the golds added up split by split; the final is the sum of best ("best")
		world_record,   // the WR on the chamber's board: its time, and its splits from the boards or its demo ("wr")
		board_run,      // a run chosen on the chamber's Board tab, the same way ("run")
		count
	};

	inline constexpr std::size_t comparison_count{ static_cast< std::size_t >( comparison_t::count ) };

	// the setting's entries, in comparison_t order.
	const setting_choice_t* comparison_choices( ) noexcept;

	// "pb", "best", "wr", "run"; null for a bad value.
	const char* comparison_id( comparison_t comparison ) noexcept;

	// what the HUD's splits panel calls it: "PB", "Best segments", "WR",
	// "Board run".
	const char* comparison_short_label( comparison_t comparison ) noexcept;

	// the comparison with this id; false for anything else.
	bool comparison_named( const char* id, comparison_t& comparison ) noexcept;

	// what a comparison is built from: the PB's splits and time, the golds
	// (best segments in route order), and the board run compared against
	// (the WR or a chosen run): its time and its splits, from the boards or
	// worked out from its demo (#256, #304, #356), when known.
	struct comparison_source_t {
		const split_t* m_pb_splits;
		std::size_t    m_pb_split_count;
		std::int32_t   m_pb_ticks;
		const split_t* m_golds;
		std::size_t    m_gold_count;
		std::int32_t   m_board_run_ticks;
		const split_t* m_board_run_splits;
		std::size_t    m_board_run_split_count;
		const split_t* m_route{ };  // the route's checkpoints (#647, #918): the trigger set's with the PB's times, else the PB's
		std::size_t    m_route_count{ };
		std::int32_t   m_finish_gold{ };  // the best segment from the last split to the finish (#722); no_time when unknown
		// the runs' own splits, one per player at a coop checkpoint (#1101):
		// the ones above are checkpoints.
		const split_t* m_pb_hits{ };
		std::size_t    m_pb_hit_count{ };
		const split_t* m_board_run_hits{ };
		std::size_t    m_board_run_hit_count{ };
	};

	// ---- pace against a compared run's path -----------------------------------

	// where a compared run's player was, m_ticks into the run: from its
	// demo, for a run whose splits can't be had (#356).
	struct path_point_t {
		std::int32_t m_ticks;
		vector_t     m_position;  // feet, as player_state_t::m_position
	};

	// the most points a path keeps: a demo holds one every second tick, so
	// this is over four minutes; a longer run keeps every few.
	inline constexpr std::size_t max_path_points{ 8192 };

	// how near (in units) a point of the path must be to count as where the
	// player is on it.
	inline constexpr float path_match_distance{ 160.0f };

	// the point of a path the player at position is at: the nearest one
	// within path_match_distance, looked for first in a window around the
	// last match (hint), where points further along the path from it count
	// as a little further away, so a place the route passes twice keeps the
	// pass the player is on; then on the whole path. hint == count means no
	// match yet. count when no point is near. never allocates.
	std::size_t match_path( const path_point_t* path, std::size_t count, const vector_t& position, std::size_t hint ) noexcept;

	// ---- what the splits compare against, built --------------------------------

	// the splits (cumulative, route order) and final time an attempt is
	// measured against. personal_best copies the PB. best_segments adds the
	// golds up, so each split is the fastest it could be with every segment
	// so far at its gold, and the final is the sum of best. world_record
	// and board_run copy the board run's splits when they are known;
	// without them they name the route's splits (the golds' while no route
	// is known) without times, so they show "-". Their final is the run's
	// time. returns the split count; final_ticks is no_time when unknown.
	std::size_t build_comparison( comparison_t comparison, const comparison_source_t& source, split_t* splits, std::size_t capacity, std::int32_t& final_ticks ) noexcept;

	// ---- each coop player against the same player in the comparison ----------

	// the comparison's split of each player at a coop checkpoint (#1101),
	// under the player's own split name ("Ground Blue"): the PB's and a
	// board run's own (comparison_source_t's hits), and for best_segments
	// the comparison's checkpoint before it plus the player's gold
	// (player_segment_start). compare is build_comparison's result. a player
	// the run has no split of gets none. returns the split count.
	std::size_t build_player_comparison( comparison_t comparison, const comparison_source_t& source, const split_t* compare, std::size_t compare_count, split_t* splits,
	                                     std::size_t capacity ) noexcept;

	// one player at a split row: their own split, when they reached it and
	// what they are measured against.
	struct player_pill_t {
		char         m_split[ max_store_split_name ];  // the player's own split ("Ground Orange"); "" when the row has none of theirs
		std::int32_t m_ticks;                          // when they reached it; no_time before
		std::int32_t m_compare;                        // the same player's split in the comparison; no_time without one
		bool         m_gold;                           // their segment to it beat their gold
	};

	struct live_split_t;

	// a row's players: Blue (Atlas) first, then Orange (P-body). a row of
	// no player's has neither.
	struct row_players_t {
		char          m_name[ max_store_split_name ];  // the row as it reads: "Button" for one player's "Button Orange", whose pill names the player
		player_pill_t m_players[ 2 ];
	};

	// the players of a split row (#1101). row is a checkpoint's name
	// ("Ground"), or a split only one player has ("Button Orange"), which
	// then has only that player. a player is there when the trigger set
	// (rules), the attempt's own splits (hits) or the comparison's player
	// splits (build_player_comparison) name their split. only a coop
	// chamber has players: one where those name a pair, so a solo chamber's
	// "Blue Gel" stays a split of its own. never allocates.
	void row_players( const char* row, const char* const* rules, std::size_t rule_count, const live_split_t* hits, std::size_t hit_count, const split_t* compare,
	                  std::size_t compare_count, row_players_t& players ) noexcept;

	class Timer;

	// p2sr_compare <id>: picks the comparison. false, with why in line, for
	// an unknown id.
	bool compare_command( Timer& timer, const char* id, char* line, std::size_t size );

	// p2sr_compare without arguments: the comparison, its splits, final
	// time, path and pace, and the splits shown now, with the map:
	// "[p2sr] compare: pb (PB) on sp_a1_intro3, 3 splits, final 9.41, path 0
	// points, pace -; this attempt 0 splits".
	std::size_t format_comparison( const Timer& timer, char* line, std::size_t size );

	// the attempt's splits against the comparison's, for p2sr_compare:
	// "[p2sr] compare: Door 1.23 (+0.10), Exit 4.56 (-)"; 0 without splits.
	std::size_t format_attempt_splits( const Timer& timer, char* line, std::size_t size );

	// the coop rows' players the attempt reached so far, for p2sr_compare
	// (#1146): "[p2sr] compare: players Ground: Blue 2.35 (+0.03), Orange
	// 2.00 (-0.48)", "-" for a player not there yet; 0 without any.
	std::size_t format_player_rows( const Timer& timer, char* line, std::size_t size );

	// what the run history holds, for p2sr_status: this session's attempts
	// and PBs and, with a map, its challenge mode attempts, PB, PB splits
	// and PB demo: "[p2sr]   run history: this session 2 attempts, 1 PB;
	// sp_a1_intro3: 2 attempts, 1 finished, PB 7.80 with 2 splits, PB demo
	// sp_a1_intro3_20261201-113522_7-80.dem". says so when the store isn't
	// open, as then nothing is saved. not for the per-frame path.
	std::size_t format_history( const Store& store, const char* map, char* line, std::size_t size, float interval_per_tick = default_interval_per_tick );

	// ---- a watched demo's run (#530) ------------------------------------------

	// a challenge mode demo that plays back shows its run on the timer as a
	// live attempt does. its times count from the demo's own ticks: the run's
	// time at the demo's first tick (a demo starts recording a few ticks after
	// the challenge mode timer), its final time and its splits, worked out
	// from the demo file (features/demos, watched_run.h).
	struct watched_run_t {
		std::int32_t   m_offset;       // the run's time at the demo's first tick
		std::int32_t   m_ticks;        // its final time; no_time when the demo doesn't finish the run
		const split_t* m_splits;       // cumulative, in the run's time, in route order; may be null
		std::size_t    m_split_count;  // 0 while they aren't read yet
		// the game's tick at the run's start, which then says the time;
		// no_time: it is counted from the first frame shown.
		std::int32_t m_start_tick{ no_time };
	};

	// frames without playback (loading ones not counted) before a watch ends:
	// before the demo's first frame shows (as the Demos screen's wait,
	// boards::DemoWatch::start_frames), and once it showed. a seek back stops
	// the demo and loads its map again (docs/re/demo_playback.md, "Seeking
	// back"), which the gap covers, as the playback controls'
	// seek_reload_frames do.
	inline constexpr std::int32_t watch_start_frames{ 300 };
	inline constexpr std::int32_t watch_gap_frames{ 60 };

	// a demo stops on its last tick without showing it, and a frame can show
	// every second tick (sv_alternateticks, docs/re/demo_playback.md), so
	// its last frame can be this many ticks before the run's end. the run
	// is finished from there, so its final time and delta show (#918).
	inline constexpr std::int32_t watch_end_ticks{ 2 };

	// how many of the splits (cumulative, in order) the run has reached at
	// ticks: those at or before it.
	std::size_t splits_reached( const split_t* splits, std::size_t count, std::int32_t ticks ) noexcept;

	// asked on each frame of a watch, on the game thread, until it answers
	// true with the run's times and splits (set_watched_run's input), so the
	// demo's reader needs no frame listener of its own.
	using watched_poll_fn_t = bool ( * )( void* context, watched_run_t& run );

	// ---- the live timer -------------------------------------------------------

	enum class timer_state_t : std::uint8_t {
		idle,      // no attempt
		running,   // the CM timer runs
		finished,  // the last attempt reached the end; holds its time until the next start
	};

	// one split of the running attempt with everything the HUD shows.
	struct live_split_t {
		split_t      m_split;     // name and cumulative time
		std::int32_t m_segment;   // this attempt's segment
		std::int32_t m_pb_delta;  // against the PB's split of the same name; no_time without one
		std::int32_t m_gold;      // the gold for this name before this attempt; no_time without one
		bool         m_new_gold;  // this segment beat it
	};

	// the sum of best of a route (#647): every split of it by name, at its
	// gold or at the segment of an attempt that beat it. an attempt that
	// doesn't count never sets a gold, so pass none of its splits. no_time
	// while any split of the route has no gold, or no route is known.
	std::int32_t sum_of_best( const split_t* route, std::size_t route_count, const split_t* golds, std::size_t gold_count, const live_split_t* splits = nullptr,
	                          std::size_t split_count = 0 ) noexcept;

	// whether a run's segment ending at its split index (cumulative, in
	// order) is one segment of the route (#918): the run's split before it
	// is the route's one before it, and the route's first is the run's
	// first. a run that lacks a split of the route, like a board run read
	// with an older category, has a segment over two of the route's there,
	// which is no gold. true without a route, and for a split the route
	// doesn't have.
	bool route_segment( const split_t* route, std::size_t route_count, const split_t* run, std::size_t index ) noexcept;

	// the player's own board run as the baseline of the golds (#658): each
	// of its segments becomes the gold of a split that has none or a slower
	// one. a split without a time, and the one after it, give none, nor
	// does a segment that isn't one of the route's (route_segment). returns
	// the gold count.
	std::size_t fold_golds( const split_t* run, std::size_t run_count, split_t* golds, std::size_t gold_count, std::size_t capacity, const split_t* route = nullptr,
	                        std::size_t route_count = 0 ) noexcept;

	// the segment from a run's last split to its finish; no_time without a
	// split or a time, or when a route is given and the run's last split
	// isn't the route's last: the rest of the way then holds the route's
	// splits the run lacks (#918).
	std::int32_t finish_segment( const split_t* splits, std::size_t count, std::int32_t ticks, const split_t* route = nullptr, std::size_t route_count = 0 ) noexcept;

	// the same for an attempt whose route isn't known (no PB): its own splits
	// are the route once it finished, and no_time before that.
	std::int32_t finished_sum_of_best( const split_t* golds, std::size_t gold_count, const live_split_t* splits, std::size_t split_count ) noexcept;

	// the attempt as a savestate saw it (#619): the practice tools keep one
	// per savestate and put it back when that savestate loads, so the timer
	// runs on from the saved tick with the splits it had. what it is
	// compared against stays as it is now.
	struct timer_snapshot_t {
		bool                                         m_taken;
		timer_state_t                                m_state;
		char                                         m_map[ max_store_map ];
		std::int32_t                                 m_start_tick;
		std::int32_t                                 m_ticks;
		std::int64_t                                 m_started_at;
		std::uint32_t                                m_not_legal;
		bool                                         m_following;
		std::int32_t                                 m_held_finish;
		std::array< live_split_t, max_store_splits > m_splits;
		std::size_t                                  m_split_count;
		std::size_t                                  m_path_match;
		std::int32_t                                 m_pace_tick;
		std::int32_t                                 m_pace;
	};

	// the label of a compared board run: "AngerySnek (WR)", "Rex (#2)".
	inline constexpr std::size_t max_compare_label{ 96 };

	// a board run as timer_sources_t::m_board_run answers it. the timer
	// sets the buffers and capacities; the boards fill the rest.
	struct board_run_t {
		std::int32_t  m_ticks;                       // its time; no_time when unknown
		char          m_label[ max_compare_label ];  // who, and its place; "" when unknown
		split_t*      m_splits;                      // its splits (cumulative), from the boards or its demo (#256, #304, #356)
		std::size_t   m_split_capacity;
		std::size_t   m_split_count;  // 0 while they aren't known
		path_point_t* m_path;         // where it went, for a run without splits (#356)
		std::size_t   m_path_capacity;
		std::size_t   m_path_count;  // 0 without one
	};

	// what the timer does with the game; Timer::install takes it.
	struct timer_sources_t {
		Events* m_events;
		Store*  m_store;

		// wall clock for the attempt's start timestamp only, never for times;
		// null uses the system clock. the tests pass a fake.
		std::int64_t ( *m_unix_time )( );

		// compare_setting lives here; null compares against the PB unless
		// set_comparison( ) picks another.
		Config* m_config{ };

		// what keeps the setup from counting right now, as run mode's reason
		// bits (features/run_mode); 0 when it is legal. asked at the start,
		// every frame of the attempt and at its end, so a setting changed
		// for a moment still marks the attempt. null: every attempt counts
		// (the tests' rigs; the client always connects run mode).
		std::uint32_t ( *m_not_legal )( void* context ){ };
		// the board run a comparison measures against on a map, from what
		// the boards know now: the WR for world_record, the run chosen on
		// the Board tab for board_run, and the player's own run for
		// personal_best, which is the PB when it beats the local one
		// (board_run_t). false when there is none. asking never waits.
		// null: board runs are unknown.
		bool ( *m_board_run )( void* context, const char* map, comparison_t comparison, board_run_t& run ){ };
		// the same for comparison_splits, which only shows a comparison: its
		// fetches must never replace the one m_board_run waits on (#1211).
		// null: m_board_run answers.
		bool ( *m_view_board_run )( void* context, const char* map, comparison_t comparison, board_run_t& run ){ };
		// the chamber's split triggers: the route while there is no PB (#647).
		// null: only the PB says it.
		const triggers::Matcher* m_triggers{ };
		// bumped when what m_board_run answers may have changed (a run's
		// splits arrived); the timer then asks again. null: asked only at
		// an attempt's start and when the setting changes.
		std::uint32_t ( *m_board_revision )( void* context ){ };
		void* m_context{ };
	};

	class Timer {
	public:
		Timer( ) = default;
		~Timer( );
		Timer( const Timer& )            = delete;
		Timer& operator=( const Timer& ) = delete;

		// listens to the events; false when any listener couldn't be added.
		bool install( const timer_sources_t& sources );
		void remove( );

		// off: no new attempt starts; one already running still ends.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		// a split from the triggers (or a mod): name and the tick it fired.
		// false when no attempt runs, the name is empty, the table is full,
		// or the attempt follows a coop host's (its splits are the host's).
		bool split( const char* name, std::int32_t tick );

		// a coop guest whose host runs the client takes the host's times
		// (#104, features/coop). follow_start starts an attempt at the
		// host's start tick, or moves a running local start there and drops
		// its local splits; from then on the attempt follows the host: the
		// guest's own split triggers don't split it, and the guest's own
		// finish is held, shown but not recorded, until the host's stop or
		// the level's end. false when the timer is off.
		bool follow_start( std::int32_t tick );

		// the host's split: its name and the run's time at it, in ticks.
		// false unless a followed attempt runs.
		bool follow_split( const char* name, std::int32_t ticks );

		// the host's end of the attempt with its final time in ticks. false
		// unless a followed attempt runs.
		bool follow_stop( std::int32_t ticks, bool finished );

		// the running (or last) attempt follows a coop host.
		bool following( ) const noexcept {
			return m_following;
		}

		timer_state_t state( ) const noexcept {
			return m_state;
		}

		// the attempt's time: live while running (from the latest frame's
		// tick), the final time once finished, 0 when idle.
		std::int32_t ticks( ) const noexcept {
			return m_ticks;
		}

		// the PB's final time: the faster of the local PB and the player's
		// board run (board_pb_wins); no_time without either. loaded with the
		// map and at each start, and picked again when the board run arrives.
		std::int32_t pb_ticks( ) const noexcept {
			return m_pb_ticks;
		}

		// the PB is the player's board run, not the local one.
		bool pb_from_board( ) const noexcept {
			return m_pb_from_board;
		}

		// the client's own PB, whatever the boards hold; no_time without one.
		// the ghost keeps its file in step with it.
		std::int32_t local_pb_ticks( ) const noexcept {
			return m_local_pb_ticks;
		}

		// the PB's splits (cumulative) for the running chamber: the local
		// PB's, or the board run's once known (none before); the HUD lists
		// the ones still ahead.
		const split_t* pb_splits( ) const noexcept {
			return m_pb_splits.data( );
		}

		std::size_t pb_split_count( ) const noexcept {
			return m_pb_split_count;
		}

		// the attempt's hits, one split per trigger.
		const live_split_t* splits( ) const noexcept {
			return m_splits.data( );
		}

		std::size_t split_count( ) const noexcept {
			return m_split_count;
		}

		// the splits as players read them: a coop pair ("Ground Blue" and
		// "Ground Orange") is one checkpoint, "Ground", at the later of the
		// two, once both players reached it (#723). every comparison below
		// is against these.
		const live_split_t* checkpoints( ) const noexcept {
			return m_checkpoints.data( );
		}

		std::size_t checkpoint_count( ) const noexcept {
			return m_checkpoint_count;
		}

		// the route's checkpoints: the trigger set's, with the PB's times
		// where it has them (a PB from the boards may lack some, #918); the
		// PB's when it has splits the set doesn't; without a set, the PB's.
		const split_t* route( ) const noexcept {
			return m_route.data( );
		}

		std::size_t route_count( ) const noexcept {
			return m_route_count;
		}

		// sum of best for the current chamber, golds updated by this attempt
		// while it counts; no_time while a split of the route has no gold,
		// and in practice (shows_golds( )).
		std::int32_t chamber_sum_of_best( ) const noexcept;

		// the chamber's golds (best segments by split name, route order) as
		// they were before this attempt, with the player's board run's
		// segments in them (#658); its new golds are in checkpoints( ).
		const split_t* golds( ) const noexcept {
			return m_golds.data( );
		}

		std::size_t gold_count( ) const noexcept {
			return m_gold_count;
		}

		// what the splits are measured against (build_comparison): loaded
		// at the start of each attempt and when the setting changes, never
		// per tick. the HUD shows these; pb_splits( ) and pb_ticks( ) stay
		// the PB's for the ghost, auto-restart and the coop link.
		comparison_t comparison( ) const noexcept {
			return m_comparison;
		}

		const split_t* compare_splits( ) const noexcept {
			return m_compare_splits.data( );
		}

		std::size_t compare_split_count( ) const noexcept {
			return m_compare_split_count;
		}

		// any comparison's splits and final time as the timer would build
		// them now (build_comparison), without picking it: the finish
		// screen's Splits tab shows the one its player picks there (#1211).
		// a board run is asked of the boards through m_view_board_run, never
		// waiting, so the timer's own fetch is left alone. returns the split
		// count.
		std::size_t comparison_splits( comparison_t comparison, split_t* splits, std::size_t capacity, std::int32_t& final_ticks ) const;

		// each coop player's own splits in it (build_player_comparison).
		const split_t* compare_player_splits( ) const noexcept {
			return m_compare_players.data( );
		}

		std::size_t compare_player_count( ) const noexcept {
			return m_compare_player_count;
		}

		// a split row's players against the same players in the comparison
		// (row_players), for the HUD and the finish screen.
		void players( const char* row, row_players_t& players ) const noexcept;

		// the final time it is measured against; no_time when unknown.
		std::int32_t compare_ticks( ) const noexcept {
			return m_compare_ticks;
		}

		// what it is, for the HUD: "PB", "Best segments", or the board run's
		// runner and place ("AngerySnek (WR)", "Rex (#2)") once known.
		const char* compare_label( ) const noexcept {
			return m_compare_label;
		}

		// against a board run without splits (#356): how far behind (+) or
		// ahead (-) of where that run was at the point of its path the player
		// last passed, in ticks; no_time without a path or before the first
		// point matched. worked out once per game tick while running.
		std::int32_t pace( ) const noexcept {
			return m_pace;
		}

		// the compared run's path; 0 points without one.
		std::size_t compare_path_count( ) const noexcept {
			return m_path_count;
		}

		// bumped whenever what the HUD shows changes without a split or a
		// state change: a new comparison, a map change.
		std::uint32_t revision( ) const noexcept {
			return m_revision;
		}

		// picks the comparison: saved in the setting when there is a config
		// (its listener reloads it), else applied directly.
		void set_comparison( comparison_t comparison );

		const char* map( ) const noexcept {
			return m_map;
		}

		// the running (or last) attempt touched practice mode, so it is never a PB.
		bool practice( ) const noexcept {
			return m_practice;
		}

		// every reason (m_not_legal's bits) the setup had at any point of the
		// running (or last) attempt; 0 when it stayed legal throughout.
		std::uint32_t not_legal( ) const noexcept {
			return m_not_legal;
		}

		// the running (or last) attempt counts: legal from start to finish
		// and never in practice mode. one that doesn't is never stored, so
		// it can't be a PB, a gold or a finished attempt, and never goes to
		// the boards (frontend/leaderboard_guard). a watched demo's run
		// (watch( )) is never the player's.
		bool counts( ) const noexcept {
			return !m_practice && m_not_legal == 0 && !m_watching;
		}

		// golds and what is built from them (a split's gold, a new gold, the
		// sum of best) show only outside practice (#1111):
		// savestates, noclip and the rest make a practice segment
		// meaningless. the mode an attempt starts in decides, for the whole
		// attempt and until the next starts; before any, the mode now does.
		bool shows_golds( ) const noexcept {
			return m_state == timer_state_t::idle ? !m_practice_mode : m_golds_shown;
		}

		// the last attempt that ended counts and went to an open store.
		bool saved( ) const noexcept {
			return m_saved;
		}

		float interval_per_tick( ) const noexcept {
			return m_interval;
		}

		// a challenge mode demo of map is about to play (#530): from its first
		// frame of playback until it ends, the timer shows its run the way it
		// shows a live attempt (state, ticks, splits against the chamber's PB,
		// golds and comparison). the run follows the game's tick, which is the
		// demo's own, so seeking, rewinding, the speed and pausing keep it
		// right, and a rewind takes the splits again up to the new tick.
		// nothing of it is ever stored or sent as a timer event, and the
		// engine's timer events and the split triggers leave it alone. a live
		// attempt still running ends first. false while the timer is off.
		// poll, when given, brings the splits once they are read.
		bool watch( const char* map, watched_poll_fn_t poll = nullptr, void* poll_context = nullptr );

		// the watched run's times and splits, once its demo is read; false
		// when nothing is watched.
		bool set_watched_run( const watched_run_t& run );

		// back to live play: the watched run goes. the watch also ends by
		// itself once playback stays off (watch_gap_frames) and when a live
		// attempt starts.
		void stop_watching( );

		bool watching( ) const noexcept {
			return m_watching;
		}

		// a savestate is taken: the attempt as it is now.
		void save_state( timer_snapshot_t& snapshot ) const noexcept;

		// a savestate loads: the attempt it saw comes back. it touched
		// practice, so it never counts; nothing is stored or sent as an
		// event. false, changing nothing, while a demo's run is watched or
		// when the snapshot is of another map.
		bool restore_state( const timer_snapshot_t& snapshot ) noexcept;

	private:
		static void on_map_loaded( void* context, const map_loaded_event_t& event );
		static void on_start( void* context, const cm_timer_start_event_t& event );
		static void on_stop( void* context, const cm_timer_stop_event_t& event );
		static void on_restart( void* context, const restart_event_t& event );
		static void on_level_end( void* context, const level_end_event_t& event );
		static void on_mode_changed( void* context, const mode_changed_event_t& event );
		static void on_frame( void* context, const frame_event_t& event );
		static void on_setting( void* context, setting_id_t setting );

		void start( std::int32_t tick );

		// a different map: the last attempt's time and splits and the old
		// chamber's comparison go, so the new map starts clean.
		void clear( );

		// the local PB, its splits and the golds from the store's cache.
		void        load_pb( );
		const char* finish_name( ) const noexcept;

		// the trigger set's split checkpoints, without times; none without a set.
		std::size_t set_route( split_t* route, std::size_t capacity ) const noexcept;

		// a run's segments (its splits, and its finish at ticks) become golds
		// where they beat them, only where they are segments of the set's route.
		void improve_golds( const split_t* run, std::size_t count, std::int32_t ticks ) noexcept;

		// the PB from the local one and the player's board run, as the
		// boards know it now, whose segments are golds too; the splits taken
		// so far are measured against the PB again.
		void pick_pb( );

		// the route (#647): the trigger set's checkpoints with the PB's
		// times, else the PB's (route( )).
		void load_route( );

		// what build_comparison takes for a comparison: run is filled with
		// the board run (only for world_record and board_run) and its splits
		// folded into checkpoints, which the source points into.
		comparison_source_t comparison_source( comparison_t comparison, board_run_t& run, std::array< split_t, max_store_splits >& checkpoints, bool view = false ) const;

		// the comparison from the setting and the loaded PB, golds and WR.
		void load_comparison( );

		// writes the attempt and leaves running; finished keeps the time shown.
		void end( attempt_result_t result, std::int32_t ticks );

		// ends the running attempt without a stop: finished with a held
		// finish when there is one, else reset.
		void end_running( );

		// one split at the run's time ticks, compared to the PB and golds.
		bool add_split( const char* name, std::int32_t ticks );

		// m_splits[ m_split_count ] from a name and the run's time, against
		// the PB and golds; the caller counts it.
		void measure_split( const char* name, std::int32_t ticks );
		void measure( const char* name, std::int32_t ticks, std::int32_t previous, const split_t* pb_splits, std::size_t pb_count, live_split_t& live ) const noexcept;

		// works checkpoints( ) out from the splits.
		void update_checkpoints( ) noexcept;

		// a watched demo's frame: the run at the game's tick, or the watch's
		// end once playback stays off.
		void follow_watch( const game_state_t& state );

		// the watched run at the run's time ticks: state, time and the
		// splits reached, taken again from the first after a rewind.
		void show_watched( std::int32_t ticks );

		// adds what keeps the setup from counting right now to the attempt's.
		void check_legal( );

		// set_enabled( ): read by the event handlers.
		std::atomic_bool m_enabled{ true };

		timer_sources_t m_sources{ };
		timer_state_t   m_state{ timer_state_t::idle };
		char            m_map[ max_store_map ]{ };
		std::int32_t    m_start_tick{ };
		std::int32_t    m_ticks{ };
		std::int64_t    m_started_at{ };
		float           m_interval{ default_interval_per_tick };
		bool            m_practice{ };       // this attempt touched practice mode
		bool            m_practice_mode{ };  // the mode right now is practice
		bool            m_golds_shown{ };    // the running (or last) attempt started outside practice: shows_golds( )
		std::uint32_t   m_not_legal{ };      // every reason this attempt had (counts( ))
		bool            m_saved{ };          // the last attempt that ended was stored
		bool            m_coop{ };
		bool            m_challenge_mode{ };

		// the attempt follows a coop host (follow_start), and the guest's
		// own finish waiting for the host's stop; no_time without one.
		bool         m_following{ };
		std::int32_t m_held_finish{ no_time };

		// the PB (pick_pb): the local one from the store, the player's
		// board run's time and splits, and the faster of the two.
		std::int32_t                            m_local_pb_ticks{ no_time };
		std::array< split_t, max_store_splits > m_local_pb_splits{ };
		std::size_t                             m_local_pb_split_count{ };
		std::int32_t                            m_stored_board_ticks{ no_time };  // the store's board time, while the boards know no run
		std::array< split_t, max_store_splits > m_own_splits{ };                  // the board run's, pick_pb's input
		bool                                    m_pb_from_board{ };
		std::int32_t                            m_pb_ticks{ no_time };
		std::array< split_t, max_store_splits > m_pb_splits{ };
		std::size_t                             m_pb_split_count{ };
		std::array< split_t, max_store_splits > m_golds{ };
		std::size_t                             m_gold_count{ };
		std::int32_t                            m_finish_gold{ no_time };  // from the last split to the finish (#722), not one of m_golds
		std::array< split_t, max_store_splits > m_route{ };                // load_route
		std::size_t                             m_route_count{ };
		std::uint32_t                           m_route_revision{ };  // the trigger set's at the last load

		// what the splits are measured against (load_comparison).
		setting_id_t                            m_compare_setting{ invalid_setting };
		bool                                    m_listening{ };
		comparison_t                            m_chosen{ comparison_t::personal_best };  // without a config
		comparison_t                            m_comparison{ comparison_t::personal_best };
		std::array< split_t, max_store_splits > m_compare_splits{ };
		std::array< split_t, max_store_splits > m_board_run_splits{ };  // load_comparison's input
		std::size_t                             m_compare_split_count{ };
		std::array< split_t, max_store_splits > m_compare_players{ };  // build_player_comparison
		std::size_t                             m_compare_player_count{ };
		std::int32_t                            m_compare_ticks{ no_time };
		char                                    m_compare_label[ max_compare_label ]{ "PB" };
		std::uint32_t                           m_revision{ };
		std::uint32_t                           m_board_revision{ };  // m_board_revision's answer at the last load

		// the compared run's path (reserved at install, so loading one never
		// allocates) and the pace against it.
		std::vector< path_point_t > m_path;
		std::size_t                 m_path_count{ };
		std::size_t                 m_path_match{ };  // the last matched point; m_path_count for none
		std::int32_t                m_pace_tick{ };   // the game tick the pace was last worked out on
		std::int32_t                m_pace{ no_time };

		std::array< live_split_t, max_store_splits > m_splits{ };
		std::size_t                                  m_split_count{ };
		std::array< live_split_t, max_store_splits > m_checkpoints{ };
		std::size_t                                  m_checkpoint_count{ };

		// the watched demo's run (watch( )): the game's tick at its first
		// frame of playback, the frames since playback was last seen, and the
		// run's times and splits.
		bool                                    m_watching{ };
		bool                                    m_watch_seen{ };  // its playback showed
		std::int32_t                            m_watch_base{ };
		std::int32_t                            m_watch_idle{ };
		std::int32_t                            m_watch_offset{ };
		std::int32_t                            m_watch_ticks{ no_time };
		std::array< split_t, max_store_splits > m_watch_splits{ };
		std::size_t                             m_watch_split_count{ };
		watched_poll_fn_t                       m_watch_poll{ };
		void*                                   m_watch_poll_context{ };
		std::int32_t                            m_watch_start{ no_time };  // watched_run_t::m_start_tick
	};
}
