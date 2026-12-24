#pragma once

#include "config.h"
#include "events.h"
#include "run/comparison.h"
#include "store.h"
#include "ticks.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

// the challenge mode timer: time in game ticks from the engine's events, its splits and what they are measured against.
// no UI; the HUD, the CM browser and the mod API read it. the maths are free functions (splits.h, comparison.h). game
// thread only, and nothing allocates after install.
namespace p2sr::triggers {
	class Matcher;
}

namespace p2sr::timer {
	// the category challenge mode attempts are stored under.
	inline constexpr const char* cm_category = "cm";

	// ---- the console's lines ----------------------------------------------------

	class Timer;

	// p2sr_compare <id>: picks the comparison. false, with why in line, for
	// an unknown id.
	bool compare_command( Timer& timer, const char* id, char* line, std::size_t size );

	// p2sr_compare without arguments: the comparison, its splits, final time, path and pace, and the splits shown now,
	// with the map: "[p2sr] compare: pb (PB) on sp_a1_intro3, 3 splits, final 9.41, path 0 points, pace -; this
	// attempt 0 splits".
	std::size_t format_comparison( const Timer& timer, char* line, std::size_t size );

	// the attempt's splits against the comparison's, for p2sr_compare:
	// "[p2sr] compare: Door 1.23 (+0.10), Exit 4.56 (-)"; 0 without splits.
	std::size_t format_attempt_splits( const Timer& timer, char* line, std::size_t size );

	// the coop rows' players the attempt reached so far, for p2sr_compare:
	// "[p2sr] compare: players Ground: Blue 2.35 (+0.03), Orange
	// 2.00 (-0.48)", "-" for a player not there yet; 0 without any.
	std::size_t format_player_rows( const Timer& timer, char* line, std::size_t size );

	// what the run history holds, for p2sr_status: "[p2sr]   run history: this session 2 attempts, 1 PB; sp_a1_intro3:
	// 2 attempts, 1 finished, PB 7.80 with 2 splits, PB demo sp_a1_intro3_20261201-113522_7-80.dem". the chamber's
	// part only with a map. says so when the store isn't open, as then nothing is saved. not for the per-frame path.
	std::size_t format_history( const Store& store, const char* map, char* line, std::size_t size,
	                            float interval_per_tick = default_interval_per_tick );

	// ---- a watched demo's run ------------------------------------------

	// the run of a challenge mode demo that plays back, as worked out from its file (features/demos,
	// watched_run.h). its times count from the demo's own ticks, and a demo starts recording a few ticks
	// after the challenge mode timer.
	struct watched_run_t {
		std::int32_t   m_offset;       // the run's time at the demo's first tick
		std::int32_t   m_ticks;        // its final time; no_time when the demo doesn't finish the run
		const split_t* m_splits;       // cumulative, in the run's time, in route order; may be null
		std::size_t    m_split_count;  // 0 while they aren't read yet

		// the game's tick at the run's start, which then says the time;
		// no_time: it is counted from the first frame shown.
		std::int32_t m_start_tick{ no_time };
	};

	// frames without playback (loading ones not counted) before a watch ends: before the demo's first frame
	// shows (as boards::DemoWatch::start_frames), and once it showed. a seek back stops the demo and loads
	// its map again (docs/re/demo_playback.md, "Seeking back"), which the gap covers.
	inline constexpr std::int32_t watch_start_frames{ 300 };
	inline constexpr std::int32_t watch_gap_frames{ 60 };

	// a demo stops on its last tick without showing it, and a frame can show every second tick (sv_alternateticks,
	// docs/re/demo_playback.md), so its last frame can be this many ticks before the run's end. the run is finished
	// from there, so its final time and delta show.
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

	// the attempt as a savestate saw it: the practice tools keep one per savestate and put it back when that savestate
	// loads, so the timer runs on from the saved tick with the splits it had. what it is compared against stays as it
	// is now.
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
		split_t*      m_splits;                      // its splits (cumulative), from the boards or its demo
		std::size_t   m_split_capacity;
		std::size_t   m_split_count;  // 0 while they aren't known
		path_point_t* m_path;         // where it went, for a run without splits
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

		// what keeps the setup from counting right now, as run mode's reason bits (features/run); 0 when it is legal.
		// asked at the start, every frame of the attempt and at its end, so a setting changed for a moment still marks
		// the attempt. null: every attempt counts (the tests' rigs; the client always connects run mode).
		std::uint32_t ( *m_not_legal )( void* context ){ };

		// the board run a comparison measures against on a map: the WR, the run chosen on the Board tab, or for
		// personal_best the player's own, which is the PB when it beats the local one (board_run_t). asking never
		// waits; false when there is none. null: board runs are unknown.
		bool ( *m_board_run )( void* context, const char* map, comparison_t comparison, board_run_t& run ){ };

		// the same for comparison_splits, which only shows a comparison: its
		// fetches must never replace the one m_board_run waits on.
		// null: m_board_run answers.
		bool ( *m_view_board_run )( void* context, const char* map, comparison_t comparison, board_run_t& run ){ };

		// the chamber's split triggers: the route while there is no PB.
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

		// a coop guest whose host runs the client takes the host's times: an attempt starts at the host's start tick,
		// or a running local one moves there and drops its splits. the guest's own triggers don't split it then, and
		// their finish is held, shown but not recorded, until the host's. false when the timer is off.
		bool follow_start( std::int32_t tick );

		// the host's game counts the followed attempt again from zero: its time goes on from this tick.
		void follow_new_start( std::int32_t tick ) noexcept;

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

		// the splits as players read them: a coop pair ("Ground Blue" and "Ground Orange") is one checkpoint,
		// "Ground", at the later of the two, once both players reached it. every comparison below is against these.
		const live_split_t* checkpoints( ) const noexcept {
			return m_checkpoints.data( );
		}

		std::size_t checkpoint_count( ) const noexcept {
			return m_checkpoint_count;
		}

		// the route's checkpoints: the trigger set's, with the PB's times
		// where it has them (a PB from the boards may lack some); the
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
		// segments in them; its new golds are in checkpoints( ).
		const split_t* golds( ) const noexcept {
			return m_golds.data( );
		}

		std::size_t gold_count( ) const noexcept {
			return m_gold_count;
		}

		// what the splits are measured against (build_comparison): loaded at the start of each attempt and when the
		// setting changes, never per tick. the HUD shows these; pb_splits( ) and pb_ticks( ) stay the PB's for the
		// ghost, auto-restart and the coop link.
		comparison_t comparison( ) const noexcept {
			return m_comparison;
		}

		const split_t* compare_splits( ) const noexcept {
			return m_compare_splits.data( );
		}

		std::size_t compare_split_count( ) const noexcept {
			return m_compare_split_count;
		}

		// any comparison's splits and final time as the timer would build them now, without picking it, for the
		// finish screen's Splits tab. a board run is asked for through m_view_board_run, so the timer's own
		// fetch is left alone. returns the split count.
		std::size_t comparison_splits( comparison_t comparison, split_t* splits, std::size_t capacity,
		                               std::int32_t& final_ticks ) const;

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

		// against a board run without splits: how far behind (+) or ahead (-) of where that run was at the point of
		// its path the player last passed, in ticks; no_time without a path or before the first point matched. worked
		// out once per game tick while running.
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

		// the player's pick, which comparison( ) is except while a takeover is on.
		comparison_t chosen_comparison( ) const;

		// a takeover is on: the WR is what counts, whatever the player picked. their pick stays saved, and is back
		// after it.
		void compare_with_record( bool always );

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

		// the running (or last) attempt counts: legal from start to finish and never in practice mode. one that
		// doesn't is never stored, so it can't be a PB, a gold or a finished attempt, and never goes to the boards
		// (frontend/leaderboard_guard). a watched demo's run (watch( )) is never the player's.
		bool counts( ) const noexcept {
			return !m_practice && m_not_legal == 0 && !m_watching;
		}

		// golds and what is built from them (a split's gold, a new gold, the sum of best) show only outside practice:
		// savestates, noclip and the rest make a practice segment meaningless. the mode an attempt starts in decides,
		// for the whole attempt and until the next starts; before any, the mode now does.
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

		// a challenge mode demo of map is about to play: until it ends the timer shows its run, which follows the
		// game's tick, as it shows a live attempt. nothing of it is stored or sent. a live attempt still running ends
		// first. poll, when given, brings the splits once they are read. false while the timer is off.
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

		// a savestate loads: the attempt it saw comes back. it touched practice, so it never counts; nothing is stored
		// or sent as an event. false, changing nothing, while a demo's run is watched or when the snapshot is of
		// another map.
		bool restore_state( const timer_snapshot_t& snapshot ) noexcept;

	private:
		void on_map_loaded( const map_loaded_event_t& event );
		void on_start( const cm_timer_start_event_t& event );
		void on_stop( const cm_timer_stop_event_t& event );
		void on_restart( const restart_event_t& event );
		void on_level_end( const level_end_event_t& event );
		void on_mode_changed( const mode_changed_event_t& event );
		void on_frame( const frame_event_t& event );
		void on_setting( setting_id_t setting );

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

		// the route: the trigger set's checkpoints with the PB's
		// times, else the PB's (route( )).
		void load_route( );

		// once per tick: how far the attempt is behind the compared run's path.
		void update_pace( const game_state_t& state );

		// what build_comparison takes for a comparison: run is filled with
		// the board run (only for world_record and board_run) and its splits
		// folded into checkpoints, which the source points into.
		comparison_source_t comparison_source( comparison_t comparison, board_run_t& run,
		                                       std::array< split_t, max_store_splits >& checkpoints,
		                                       bool                                     view = false ) const;

		// the comparison's setting row, found or added; its changes reload the comparison.
		void add_compare_setting( Config& config );

		// the comparison from the player's pick, or a takeover's WR, and the loaded PB, golds and WR.
		void load_comparison( );

		// writes the attempt and leaves running; finished keeps the time shown.
		void end( attempt_result_t result, std::int32_t ticks );

		// the ended attempt and its splits into the store; false when it couldn't open.
		bool store_attempt( Store& store, attempt_result_t result, std::int32_t ticks );

		// ends the running attempt without a stop: finished with a held
		// finish when there is one, else reset.
		void end_running( );

		// one split at the run's time ticks, compared to the PB and golds.
		bool add_split( const char* name, std::int32_t ticks );

		// m_splits[ m_split_count ] from a name and the run's time, against
		// the PB and golds; the caller counts it.
		void measure_split( const char* name, std::int32_t ticks );
		void measure( const char* name, std::int32_t ticks, std::int32_t previous, const split_t* pb_splits,
		              std::size_t pb_count, live_split_t& live ) const noexcept;

		// whether a player's split still waits for its partner's: not reached yet, but in the trigger set
		// (names) or the comparison.
		bool waits_for( const char* partner, const char* const* names, std::size_t name_count ) const noexcept;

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
		std::int32_t                            m_finish_gold{ no_time };  // from the last split to the finish, not one of m_golds
		std::array< split_t, max_store_splits > m_route{ };                // load_route
		std::size_t                             m_route_count{ };
		std::uint32_t                           m_route_revision{ };  // the trigger set's at the last load

		// what the splits are measured against (load_comparison).
		setting_id_t                            m_compare_setting{ invalid_setting };
		bool                                    m_listening{ };
		comparison_t                            m_chosen{ comparison_t::personal_best };  // without a config
		bool                                    m_record_only{ };                         // compare_with_record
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
