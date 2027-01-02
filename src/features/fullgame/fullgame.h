#pragma once

#include "callback.h"
#include "cm_maps.h"
#include "config.h"
#include "events.h"
#include "feature.h"
#include "fullgame/fullgame_categories.h"
#include "fullgame/run_history.h"
#include "run/timer.h"
#include "run_id.h"
#include "store.h"
#include "triggers/triggers.h"

#include <array>
#include <atomic>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the fullgame timer: one run across many maps, started and ended by its category's rules and split on map
// changes. it counts game ticks, so loads and pauses add nothing. it has no UI: FullgameHud shows it and the
// LiveSplit bridge reads it. everything runs on the game thread and nothing allocates per frame.
namespace p2sr::fullgame {
	// the one map whose paused time a single player run counts (Betsrighter's console pause).
	inline constexpr const char* wakeup_map{ "sp_a1_wakeup" };

	// the settings the timer adds.
	inline constexpr const char* category_setting{ "fullgame_category" };
	inline constexpr const char* betsrighter_setting{ "fullgame_chapter_betsrighter" };
	inline constexpr const char* fly_setting{ "fullgame_chapter_fly" };
	inline constexpr const char* chapter_splits_setting{ "fullgame_chapter_splits" };
	inline constexpr const char* experimental_setting{ "fullgame_experimental" };
	inline constexpr const char* start_setting{ "fullgame_start" };

	// -- a watched run: its demos playing back as one list --

	// the demo that plays (from 0) and the demo player's tick in it.
	struct watched_t {
		std::size_t  m_demo;
		std::int32_t m_tick;
	};

	// what a demo of a watched run adds to its time, as the run's own timer counted it: the run's time
	// before the demo, then the demo's ticks past m_skip, up to m_ticks.
	struct demo_time_t {
		std::int32_t m_before{ };

		// below 0 where the rules count more than the demo holds (a save start's time, a cutscene's fixed one).
		std::int32_t m_skip{ };
		std::int32_t m_ticks{ };

		// the demo's map, from its header; empty when unknown.
		std::string m_map{ };
	};

	// a watched run's time through its demos (watch_bounds in fullgame_board.h works it out).
	struct watch_bounds_t {
		// the run's time at the first demo's tick 0.
		std::int32_t m_start_ticks{ };

		// where the run ends: m_end_tick into this demo's share. -1: the demos don't show the end.
		std::int32_t m_end_demo{ -1 };
		std::int32_t m_end_tick{ };

		// one per demo; a demo past them counts its own tick.
		std::vector< demo_time_t > m_times;
	};

	// asked on each frame of a watch, on the game thread; false once the demos stopped, which ends the watch.
	using watched_poll_fn_t = bool ( * )( void* context, watched_t& run );

	// -- the timer --

	struct fullgame_sources_t {
		Events* m_events;
		Store*  m_store;   // may be null: nothing is recorded or compared
		Config* m_config;  // may be null: the default category and start, split per map

		// wall clock for the attempt's start timestamp only, never for times; null uses the system clock.
		std::int64_t ( *m_unix_time )( );

		// the game as a map loads. null: no map is an attempt at a chamber or a demo.
		const game_state_t* m_state{ };

		// gives the local player the chapter's setups on the server; null gives nothing. false, with why,
		// when it couldn't.
		bool ( *m_give_setup )( void* context, const chapter_setup_t& setup, const char*& why ){ };
		void* m_give_context{ };

		// run mode's reasons a run doesn't count (RunMode::fullgame_not_legal), read every frame a map is played, so a
		// setting changed for a moment still marks the run. null: every run counts.
		std::uint32_t ( *m_not_legal )( void* context ){ };
		void* m_not_legal_context{ };

		// how the level that runs began (EngineBridge::level_began). null: nobody knows.
		const char* ( *m_level_began )(void* context){ };
		void* m_level_context{ };
	};

	// the autosplitter row.
	class Timer : public Feature< Timer > {
	public:
		Timer( );
		~Timer( ) override;

		void        install( ) override;
		void        remove( ) override;
		void        first_frame( ) override;  // the run saves stay out of the game's folder
		std::string status( ) const override;
		void        report( Report& report ) const override;

		// listens to the events and adds the settings; false when a listener couldn't be added.
		bool install( const fullgame_sources_t& sources );

		bool installed( ) const noexcept {
			return m_sources.m_events != nullptr;
		}

		// off, no new run starts; one already running still ends.
		void set_enabled( bool enabled ) noexcept override {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool enabled( ) const noexcept {
			return m_enabled.load( std::memory_order_relaxed );
		}

		// the load_removal row: off, the time between maps counts as it passes (frame time), as it would on
		// a wall clock.
		void set_load_removal( bool removal ) noexcept {
			m_load_removal = removal;
		}

		// splits once per chapter instead of on every map change.
		void set_chapter_splits( bool chapters ) noexcept {
			m_chapter_splits = chapters;
		}

		// -- what the player chose --

		// picks the category; a run already going ends as a reset when it changes. false for an unknown id
		// (or an experimental one without experimental), which keeps the current category.
		bool set_category( const char* id, bool experimental );

		const category_t& category( ) const noexcept {
			return *m_category;
		}

		// picks single player's start; a run already going keeps going. false for an unknown id, which keeps
		// the current one.
		bool set_start_choice( const char* id );

		const start_choice_t& start_choice( ) const noexcept {
			return *m_start_choice;
		}

		// the setups the chosen category starts with, from the settings.
		chapter_setup_t setup( ) const noexcept;

		// the setups the run going started with, whatever the settings say now.
		const chapter_setup_t& run_setup( ) const noexcept {
			return m_run_setup;
		}

		// the Restart key's: a run going ends as a reset. false when none was, or it follows a coop host,
		// whose reset it is.
		bool reset_run( );

		// passes on whether a new run's start worked; the run that was going ends then.
		bool end_run_after( bool started );

		// a coop map is played alone out of challenge mode, both robots in this game, under a Solo Co-op category.
		bool solo_coop_run( ) const;

		// -- the run --

		timer::timer_state_t state( ) const noexcept {
			return m_state;
		}

		// the run's time in ticks: live while running, the final time once finished, 0 when idle, or the
		// watched run's.
		std::int32_t ticks( ) const noexcept {
			return m_ticks;
		}

		// a run going stands still: the last map that loaded isn't one of its own (a chamber in challenge mode, a
		// demo, a workshop map, the other game mode's). it goes on with the next one that is.
		bool waiting( ) const noexcept {
			return own_run( ) && !m_own_map;
		}

		// the last of the run's own maps it was on, where a run going goes on.
		const char* last_map( ) const noexcept {
			return m_run_map;
		}

		// is there a run to time here: one that is going, or a map of the category's that isn't played as a chamber?
		bool run_here( ) const noexcept {
			return running( ) || m_own_map;
		}

		float interval_per_tick( ) const noexcept {
			return m_interval;
		}

		// the paused time on sp_a1_wakeup the running (or last) run counts, in ticks; verifiers see it in
		// p2sr_status and the log.
		std::int32_t wakeup_paused_ticks( ) const noexcept;

		// a pause now would count: a single player run is timed on sp_a1_wakeup, the only map the rules say it for.
		bool counts_pauses( ) const noexcept;

		// Practice was on at some point of the running (or last) run.
		bool practice( ) const noexcept {
			return m_practice;
		}

		// every reason (m_not_legal's bits) the setup had at any point of the running (or last) run.
		std::uint32_t not_legal( ) const noexcept {
			return m_not_legal;
		}

		// the running (or last) run came to a map without the one before it, by a save or the console.
		bool skipped_map( ) const noexcept {
			return m_skipped_map;
		}

		// the running (or last) run is an online one that was left for the menu and went on.
		bool reconnected( ) const noexcept {
			return m_reconnected;
		}

		// the running (or last) run counts: run mode from start to end, a legal setup, every map and no reconnect. one
		// without a legal setup or with a map left out is never stored; the others are, with their mark. none is a PB or
		// gold.
		bool counts( ) const noexcept {
			return !m_practice && !m_reconnected && m_not_legal == 0 && !m_skipped_map && !m_watching;
		}

		const timer::live_split_t* splits( ) const noexcept {
			return m_splits.data( );
		}

		std::size_t split_count( ) const noexcept {
			return m_split_count;
		}

		// the PB's final time for this category; no_time without one.
		std::int32_t pb_ticks( ) const noexcept {
			return m_pb_ticks;
		}

		// the category's golds added up, with this run's new ones when it counts. the PB's splits are the
		// route: no_time while one of them has no gold, and before a first run finishes.
		std::int32_t sum_of_best( ) const noexcept;

		// the game is in challenge mode, where this timer has nothing to show.
		bool challenge_mode( ) const noexcept {
			return m_challenge_mode;
		}

		// why the rules can't fire (they don't on a coop guest); null when they can.
		const char* rules_problem( ) const noexcept;

		// the running (or last) run visit by visit, and what it is timed by.
		const run_history_t& history( ) const noexcept {
			return m_history;
		}

		run_rules_t rules( ) const noexcept;

		// -- following a coop host --
		// a guest sees no entity inputs, so its rules never fire: it takes the run of a host on the client
		// (features/coop). until the run ends, the guest's own map changes, rules and loads don't count.

		// starts a run in the host's category with the category's start time at the host's start tick, ending
		// any run going as a reset. false for an unknown category and while the timer is off or not installed.
		// id is the host's run id; zeros from a host that sends none, and the run gets one of its own.
		bool follow_start( const char* category, std::int32_t tick, const run_id_t& id = { } );

		// the host's count: the run's time is ticks at server tick tick on map, and runs on from there while
		// the level does. for the level the guest is in, or the one it loads next. false unless a followed
		// run is going, as for the ones below.
		bool follow_level( std::int32_t ticks, std::int32_t tick, const char* map );

		// the host's count at its coop_level_resume: the guest's level counts from there even before its own
		// resume came. the time holds still until one of the two, so the guest never runs ahead of the host.
		bool follow_resume( std::int32_t ticks, std::int32_t tick, const char* map );

		// the host's split: its name and the run's time at it.
		bool follow_split( const char* name, std::int32_t ticks );

		// the host's id for the run came after its start: the run going has that one from now on.
		bool follow_id( const run_id_t& id );

		// the host's run went on after a lost connection.
		void follow_reconnect( ) noexcept;

		// the host's end of the run with its final time; not finished is a reset. a finish stays in the host's category
		// until the next map or the menu, then the category setting applies again. why: what ended it.
		bool follow_stop( std::int32_t ticks, bool finished, const char* why );

		// the host is gone, and nothing more of its run comes: it ends as a reset, or as finished when its last level led
		// on already.
		void follow_lost( );

		// the running (or last) run's id: a new one each run, a coop guest's is the host's.
		const run_id_t& run_id( ) const noexcept {
			return m_run_id;
		}

		// the running (or last) run follows a coop host.
		bool following( ) const noexcept {
			return m_following;
		}

		// its id is the host's; false for one of this client's own.
		bool host_gave_id( ) const noexcept {
			return m_host_id;
		}

		// the id it had before the host's came; zeros: none.
		const run_id_t& earlier_id( ) const noexcept {
			return m_earlier_id;
		}

		// -- watching a run's demos --

		// until poll says the demos stopped, the time and splits are the watched run's, as the HUD shows a live run's,
		// against the category's PB and golds. nothing of it is stored or sent as a timer event, and no live run
		// starts meanwhile; one still going ends as a reset. false while the timer is off or not installed.
		bool watch( watched_poll_fn_t poll, void* context, const watch_bounds_t& bounds );
		void stop_watching( );

		bool watching( ) const noexcept {
			return m_watching;
		}

		const watch_bounds_t& watched_bounds( ) const noexcept {
			return m_watch_bounds;
		}

		// the run's time at the split that ends in this demo; no_time for a demo no split ends in, such as
		// one followed by another of its map.
		std::int32_t watched_split( std::size_t demo ) const noexcept {
			return demo < m_watch_splits.size( ) ? m_watch_splits[ demo ] : no_time;
		}

		// -- what the matchers and the events call, for tests and tools too --

		void start( std::int32_t tick );
		void end_rule( std::size_t index, std::int32_t tick );

		void on_map_loaded( const char* map );
		void on_level_start( std::int32_t tick );
		void on_player_spawn( std::int32_t player );
		void on_level_end( std::int32_t tick );
		void expect_level_demo( const char* name );
		void on_coop_resume( std::int32_t tick );
		void on_coop_transition( std::int32_t tick );
		void on_frame( const game_state_t& state, float frame_time );
		void on_mode( run_mode_t mode );

		// the chapter's setups for the run starting on its first map.
		void give_setup( );

		// do the run's coop levels count from their resume (the load fade is over) to their transition (the
		// end video starts), as the rules time them? false for a single player category, in challenge mode, on
		// a coop guest and while the game can't fire both events: then a level counts from its start to its end.
		bool coop_rules( ) const noexcept;

	private:
		// fullgame_settings.cpp: the settings, and the run they set up. fullgame_splits.cpp: the splits and their
		// comparison. fullgame_follow.cpp: a coop guest's timer, which follows the host's. fullgame_watch.cpp: a run
		// watched in its demos.

		// one matcher per rule: a fullgame run spans maps, while a matcher's run lasts one set. so each holds
		// the one rule the current map has and reports it through its start call.
		struct rule_matcher_t {
			triggers::Matcher m_matcher;
			Timer*            m_timer{ };
			bool              m_start{ };  // the start rule; else the end rule m_end
			std::size_t       m_end{ };

			void on_rule( std::int32_t tick );
		};

		// -- the events --

		bool listen( );

		void map_loaded_event( const map_loaded_event_t& event );
		void level_start_event( const level_start_event_t& event );
		void player_spawn_event( const player_spawn_event_t& event );
		void level_end_event( const level_end_event_t& event );
		void demo_start_event( const demo_start_event_t& event );
		void check_setup( const game_state_t& state );
		bool missing_chambers( ) const noexcept;
		void note_reconnect( ) noexcept;
		void coop_resume_event( const coop_level_resume_event_t& event );
		void coop_transition_event( const coop_level_transition_event_t& event );
		void mode_changed_event( const mode_changed_event_t& event );
		void frame_event( const frame_event_t& event );

		// -- the settings --

		void add_settings( Config& config );
		void add_category_settings( Config& config );
		void add_chapter_settings( Config& config );
		void on_setting( setting_id_t setting );
		void read_settings( );

		// is the map one of the run's (m_own_map)? asked as it loads and when the category changes, as the menu after a
		// chamber no longer knows how it was played.
		void judge_map( );

		// gives the matchers the category's rules for the map that is loaded; none when it isn't the run's.
		void apply_rules( );

		// -- the run --

		// is the map that is loaded played as a part of a run, not as an attempt at a chamber or in a demo?
		bool plays_run( ) const noexcept;

		bool running( ) const noexcept {
			return m_state == timer::timer_state_t::running;
		}

		// is a run the timer counts itself going, not a coop host's?
		bool own_run( ) const noexcept {
			return running( ) && !m_following;
		}

		// challenge mode came on at tick in a level that began without it: from there the map isn't the run's.
		void leave_to_chamber( std::int32_t tick );

		// the map's own end, when its end rule is one.
		void await_end( );

		// end rule index fired with the run at ticks.
		void end_fired( std::size_t index, std::int32_t ticks );
		void end( attempt_result_t result, std::int32_t ticks, const char* why );
		void store_run( attempt_result_t result, std::int32_t ticks );

		// the category's PB, its splits and the golds, with these setups.
		void load_comparison( const chapter_setup_t& setup );

		// report's parts.
		void        report_run( Report& report ) const;
		void        report_setups( Report& report ) const;
		const char* setup_word( bool wanted, bool given ) const noexcept;

		// -- its visits (fullgame_splits.cpp) --

		// a new run's history; a coop host's run that is known already goes on with the visits it had.
		void start_history( bool goes_on );

		// nothing counts against a new run, and it was nowhere yet.
		void forget_marks( );

		// the run is on the map that loaded: does that leave one out?
		void reach_map( bool allow_skip );

		// the run is in the map's level.
		void visit_level( );

		// a level that counted ends with the run at total, after ticks of its own.
		void end_visit( std::int32_t ticks, std::int32_t total, visit_end_t how );

		// what a followed level counted of its own, with the run at ticks.
		std::int32_t followed_visit( std::int32_t ticks ) const noexcept;

		// the run ends at total, in a level that counts or between two.
		void end_last_visit( std::int32_t total );

		// -- its splits --

		// the autosplitter: a new map ends the split, or a new chapter does.
		void map_split( const char* map, std::int32_t ticks );

		// the split that ends the current segment: its map's name, or its chapter's.
		void segment_split( std::int32_t ticks );
		void split( const char* name, std::int32_t ticks );

		// -- its time --

		// the ticks this level counts at tick.
		std::int32_t elapsed( std::int32_t tick ) const noexcept;

		// the run's time at tick: finished levels, the one being played and the frame time that counts.
		std::int32_t run_ticks( std::int32_t tick ) const noexcept;

		// a level that counted stops counting at tick.
		void finish_level( std::int32_t tick, visit_end_t how );

		// seconds of frame time in ticks.
		std::int32_t seconds_ticks( double seconds ) const noexcept;
		std::int32_t extra_ticks( ) const noexcept;

		// adds a frame that counts though the game's tick stood still: a load, the menu or a pause on Wakeup.
		void add_frame_time( const game_state_t& state, float frame_time );

		// -- coop levels by the rules --

		// can the game fire both the resume and the transition?
		bool coop_events( ) const noexcept;

		// the coop course categories start on their first map's load, which the rules take as its resume.
		bool start_at_resume( ) const noexcept;

		// -- following a coop host --

		// the player's own category, once the host's run is over.
		void back_to_own_category( );

		void follow_frame( const game_state_t& state );

		// a followed run's time at tick in the level it counts in.
		std::int32_t followed_ticks( std::int32_t tick ) const noexcept;

		// a followed coop level counts from its resume, as the host's does by the rules.
		bool follow_holds( ) const noexcept;

		// the host's latest count is for the level the guest is in.
		bool host_counted( ) const noexcept;

		// counts a followed level from ticks at tick, or holds it at ticks until its resume.
		void follow_count( std::int32_t ticks, std::int32_t tick );

		// -- watching a run's demos --

		void follow_watch( const game_state_t& state );

		// the watched run moves on to map: its first map starts the first segment, a later one splits at
		// ticks when split says.
		void watch_map( const char* map, std::int32_t ticks, bool split );

		// the splits up to demo's start, from the demos' maps, as they split when played in order.
		void replay_watch( std::size_t demo );

		std::atomic_bool   m_enabled{ true };
		fullgame_sources_t m_sources{ };

		// what the player chose.
		const category_t*     m_category{ &categories[ 0 ] };
		const start_choice_t* m_start_choice{ &start_choices[ 0 ] };
		bool                  m_load_removal{ true };
		bool                  m_chapter_splits{ };

		// the settings.
		setting_id_t m_category_setting{ invalid_setting };
		setting_id_t m_chapters_setting{ invalid_setting };
		setting_id_t m_experimental_setting{ invalid_setting };
		setting_id_t m_start_setting{ invalid_setting };
		setting_id_t m_betsrighter_setting{ invalid_setting };
		setting_id_t m_fly_setting{ invalid_setting };
		bool         m_listening{ };

		// the rules of the map that is loaded.
		rule_matcher_t m_start_matcher;
		rule_matcher_t m_end_matcher;

		// the game.
		char  m_map[ max_store_map ]{ };
		float m_interval{ default_interval_per_tick };
		bool  m_challenge_mode{ };
		bool  m_coop{ };
		bool  m_guest{ };  // a coop guest: its own rules don't run (the host's run comes over the coop link)
		bool  m_practice_mode{ };

		// the last map that loaded is one of the run's; only there do rules fire, time count and splits come.
		bool m_own_map{ };

		// the level, the run's or not: whether it counts now, and the tick its counting starts from (its start, the
		// start rule's, its resume or its demo's first).
		std::string  m_level_demo;  // the recording requested with this level, until its first tick
		bool         m_in_level{ };
		std::int32_t m_level_base{ };
		bool         m_load_tail{ };  // the frame after a level start still spans the load

		// a coop level's resume and its tick (on a followed run: or the host's), and its transition.
		bool         m_resumed{ };
		std::int32_t m_resume_tick{ };
		bool         m_transitioned{ };

		// the run.
		timer::timer_state_t m_state{ timer::timer_state_t::idle };
		std::int32_t         m_ticks{ };
		std::int32_t         m_level_ticks{ };  // finished levels and the start time, in ticks
		std::int64_t         m_started_at{ };
		std::uint32_t        m_ends_fired{ };  // bit per end rule

		// loads (without load removal), the menu (SLA) and paused time on Wakeup, by frame time; and the
		// part of it paused on Wakeup.
		double m_extra_seconds{ };
		double m_wakeup_paused_seconds{ };

		// the run's visits, the start it was begun with, and how the level it began in did.
		run_history_t         m_history;
		const start_choice_t* m_run_start{ &start_choices[ 0 ] };
		const char*           m_run_began{ "unknown" };

		// what the run is stored as.
		bool          m_practice{ };
		bool          m_reconnected{ };
		std::uint32_t m_not_legal{ };
		bool          m_run_coop{ };

		// the run's setups, and whether they wait for the player to spawn on the chapter's first map.
		chapter_setup_t m_run_setup{ };
		bool            m_setup_pending{ };
		chapter_setup_t m_given{ };  // what the player got, or was to get when it failed
		bool            m_setup_failed{ };

		// the last of its own maps it was on: another one after it ends the split.
		char m_run_map[ max_store_map ]{ };

		// the menu came after the last level. a run that goes on from there had a reconnect.
		bool m_from_menu{ };

		// how far it got (furthest_map), and whether it left out a map on the way. empty: not known yet.
		char                        m_furthest_map[ max_store_map ]{ };
		bool                        m_skipped_map{ };
		bool                        m_from_transition{ };  // the previous level ended with its transition video
		std::bitset< cm_map_count > m_visited{ };          // required chambers across hub visits

		// where the current split began.
		char         m_segment_map[ max_store_map ]{ };
		std::uint8_t m_segment_chapter{ };

		// a map end rule's map ended: the run ends there if the next map is the one it leads to, without the menu in
		// between. a followed run's end is the host's to say. the rule's index and the run's time at the end.
		bool         m_end_pending{ };
		std::size_t  m_end_pending_index{ };
		std::int32_t m_end_pending_ticks{ };

		// a followed run: the host's latest count, for the level on m_follow_map.
		bool         m_following{ };
		bool         m_host_category{ };  // the category is the host's, for its run and its finish
		bool         m_host_starts{ };    // the run about to start is a host's, with this id
		run_id_t     m_host_run_id{ };
		bool         m_host_id{ };  // the run's id is the host's
		run_id_t     m_run_id{ };
		run_id_t     m_earlier_id{ };
		bool         m_follow_set{ };
		std::int32_t m_follow_ticks{ };
		std::int32_t m_follow_tick{ };
		char         m_follow_map[ max_store_map ]{ };

		// the count its level runs on: the host's once it came, else the guest's own from its level start (a
		// coop level's from its resume).
		bool         m_counting{ };
		std::int32_t m_count_ticks{ };
		std::int32_t m_count_tick{ };
		std::int32_t m_counted_before{ };  // the level's ticks by the counts before this one

		// a watched run: its poll, its bounds and each demo's split.
		bool                        m_watching{ };
		watched_poll_fn_t           m_watch_poll{ };
		void*                       m_watch_context{ };
		watch_bounds_t              m_watch_bounds{ };
		std::vector< std::int32_t > m_watch_splits;

		// where the watch is: the demo that played last and its map, the list's time at the run's end once
		// its demo played (no_time before) and whether it is past it.
		std::size_t  m_watch_demo{ };
		char         m_watch_map[ max_store_map ]{ };
		std::int32_t m_watch_end{ no_time };
		bool         m_watch_ended{ };

		// the comparison, loaded from the store when a run starts.
		std::int32_t                            m_pb_ticks{ no_time };
		std::array< split_t, max_store_splits > m_pb_splits{ };
		std::size_t                             m_pb_split_count{ };
		std::array< split_t, max_store_splits > m_golds{ };
		std::size_t                             m_gold_count{ };

		std::array< timer::live_split_t, max_store_splits > m_splits{ };
		std::size_t                                         m_split_count{ };
	};

	// the load_removal row: how that timer counts the time between maps.
	class LoadRemoval : public Feature< LoadRemoval > {
	public:
		LoadRemoval( );
		void report( Report& report ) const override;

		void follow( ) override;
	};
}
