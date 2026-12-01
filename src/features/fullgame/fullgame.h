#pragma once

#include "config.h"
#include "events.h"
#include "store.h"
#include "timer/timer.h"
#include "triggers/triggers.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

// the fullgame timer: one run across many maps, started and ended by its
// category's rules, split on map changes (the autosplitter) and counted in
// game ticks, so loads and pauses add nothing (load removal). Attempts go to
// the store as category "fullgame:<id>" under the run's first map, so PBs,
// golds and splits are kept per category. Demos come from the automatic demo
// recorder, which already records every map. No UI; FullgameHud shows it and
// the LiveSplit bridge (3.8) reads it. Everything runs on the game thread and
// nothing allocates per frame.
namespace p2sr::fullgame {
	// a start or end rule: one entity input on one map. Fullgame rules are all
	// of this kind (docs/triggers.md's "entity" rule); the triggers matcher
	// matches them.
	struct rule_t {
		const char* m_map;
		const char* m_target_name;
		const char* m_input_name;
		const char* m_parameter;  // null: any parameter
	};

	inline constexpr std::size_t max_end_rules{ 2 };

	// one category. The list follows speedrun.com's Portal 2 full game
	// categories (api/v1/games/portal_2/categories, read 2026-11-28), and the
	// rules come from the timing section of their rules page,
	// rules.portal2.sr/#portal-2 ("Timing").
	struct category_t {
		const char*                         m_id;         // the fullgame_category choice's id; the store key is "fullgame:<id>"
		const char*                         m_name;       // speedrun.com's category and subcategory; the choice's label
		const char*                         m_first_map;  // where the run starts; the store keeps it under this map
		bool                                m_coop;
		bool                                m_experimental;  // offered only with fullgame_experimental on
		bool                                m_menu_timed;    // time spent at the main menu counts (SLA)
		rule_t                              m_start;
		std::array< rule_t, max_end_rules > m_ends;
		std::size_t                         m_end_count;
		bool                                m_every_end;  // the run ends once every end rule fired, at the last one
	};

	// rules.portal2.sr, single player: timing begins when the player gains
	// control at the start of Container Ride, on camera_intro.TeleportToView.
	// The rules also allow starting from a Vault or Container Ride save with a
	// fixed offset; those starts aren't offered, since the same inputs fire
	// during a normal new game.
	inline constexpr rule_t sp_start{ "sp_a1_intro1", "camera_intro", "TeleportToView", nullptr };

	// rules.portal2.sr, single player: timing ends when the player shoots the
	// moon in Finale 4, on @glados.RunScriptCode(BBPortalPlaced()).
	inline constexpr rule_t sp_end{ "sp_a4_finale4", "@glados", "RunScriptCode", "BBPortalPlaced()" };

	// rules.portal2.sr, cooperative: the run begins when the players are
	// teleported to the droppers, on teleport_start.Enable (the calibration
	// course, mp_coop_start).
	inline constexpr rule_t coop_start{ "mp_coop_start", "teleport_start", "Enable", nullptr };

	// rules.portal2.sr, cooperative: a run ending in course 5 ends when the
	// cutscene starts, on vault-movie_outro.PlayMovieForAllPlayers (the
	// course's last map, Vault Entrance).
	inline constexpr rule_t coop_course_5_end{ "mp_coop_paint_longjump_intro", "vault-movie_outro", "PlayMovieForAllPlayers", nullptr };

	// rules.portal2.sr, cooperative: a run ending in course 6 ends when the
	// cutscene starts, on movie_outro.PlayMovieForAllPlayers (the course's
	// last map, Crazier Box).
	inline constexpr rule_t coop_course_6_end{ "mp_coop_paint_crazy_box", "movie_outro", "PlayMovieForAllPlayers", nullptr };

	// Solo Co-op (a miscellaneous category, AMC's rules in splitscreen) isn't
	// listed: it is timed exactly like coop_amc. Single Player: SLA times
	// menuing, and the client replaces the stock menu, so it is experimental
	// and off by default (decisions log, 2026-11-28). The coop categories
	// allow SLA too, but coop is timed per level, so the menu never counts.
	inline constexpr category_t categories[]{
	    { "sp", "Single Player: No SLA", "sp_a1_intro1", false, false, false, sp_start, { sp_end }, 1, false },
	    { "coop_amc", "Cooperative: All Main Courses", "mp_coop_start", true, false, false, coop_start, { coop_course_5_end }, 1, false },
	    { "coop_any", "Cooperative: Any%", "mp_coop_start", true, false, false, coop_start, { coop_course_5_end }, 1, false },
	    // course 6 may be played at any point of the run, so it ends at the
	    // later of the two outros.
	    { "coop_all", "Cooperative: All Courses", "mp_coop_start", true, false, false, coop_start, { coop_course_5_end, coop_course_6_end }, 2, true },
	    { "sp_sla", "Single Player: SLA", "sp_a1_intro1", false, true, true, sp_start, { sp_end }, 1, false },
	};

	inline constexpr std::size_t category_count{ sizeof( categories ) / sizeof( categories[ 0 ] ) };

	// the category runs start in until the player picks another.
	inline constexpr const char* default_category{ "sp" };

	// the settings the timer adds.
	inline constexpr const char* category_setting{ "fullgame_category" };
	inline constexpr const char* chapter_splits_setting{ "fullgame_chapter_splits" };
	inline constexpr const char* experimental_setting{ "fullgame_experimental" };

	// ---- free functions, for the tests --------------------------------------------

	// the category with this id (ASCII case ignored); null for an unknown id,
	// and for an experimental one unless experimental is set.
	const category_t* find_category( const char* id, bool experimental ) noexcept;

	// the store key: "fullgame:<id>".
	void store_category( const category_t& category, char* out, std::size_t size ) noexcept;

	// the chapter a map belongs to (single player chapters 1 to 9, coop
	// courses 1 to 6); 0 for a map outside every chapter (coop's calibration
	// course and lobbies), which belongs to the chapter played before it.
	std::uint8_t map_chapter( const char* map ) noexcept;

	// what a split is called: the map's display name, else its file name. A
	// chapter split is named after the chapter, else after the map it started on.
	void map_split_name( const char* map, char* out, std::size_t size ) noexcept;
	void chapter_split_name( std::uint8_t chapter, bool coop, const char* first_map, char* out, std::size_t size ) noexcept;

	// a split name that isn't taken yet in splits: name, else "name (2)",
	// "name (3)", ... (the coop lobby comes back between courses).
	void unique_split_name( const timer::live_split_t* splits, std::size_t count, const char* name, char* out, std::size_t size ) noexcept;

	// the triggers matcher's set for one rule on its map: one entity rule that
	// starts the matcher's run, which is how the matcher reports a match.
	triggers::trigger_set_t rule_set( const rule_t& rule );

	// ---- the timer ------------------------------------------------------------------

	struct fullgame_sources_t {
		Events* m_events;
		Store*  m_store;   // may be null: nothing is recorded or compared
		Config* m_config;  // may be null: the default category, split per map

		// wall clock for the attempt's start timestamp only, never for times;
		// null uses the system clock.
		std::int64_t ( *m_unix_time )( );
	};

	class Timer {
	public:
		Timer( ) = default;
		~Timer( );
		Timer( const Timer& )            = delete;
		Timer& operator=( const Timer& ) = delete;

		// listens to the events and adds the settings; false when a listener
		// couldn't be added.
		bool install( const fullgame_sources_t& sources );
		void remove( );

		bool installed( ) const noexcept {
			return m_sources.m_events != nullptr;
		}

		// the autosplitter row: off, no new run starts; one already running still ends.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool enabled( ) const noexcept {
			return m_enabled.load( std::memory_order_relaxed );
		}

		// the load_removal row: off, the time between maps counts as it passes
		// (frame time), as it would on a wall clock.
		void set_load_removal( bool removal ) noexcept {
			m_load_removal = removal;
		}

		// splits once per chapter instead of on every map change.
		void set_chapter_splits( bool chapters ) noexcept {
			m_chapter_splits = chapters;
		}

		// picks the category; a run already going ends as a reset when it
		// changes. false for an unknown id (or an experimental one without
		// experimental), which keeps the current category.
		bool set_category( const char* id, bool experimental );

		const category_t& category( ) const noexcept {
			return *m_category;
		}

		timer::timer_state_t state( ) const noexcept {
			return m_state;
		}

		// the run's time in ticks: live while running, the final time once
		// finished, 0 when idle.
		std::int32_t ticks( ) const noexcept {
			return m_ticks;
		}

		// the PB's final time for this category; no_time without one.
		std::int32_t pb_ticks( ) const noexcept {
			return m_pb_ticks;
		}

		const timer::live_split_t* splits( ) const noexcept {
			return m_splits.data( );
		}

		std::size_t split_count( ) const noexcept {
			return m_split_count;
		}

		float interval_per_tick( ) const noexcept {
			return m_interval;
		}

		// the game is in challenge mode, where this timer has nothing to show.
		bool challenge_mode( ) const noexcept {
			return m_challenge_mode;
		}

		// why the rules can't fire (a coop guest doesn't see entity inputs); null when they can.
		const char* problem( ) const noexcept;

		// a coop guest whose host runs the client takes the host's run (#237,
		// features/coop): a guest sees no entity inputs, so its rules never
		// fire. follow_start starts a run in the host's category (an unknown
		// one is refused) with time 0 at the host's start tick on the
		// category's first map, ending any run going as a reset. From then
		// on the run is the host's: the guest's own map changes don't split
		// it, its own rules don't start or end it, and its own loads don't
		// count. The guest counts in-level ticks only until a level's
		// follow_level arrives, which sets the time to the host's. false
		// when the timer is off or not installed.
		bool follow_start( const char* category, std::int32_t tick );

		// the host's count in a level: the run's time is ticks at server
		// tick tick on map, and runs on from there while the level does.
		// For the level the guest is in, or the one it loads next. false
		// unless a followed run is going.
		bool follow_level( std::int32_t ticks, std::int32_t tick, const char* map );

		// the host's split: its name and the run's time at it. false unless
		// a followed run is going.
		bool follow_split( const char* name, std::int32_t ticks );

		// the host's end of the run with its final time; not finished is a
		// reset. The category setting applies again afterwards. false unless
		// a followed run is going.
		bool follow_stop( std::int32_t ticks, bool finished );

		// the running (or last) run follows a coop host.
		bool following( ) const noexcept {
			return m_following;
		}

		// for tests and tools: what the matchers call when a rule fires.
		void start( std::int32_t tick );
		void end_rule( std::size_t index, std::int32_t tick );

		// for tests and tools: what the events do.
		void on_map_loaded( const char* map );
		void on_level_start( std::int32_t tick );
		void on_level_end( std::int32_t tick );
		void on_frame( const game_state_t& state, float frame_time );
		void on_mode( run_mode_t mode );

		// p2sr_status's fullgame line.
		using print_fn_t = void ( * )( void* context, const char* line );
		void print_status( print_fn_t print, void* context ) const;

	private:
		// one matcher per rule: a fullgame run spans maps, while a matcher's
		// run lasts one set, so each matcher holds the one rule the current
		// map has (a map has at most one start and one end rule) and reports
		// it through its start call.
		struct rule_matcher_t {
			triggers::Matcher m_matcher;
			Timer*            m_timer{ };
			bool              m_start{ };  // the start rule; else the end rule m_end
			std::size_t       m_end{ };
		};

		static void  on_setting( void* context, setting_id_t setting );
		void         read_settings( );
		void         apply_rules( );
		void         split( const char* name, std::int32_t ticks );
		void         segment_split( std::int32_t ticks );
		void         end( attempt_result_t result, std::int32_t ticks );
		std::int32_t elapsed( std::int32_t tick ) const noexcept;
		std::int32_t extra_ticks( ) const noexcept;

		// a followed run's time at tick in the level it counts in.
		std::int32_t followed_ticks( std::int32_t tick ) const noexcept;

		std::atomic_bool m_enabled{ true };

		fullgame_sources_t m_sources{ };
		const category_t*  m_category{ &categories[ 0 ] };
		bool               m_load_removal{ true };
		bool               m_chapter_splits{ };
		setting_id_t       m_category_setting{ invalid_setting };
		setting_id_t       m_chapters_setting{ invalid_setting };
		setting_id_t       m_experimental_setting{ invalid_setting };
		bool               m_listening{ };

		rule_matcher_t m_start_matcher;
		rule_matcher_t m_end_matcher;

		// the game.
		char         m_map[ max_store_map ]{ };
		float        m_interval{ default_interval_per_tick };
		bool         m_challenge_mode{ };
		bool         m_coop{ };
		bool         m_practice_mode{ };
		bool         m_in_level{ };    // between level_start and level_end
		std::int32_t m_level_base{ };  // the tick this level's counting starts from
		bool         m_load_tail{ };   // the frame after a level start still spans the load

		// the run.
		timer::timer_state_t m_state{ timer::timer_state_t::idle };
		std::int32_t         m_ticks{ };
		std::int32_t         m_level_ticks{ };    // finished levels, in ticks
		double               m_extra_seconds{ };  // loads (without load removal) and the menu (SLA), by frame time
		std::int64_t         m_started_at{ };
		bool                 m_practice{ };
		bool                 m_run_coop{ };
		std::uint32_t        m_ends_fired{ };                    // bit per end rule
		char                 m_segment_map[ max_store_map ]{ };  // where the current split began
		std::uint8_t         m_segment_chapter{ };

		// a followed run (follow_start): the host's latest count, for the
		// level on m_follow_map, and the count this level runs on: the
		// host's once it came, else the guest's own from its level start.
		bool         m_following{ };
		bool         m_follow_set{ };
		std::int32_t m_follow_ticks{ };
		std::int32_t m_follow_tick{ };
		char         m_follow_map[ max_store_map ]{ };
		bool         m_counting{ };
		std::int32_t m_count_ticks{ };
		std::int32_t m_count_tick{ };

		// the comparison, loaded from the store when a run starts.
		std::int32_t                            m_pb_ticks{ no_time };
		std::array< split_t, max_store_splits > m_pb_splits{ };
		std::size_t                             m_pb_split_count{ };
		std::array< split_t, max_store_splits > m_golds{ };
		std::size_t                             m_gold_count{ };

		std::array< timer::live_split_t, max_store_splits > m_splits{ };
		std::size_t                                         m_split_count{ };
	};
}
