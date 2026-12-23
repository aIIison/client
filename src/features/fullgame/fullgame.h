#pragma once

#include "callback.h"
#include "config.h"
#include "events.h"
#include "bridge/save_redirect.h"
#include "store.h"
#include "run/timer.h"
#include "triggers/triggers.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the fullgame timer: one run across many maps, started and ended by its
// category's rules, split on map changes (the autosplitter) and counted in
// game ticks, so loads and pauses add nothing (load removal), except a pause
// on sp_a1_wakeup in a single player run: the rules time that pause
// (Betsrighter's console pause), so its frame time counts. Attempts go to
// the store as category "fullgame:<id>" under the run's first map, so PBs,
// golds and splits are kept per category. Demos come from the automatic demo
// recorder, which already records every map, and the rules time a run by
// them: a level counts from its demo's first tick when that comes after the
// level's start (on_demo_start), so the run's time is its demos'. A coop
// level counts as rules.portal2.sr times it instead: from coop_level_resume
// (the load fade is over) to coop_level_transition (the end video starts),
// or to level_end for a level left without one (coop_rules). No UI;
// FullgameHud shows it and the LiveSplit bridge (3.8) reads it. Everything
// runs on the game thread and nothing allocates per frame.
namespace p2sr::fullgame {
	// what a start or end rule watches (docs/triggers.md's rule kinds of the
	// same names).
	enum class rule_kind_t : std::uint8_t {
		entity,  // an entity receives an input on the map
		load,    // the map's level starts
		end,     // the map's level ends with a change to another map; a death or a reload of the same map isn't one
	};

	// a start or end rule on one map. A start rule only starts a run that
	// isn't going (SAR's START): reloading the first map doesn't restart
	// one, the reset key does.
	struct rule_t {
		rule_kind_t m_kind;
		const char* m_map;
		const char* m_target_name;  // entity only
		const char* m_input_name;   // entity only
		const char* m_parameter;    // entity only; null: any parameter
	};

	inline constexpr rule_t input_rule( const char* map, const char* target_name, const char* input_name,
	                                    const char* parameter = nullptr ) noexcept {
		return { rule_kind_t::entity, map, target_name, input_name, parameter };
	}

	inline constexpr rule_t load_rule( const char* map ) noexcept {
		return { rule_kind_t::load, map, nullptr, nullptr, nullptr };
	}

	inline constexpr rule_t map_end_rule( const char* map ) noexcept {
		return { rule_kind_t::end, map, nullptr, nullptr, nullptr };
	}

	inline constexpr std::size_t max_end_rules{ 2 };

	// the one map whose paused time a single player run counts.
	inline constexpr const char* wakeup_map{ "sp_a1_wakeup" };

	// how a category's run is played: alone, with an online partner, or
	// alone in splitscreen (Solo Co-op).
	enum class session_t : std::uint8_t {
		single_player,
		coop,
		splitscreen,
	};

	// one category. The list follows speedrun.com's Portal 2 boards, full
	// game and per level (Single Player chapters, Coop courses, Solo Co-op;
	// api/v1/games/portal_2 read 2026-12-01), and the rules come from
	// the timing section of rules.portal2.sr ("Portal 2", Timing) and
	// srconfigs' chapter_cats/portal2.cfg (Unlicense).
	struct category_t {
		const char*  m_id;         // the fullgame_category choice's id; the store key is "fullgame:<id>"
		const char*  m_name;       // the choice's label, after speedrun.com's category and level
		const char*  m_first_map;  // where the run starts; the store keeps it under this map
		bool         m_coop;       // played on the coop maps and timed as coop, Solo Co-op too
		session_t    m_session;
		bool         m_experimental;  // offered only with fullgame_experimental on
		bool         m_menu_timed;    // time spent at the main menu counts (SLA)
		bool         m_start_choice;  // starts as fullgame_start says (single player's three starts); else on m_start
		rule_t       m_start;
		std::int32_t m_start_ticks;  // the run's time when m_start fires
		std::array< rule_t, max_end_rules > m_ends;
		std::size_t                         m_end_count;
		bool                                m_every_end;  // the run ends once every end rule fired, at the last one
	};

	// rules.portal2.sr, single player: timing begins when the player gains
	// control at the start of Container Ride, on camera_intro.TeleportToView.
	inline constexpr rule_t sp_start{ input_rule( "sp_a1_intro1", "camera_intro", "TeleportToView" ) };

	// rules.portal2.sr, single player: a run may also start from a save, with
	// a fixed time: the Container Ride save at 16868 ticks on
	// camera_1.TeleportPlayerToProxy, the Vault save at 18980 ticks on
	// @glados.RunScriptCode(GladosRelaxationVaultPowerUp()). Both inputs fire
	// in a new game too, about that long in, so the same rule in a new game
	// gives the same legal time.
	inline constexpr rule_t container_ride_start{ input_rule( "sp_a1_intro1", "camera_1", "TeleportPlayerToProxy" ) };
	inline constexpr rule_t vault_start{
	    input_rule( "sp_a1_intro1", "@glados", "RunScriptCode", "GladosRelaxationVaultPowerUp()" ) };

	// rules.portal2.sr, single player: timing ends when the player shoots the
	// moon in Finale 4, on @glados.RunScriptCode(BBPortalPlaced()).
	inline constexpr rule_t sp_end{ input_rule( "sp_a4_finale4", "@glados", "RunScriptCode", "BBPortalPlaced()" ) };

	// rules.portal2.sr, cooperative: the run begins when the players are
	// teleported to the droppers, on teleport_start.Enable (the calibration
	// course, mp_coop_start).
	inline constexpr rule_t coop_start{ input_rule( "mp_coop_start", "teleport_start", "Enable" ) };

	// rules.portal2.sr, cooperative: a run ending in course 5 ends when the
	// cutscene starts, on vault-movie_outro.PlayMovieForAllPlayers (the
	// course's last map, Vault Entrance).
	inline constexpr rule_t coop_course_5_end{
	    input_rule( "mp_coop_paint_longjump_intro", "vault-movie_outro", "PlayMovieForAllPlayers" ) };

	// rules.portal2.sr, cooperative: a run ending in course 6 ends when the
	// cutscene starts, on movie_outro.PlayMovieForAllPlayers (the course's
	// last map, Crazier Box).
	inline constexpr rule_t coop_course_6_end{
	    input_rule( "mp_coop_paint_crazy_box", "movie_outro", "PlayMovieForAllPlayers" ) };

	// chapter 6 starts after Long Fall, which the rules count as a fixed
	// 4666 ticks (srconfigs' chapter_cats/portal2.cfg).
	inline constexpr std::int32_t long_fall_ticks{ 4666 };

	namespace detail {
		// a single player full game category: started as fullgame_start says.
		constexpr category_t sp_run( const char* id, const char* name, bool sla, const rule_t& end ) noexcept {
			return { id,      name, "sp_a1_intro1", false, session_t::single_player, sla, sla, true, sp_start, 0,
			         { end }, 1,    false };
		}

		// a single player chapter from chapter 2 on: from its first map's load
		// to its last map's end (chapter 9: the moon shot).
		constexpr category_t sp_chapter( const char* id, const char* name, bool sla, const char* first_map,
		                                 std::int32_t start_ticks, const rule_t& end ) noexcept {
			return { id,
			         name,
			         first_map,
			         false,
			         session_t::single_player,
			         sla,
			         sla,
			         false,
			         load_rule( first_map ),
			         start_ticks,
			         { end },
			         1,
			         false };
		}

		// a coop full game category, online or Solo Co-op.
		constexpr category_t coop_run( const char* id, const char* name, bool solo, const rule_t& end,
		                               const rule_t& other_end, std::size_t end_count ) noexcept {
			return { id,
			         name,
			         "mp_coop_start",
			         true,
			         solo ? session_t::splitscreen : session_t::coop,
			         false,
			         false,
			         false,
			         coop_start,
			         0,
			         { end, other_end },
			         end_count,
			         end_count > 1 };
		}

		// a coop course, online or Solo Co-op: from its first map's load to
		// its last map's end (courses 5 and 6: their outros).
		constexpr category_t course( const char* id, const char* name, bool solo, const char* first_map,
		                             const rule_t& end ) noexcept {
			return { id,
			         name,
			         first_map,
			         true,
			         solo ? session_t::splitscreen : session_t::coop,
			         false,
			         false,
			         false,
			         load_rule( first_map ),
			         0,
			         { end },
			         1,
			         false };
		}
	}

	// Single Player: SLA times menuing, and the client replaces the stock
	// menu, so it and its chapters are experimental and off by default
	// (decisions log, 2026-11-28). The coop categories allow SLA too, but
	// coop is timed per level, so the menu never counts. Solo Co-op (full
	// game and courses) is timed exactly like its coop counterpart, alone in
	// splitscreen, under its own key. The first five keep their ids and
	// order, so PBs and the screens' lists carry over.
	inline constexpr category_t categories[]{
	    detail::sp_run( "sp", "Single Player: No SLA", false, sp_end ),
	    detail::coop_run( "coop_amc", "Cooperative: All Main Courses", false, coop_course_5_end, { }, 1 ),
	    detail::coop_run( "coop_any", "Cooperative: Any%", false, coop_course_5_end, { }, 1 ),
	    // course 6 may be played at any point of the run, so it ends at the
	    // later of the two outros.
	    detail::coop_run( "coop_all", "Cooperative: All Courses", false, coop_course_5_end, coop_course_6_end, 2 ),
	    detail::sp_run( "sp_sla", "Single Player: SLA", true, sp_end ),
	    detail::coop_run( "solo", "Solo Co-op", true, coop_course_5_end, { }, 1 ),

	    // chapter 1 starts as the full game does.
	    detail::sp_run( "sp_ch1", "Chapter 1: The Courtesy Call", false, map_end_rule( "sp_a2_intro" ) ),
	    detail::sp_chapter( "sp_ch2", "Chapter 2: The Cold Boot", false, "sp_a2_laser_intro", 0,
	                        map_end_rule( "sp_a2_fizzler_intro" ) ),
	    detail::sp_chapter( "sp_ch3", "Chapter 3: The Return", false, "sp_a2_sphere_peek", 0,
	                        map_end_rule( "sp_a2_pull_the_rug" ) ),
	    detail::sp_chapter( "sp_ch4", "Chapter 4: The Surprise", false, "sp_a2_column_blocker", 0,
	                        map_end_rule( "sp_a2_bts2" ) ),
	    detail::sp_chapter( "sp_ch5", "Chapter 5: The Escape", false, "sp_a2_bts3", 0, map_end_rule( "sp_a2_core" ) ),
	    detail::sp_chapter( "sp_ch6", "Chapter 6: The Fall", false, "sp_a3_01", long_fall_ticks,
	                        map_end_rule( "sp_a3_transition01" ) ),
	    detail::sp_chapter( "sp_ch7", "Chapter 7: The Reunion", false, "sp_a3_speed_ramp", 0,
	                        map_end_rule( "sp_a3_end" ) ),
	    detail::sp_chapter( "sp_ch8", "Chapter 8: The Itch", false, "sp_a4_intro", 0,
	                        map_end_rule( "sp_a4_jump_polarity" ) ),
	    detail::sp_chapter( "sp_ch9", "Chapter 9: The Part Where He Kills You", false, "sp_a4_finale1", 0, sp_end ),

	    detail::sp_run( "sp_sla_ch1", "Chapter 1 SLA: The Courtesy Call", true, map_end_rule( "sp_a2_intro" ) ),
	    detail::sp_chapter( "sp_sla_ch2", "Chapter 2 SLA: The Cold Boot", true, "sp_a2_laser_intro", 0,
	                        map_end_rule( "sp_a2_fizzler_intro" ) ),
	    detail::sp_chapter( "sp_sla_ch3", "Chapter 3 SLA: The Return", true, "sp_a2_sphere_peek", 0,
	                        map_end_rule( "sp_a2_pull_the_rug" ) ),
	    detail::sp_chapter( "sp_sla_ch4", "Chapter 4 SLA: The Surprise", true, "sp_a2_column_blocker", 0,
	                        map_end_rule( "sp_a2_bts2" ) ),
	    detail::sp_chapter( "sp_sla_ch5", "Chapter 5 SLA: The Escape", true, "sp_a2_bts3", 0,
	                        map_end_rule( "sp_a2_core" ) ),
	    detail::sp_chapter( "sp_sla_ch6", "Chapter 6 SLA: The Fall", true, "sp_a3_01", long_fall_ticks,
	                        map_end_rule( "sp_a3_transition01" ) ),
	    detail::sp_chapter( "sp_sla_ch7", "Chapter 7 SLA: The Reunion", true, "sp_a3_speed_ramp", 0,
	                        map_end_rule( "sp_a3_end" ) ),
	    detail::sp_chapter( "sp_sla_ch8", "Chapter 8 SLA: The Itch", true, "sp_a4_intro", 0,
	                        map_end_rule( "sp_a4_jump_polarity" ) ),
	    detail::sp_chapter( "sp_sla_ch9", "Chapter 9 SLA: The Part Where He Kills You", true, "sp_a4_finale1", 0,
	                        sp_end ),

	    detail::course( "coop_c1", "Course 1: Team Building", false, "mp_coop_doors",
	                    map_end_rule( "mp_coop_teambts" ) ),
	    detail::course( "coop_c2", "Course 2: Mass and Velocity", false, "mp_coop_fling_3",
	                    map_end_rule( "mp_coop_fan" ) ),
	    detail::course( "coop_c3", "Course 3: Hard-Light Surfaces", false, "mp_coop_wall_intro",
	                    map_end_rule( "mp_coop_wall_5" ) ),
	    detail::course( "coop_c4", "Course 4: Excursion Funnels", false, "mp_coop_tbeam_redirect",
	                    map_end_rule( "mp_coop_tbeam_end" ) ),
	    detail::course( "coop_c5", "Course 5: Mobility Gels", false, "mp_coop_paint_come_along", coop_course_5_end ),
	    detail::course( "coop_c6", "Course 6: Art Therapy", false, "mp_coop_separation_1", coop_course_6_end ),

	    detail::course( "solo_c1", "Solo Co-op Course 1: Team Building", true, "mp_coop_doors",
	                    map_end_rule( "mp_coop_teambts" ) ),
	    detail::course( "solo_c2", "Solo Co-op Course 2: Mass and Velocity", true, "mp_coop_fling_3",
	                    map_end_rule( "mp_coop_fan" ) ),
	    detail::course( "solo_c3", "Solo Co-op Course 3: Hard-Light Surfaces", true, "mp_coop_wall_intro",
	                    map_end_rule( "mp_coop_wall_5" ) ),
	    detail::course( "solo_c4", "Solo Co-op Course 4: Excursion Funnels", true, "mp_coop_tbeam_redirect",
	                    map_end_rule( "mp_coop_tbeam_end" ) ),
	    detail::course( "solo_c5", "Solo Co-op Course 5: Mobility Gels", true, "mp_coop_paint_come_along",
	                    coop_course_5_end ),
	    detail::course( "solo_c6", "Solo Co-op Course 6: Art Therapy", true, "mp_coop_separation_1",
	                    coop_course_6_end ),
	};

	inline constexpr std::size_t category_count{ sizeof( categories ) / sizeof( categories[ 0 ] ) };

	// the category runs start in until the player picks another.
	inline constexpr const char* default_category{ "sp" };

	// single player's three starts, which the rules allow for the full game
	// and chapter 1 (the fullgame_start choice): a new game, or a save
	// loaded with the time the rules give it. The save names are the
	// client's own saves'.
	struct start_choice_t {
		const char*  m_id;     // the fullgame_start choice's id
		const char*  m_name;   // its label
		rule_t       m_rule;   // what starts the run
		std::int32_t m_ticks;  // the run's time when it does
		const char*  m_save;   // the save to load; null for a new game
	};

	inline constexpr start_choice_t start_choices[]{
	    { "new_game", "New game", sp_start, 0, nullptr },
	    { "container_ride", "Container Ride save", container_ride_start, 16868, container_ride_save_name },
	    { "vault", "Vault save", vault_start, 18980, vault_save_name },
	};

	inline constexpr std::size_t start_choice_count{ sizeof( start_choices ) / sizeof( start_choices[ 0 ] ) };

	// a new game until the player picks a save: it needs nothing set up.
	inline constexpr const char* default_start{ "new_game" };

	// the setups a single player chapter run starts with, as
	// srconfigs gives them: betsrighter (the player takes no damage, the
	// state a full game run carries out of sp_a1_wakeup) for chapters 2 to
	// 9, and chapter 9's crouch fly (the funnel fly carried over from
	// Repulsion Polarity). speedrun.com keeps each as a board variable.
	struct chapter_setup_t {
		bool m_betsrighter;
		bool m_fly;

		bool any( ) const noexcept {
			return m_betsrighter || m_fly;
		}
	};

	// the settings the timer adds.
	inline constexpr const char* category_setting{ "fullgame_category" };
	inline constexpr const char* betsrighter_setting{ "fullgame_chapter_betsrighter" };
	inline constexpr const char* fly_setting{ "fullgame_chapter_fly" };
	inline constexpr const char* chapter_splits_setting{ "fullgame_chapter_splits" };
	inline constexpr const char* experimental_setting{ "fullgame_experimental" };
	inline constexpr const char* start_setting{ "fullgame_start" };

	// how a run of a category begins, for the screens and the reset key:
	// the map or the save to load, and the session it needs.
	struct start_plan_t {
		const char* m_map;   // the map to load; null when a save is loaded
		const char* m_save;  // the save to load; null when a map is
		session_t   m_session;
	};

	// ---- free functions, for the tests --------------------------------------------

	// the category with this id (ASCII case ignored); null for an unknown id,
	// and for an experimental one unless experimental is set.
	const category_t* find_category( const char* id, bool experimental ) noexcept;

	// the start choice with this id (ASCII case ignored); null for an unknown one.
	const start_choice_t* find_start_choice( const char* id ) noexcept;

	// the rule that starts a category's run, and the run's time when it
	// fires: the start choice's for single player's full game and chapter 1,
	// else the category's own.
	const rule_t& start_rule( const category_t& category, const start_choice_t& choice ) noexcept;
	std::int32_t  start_ticks( const category_t& category, const start_choice_t& choice ) noexcept;

	// how a run of the category begins with this start choice.
	start_plan_t start_plan( const category_t& category, const start_choice_t& choice ) noexcept;

	// the console line that loads a save out of challenge mode:
	// "sv_bonus_challenge 0; load <save>". `load` keeps sv_bonus_challenge
	// as it is, and a challenge mode chamber leaves it on at the menu, so
	// the save would load as a chamber: the game's CM timer starts, the HUD
	// shows challenge mode and the Restart key restarts a chamber. false
	// when it doesn't fit in size, or the name could end the command early
	// (a ';', a quote or a line break).
	bool load_line( const char* save, char* out, std::size_t size ) noexcept;

	// the store key: "fullgame:<id>", then "_bets" and "_fly" for a chapter
	// run's setups, so each board variable keeps its own PBs.
	void store_category( const category_t& category, char* out, std::size_t size,
	                     const chapter_setup_t& setup = { } ) noexcept;

	// what a run of the category starts with: betsrighter for single player
	// chapters 2 to 9, the fly for chapter 9, each when its setting is on;
	// nothing for a full game, chapter 1 or coop.
	chapter_setup_t chapter_setup( const category_t& category, bool betsrighter, bool fly ) noexcept;

	// the chapter a map belongs to (single player chapters 1 to 9, coop
	// courses 1 to 6); 0 for a map outside every chapter (coop's calibration
	// course and lobbies), which belongs to the chapter played before it.
	std::uint8_t map_chapter( const char* map ) noexcept;

	// what a split is called: the map's display name, else its file name. A
	// chapter split is named after the chapter, else after the map it started on.
	void map_split_name( const char* map, char* out, std::size_t size ) noexcept;
	void chapter_split_name( std::uint8_t chapter, bool coop, const char* first_map, char* out,
	                         std::size_t size ) noexcept;

	// a split name that isn't taken yet in splits: name, else "name (2)",
	// "name (3)", ... (the coop lobby comes back between courses).
	void unique_split_name( const timer::live_split_t* splits, std::size_t count, const char* name, char* out,
	                        std::size_t size ) noexcept;

	// the triggers matcher's set for one rule on its map: one rule of the
	// same kind that starts the matcher's run, which is how the matcher
	// reports a match.
	triggers::trigger_set_t rule_set( const rule_t& rule );

	// ---- the timer ------------------------------------------------------------------

	// a fullgame run's demos playing back as one list: the demo that
	// plays (from 0) and the demo player's tick in it.
	struct watched_t {
		std::size_t  m_demo;
		std::int32_t m_tick;
	};

	// what a demo of a watched run adds to its time, as the run's own timer
	// counted it: the run's time before the demo, then the demo's ticks past
	// m_skip, up to m_ticks. m_skip is below 0 where the rules count more
	// than the demo holds (a save start's time, a cutscene's fixed one).
	// m_map is the demo's map, from its header; empty when unknown.
	struct demo_time_t {
		std::int32_t m_before{ };
		std::int32_t m_skip{ };
		std::int32_t m_ticks{ };
		std::string  m_map{ };
	};

	// a watched run's time through its demos (fullgame_screen's
	// watch_bounds): its time at the first demo's tick 0, each demo's share,
	// and where it ends: in demo m_end_demo, m_end_tick into that demo's
	// share.
	struct watch_bounds_t {
		std::int32_t m_start_ticks{ };
		std::int32_t m_end_demo{ -1 };  // -1: the demos don't show the end
		std::int32_t m_end_tick{ };

		// one per demo; a demo past them counts its own tick.
		std::vector< demo_time_t > m_times;
	};

	// asked on each frame of a watch, on the game thread; false once the
	// demos stopped, which ends the watch.
	using watched_poll_fn_t = bool ( * )( void* context, watched_t& run );

	struct fullgame_sources_t {
		Events* m_events;
		Store*  m_store;   // may be null: nothing is recorded or compared
		Config* m_config;  // may be null: the default category and start, split per map

		// wall clock for the attempt's start timestamp only, never for times;
		// null uses the system clock.
		std::int64_t ( *m_unix_time )( );

		// gives the local player the chapter's setups on the server;
		// null gives nothing. false, with why, when it couldn't.
		bool ( *m_give_setup )( void* context, const chapter_setup_t& setup, const char*& why ){ };
		void* m_give_context{ };

		// run mode's reasons a run doesn't count (run_mode::counting_reasons
		// of the badge), read every frame a map is played so a setting
		// changed for a moment still marks the run, as the cm timer does.
		// null: every run counts.
		std::uint32_t ( *m_not_legal )( void* context ){ };
		void* m_not_legal_context{ };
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

		// picks single player's start (fullgame_start); a run already going
		// keeps going. false for an unknown id, which keeps the current one.
		bool set_start_choice( const char* id );

		// the Restart key's: a run going ends as a reset. false when
		// none was, or it follows a coop host, whose reset it is.
		bool reset_run( );

		const start_choice_t& start_choice( ) const noexcept {
			return *m_start_choice;
		}

		// the setups the chosen category starts with, from the settings;
		// the run going keeps the ones it started with (run_setup).
		chapter_setup_t setup( ) const noexcept;

		const chapter_setup_t& run_setup( ) const noexcept {
			return m_run_setup;
		}

		timer::timer_state_t state( ) const noexcept {
			return m_state;
		}

		// the run's time in ticks: live while running, the final time once
		// finished, 0 when idle, or the watched run's (watch( )).
		std::int32_t ticks( ) const noexcept {
			return m_ticks;
		}

		// the paused time on sp_a1_wakeup the running (or last) run counts,
		// in ticks; verifiers see it in p2sr_status and the log.
		std::int32_t wakeup_paused_ticks( ) const noexcept;

		// every reason (m_not_legal's bits) the setup had at any point of the
		// running (or last) run.
		std::uint32_t not_legal( ) const noexcept {
			return m_not_legal;
		}

		// the running (or last) run counts: run mode from start to end, and
		// a legal setup. one that doesn't is never stored, so it is no PB
		// or gold; a practice one is stored as practice, which isn't either.
		bool counts( ) const noexcept {
			return !m_practice && m_not_legal == 0 && !m_watching;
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

		// the category's sum of best: its golds, loaded with the PB
		// when a run starts, with this run's new golds unless it is practice,
		// which never sets one. its PB's splits are the route: no_time while
		// one of them has no gold, and before a first run finishes.
		std::int32_t sum_of_best( ) const noexcept;

		float interval_per_tick( ) const noexcept {
			return m_interval;
		}

		// the game is in challenge mode, where this timer has nothing to show.
		bool challenge_mode( ) const noexcept {
			return m_challenge_mode;
		}

		// why the rules can't fire (they don't on a coop guest); null when they can.
		const char* problem( ) const noexcept;

		// a coop guest whose host runs the client takes the host's run
		// (features/coop): a guest sees no entity inputs, so its rules never
		// fire. follow_start starts a run in the host's category (an unknown
		// one is refused) with the category's start time at the host's start
		// tick on the category's first map, ending any run going as a reset.
		// From then on the run is the host's: the guest's own map changes
		// don't split it, its own rules don't start or end it, and its own
		// loads don't count. The guest counts in-level ticks only until a
		// level's follow_level arrives, which sets the time to the host's.
		// false when the timer is off or not installed.
		bool follow_start( const char* category, std::int32_t tick );

		// the host's count in a level: the run's time is ticks at server
		// tick tick on map, and runs on from there while the level does.
		// For the level the guest is in, or the one it loads next. false
		// unless a followed run is going.
		bool follow_level( std::int32_t ticks, std::int32_t tick, const char* map );

		// the host's count at its coop_level_resume, where its level counts
		// from by the rules: as follow_level, and the guest's level
		// counts from tick on even before its own resume came. A followed
		// coop level holds its time from its start until one of the two
		// (follow_holds), so the guest's live time never runs ahead of the
		// host's.
		bool follow_resume( std::int32_t ticks, std::int32_t tick, const char* map );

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

		// a fullgame run's demos play back as one list: until poll
		// says they stopped, the time and splits are the watched run's, as
		// the HUD shows a live run's: its time from the demos' own ticks
		// (the rules time a run by its demos, so loads add nothing; the coop
		// level events don't fire in a demo, so a coop level counts all its
		// demo) from where bounds start it, a split on each map change and
		// the final one where bounds end it, which holds the final time,
		// against the category's PB and golds. the state stays idle: nothing
		// of it is ever stored or sent as a timer event, and no live run
		// starts meanwhile. a live run still going ends as a reset. false
		// while the timer is off or not installed.
		bool watch( watched_poll_fn_t poll, void* context, const watch_bounds_t& bounds );
		void stop_watching( );

		bool watching( ) const noexcept {
			return m_watching;
		}

		// the watched run's bounds, and the split that ends in its demo (the
		// run's time there, as the HUD shows it once passed): no_time for a
		// demo no split ends in, such as one followed by another of its map.
		// a jump to any demo shows the run's time and splits up to
		// it, as if the demos before it had played.
		const watch_bounds_t& watched_bounds( ) const noexcept {
			return m_watch_bounds;
		}

		std::int32_t watched_split( std::size_t demo ) const noexcept {
			return demo < m_watch_splits.size( ) ? m_watch_splits[ demo ] : no_time;
		}

		// for tests and tools: what the matchers call when a rule fires.
		void start( std::int32_t tick );
		void end_rule( std::size_t index, std::int32_t tick );

		// for tests and tools: what the events do.
		void on_map_loaded( const char* map );
		void on_level_start( std::int32_t tick );
		void on_player_spawn( std::int32_t player );
		void on_level_end( std::int32_t tick );
		void on_demo_start( std::int32_t tick );
		void on_coop_resume( std::int32_t tick );
		void on_coop_transition( std::int32_t tick );
		void on_frame( const game_state_t& state, float frame_time );
		void on_mode( run_mode_t mode );

		// the chapter's setups for the run starting on its first map.
		void give_setup( );

		// the run's coop levels count from their resume to their transition
		// (the rules' times); false for a single player category, in
		// challenge mode, on a coop guest (its run is the host's: follow_*,
		// which holds the time from its own transition) and while
		// the game can't fire both events, where a level counts from its
		// start to its end.
		bool coop_rules( ) const noexcept;

		// p2sr_status's fullgame line.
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

		// install( )'s steps.
		bool listen( );
		void add_settings( Config& config );

		static void  on_rule( void* context, std::int32_t tick );
		static void  on_setting( void* context, setting_id_t setting );
		void         read_settings( );
		void         apply_rules( );
		void         split( const char* name, std::int32_t ticks );
		void         segment_split( std::int32_t ticks );
		void         end_fired( std::size_t index, std::int32_t ticks );
		void         end( attempt_result_t result, std::int32_t ticks );
		void         map_split( const char* map, std::int32_t ticks );
		void         load_comparison( const chapter_setup_t& setup );
		void         follow_watch( const game_state_t& state );
		void         watch_map( const char* map, std::int32_t ticks, bool split );
		void         replay_watch( std::size_t demo );
		std::int32_t elapsed( std::int32_t tick ) const noexcept;
		std::int32_t extra_ticks( ) const noexcept;
		bool         coop_events( ) const noexcept;
		bool         start_at_resume( ) const noexcept;

		// a followed run's time at tick in the level it counts in.
		std::int32_t followed_ticks( std::int32_t tick ) const noexcept;

		// a followed coop level counts from its resume, as the host's does by
		// the rules; follow_count counts a followed level from ticks at tick,
		// or holds it at ticks until its resume.
		bool follow_holds( ) const noexcept;
		void follow_count( std::int32_t ticks, std::int32_t tick );

		std::atomic_bool m_enabled{ true };

		fullgame_sources_t    m_sources{ };
		const category_t*     m_category{ &categories[ 0 ] };
		const start_choice_t* m_start_choice{ &start_choices[ 0 ] };
		bool                  m_load_removal{ true };
		bool                  m_chapter_splits{ };
		setting_id_t          m_category_setting{ invalid_setting };
		setting_id_t          m_chapters_setting{ invalid_setting };
		setting_id_t          m_experimental_setting{ invalid_setting };
		setting_id_t          m_start_setting{ invalid_setting };
		setting_id_t          m_betsrighter_setting{ invalid_setting };
		setting_id_t          m_fly_setting{ invalid_setting };

		// the chapter setups: the run's, and a first map load that
		// waits for its level to start to give them.
		chapter_setup_t m_run_setup{ };
		bool            m_setup_pending{ };
		bool            m_listening{ };

		rule_matcher_t m_start_matcher;
		rule_matcher_t m_end_matcher;

		// the game.
		char  m_map[ max_store_map ]{ };
		float m_interval{ default_interval_per_tick };
		bool  m_challenge_mode{ };
		bool  m_coop{ };
		bool  m_guest{ };  // a coop guest: its own rules don't run (the host's run comes over the coop link)
		bool  m_practice_mode{ };

		// the level counts: between level_start and level_end, or a coop level's resume and transition (coop_rules)
		bool m_in_level{ };
		bool m_resumed{ };  // this level's coop_level_resume came (on a followed run: or the host's, follow_resume)
		std::int32_t m_resume_tick{ };   // its tick, while m_resumed
		bool         m_transitioned{ };  // this level's coop_level_transition came

		// the tick this level's counting starts from: its start, the start rule's, or its demo's first
		std::int32_t m_level_base{ };
		bool         m_load_tail{ };  // the frame after a level start still spans the load

		// the run.
		timer::timer_state_t m_state{ timer::timer_state_t::idle };
		std::int32_t         m_ticks{ };
		std::int32_t         m_level_ticks{ };  // finished levels and the start time, in ticks

		// loads (without load removal), the menu (SLA) and paused time on Wakeup, by frame time
		double        m_extra_seconds{ };
		double        m_wakeup_paused_seconds{ };  // the part of m_extra_seconds paused on sp_a1_wakeup
		std::int64_t  m_started_at{ };
		bool          m_practice{ };
		std::uint32_t m_not_legal{ };  // every reason this run had (counts( ))
		bool          m_run_coop{ };
		std::uint32_t m_ends_fired{ };                    // bit per end rule
		char          m_segment_map[ max_store_map ]{ };  // where the current split began
		std::uint8_t  m_segment_chapter{ };

		// a map end rule's map ended: the run ends there if the next map is
		// another one (the rule's index and the run's time at the end).
		bool         m_end_pending{ };
		std::size_t  m_end_pending_index{ };
		std::int32_t m_end_pending_ticks{ };

		// a followed run (follow_start): the host's latest count, for the
		// level on m_follow_map, and the count this level runs on: the
		// host's once it came, else the guest's own from its level start (a
		// coop level's from its resume, follow_count).
		bool         m_following{ };
		bool         m_follow_set{ };
		std::int32_t m_follow_ticks{ };
		std::int32_t m_follow_tick{ };
		char         m_follow_map[ max_store_map ]{ };
		bool         m_counting{ };
		std::int32_t m_count_ticks{ };
		std::int32_t m_count_tick{ };

		// a watched run (watch( )): its poll, bounds, the map of the demo that
		// played last, and the list's time at the run's end once its demo
		// played (no_time before) and whether it is past it.
		bool                        m_watching{ };
		watched_poll_fn_t           m_watch_poll{ };
		void*                       m_watch_context{ };
		watch_bounds_t              m_watch_bounds{ };
		char                        m_watch_map[ max_store_map ]{ };
		std::int32_t                m_watch_end{ no_time };
		bool                        m_watch_ended{ };
		std::size_t                 m_watch_demo{ };  // the list's demo that played last
		std::vector< std::int32_t > m_watch_splits;   // watched_split's, per demo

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
