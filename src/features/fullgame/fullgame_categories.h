#pragma once

#include "bridge/save_redirect.h"
#include "run/timer.h"
#include "triggers/triggers.h"

#include <array>
#include <cstddef>
#include <cstdint>

// the fullgame categories: what each is called, how a run of it starts and what ends it. the list follows
// speedrun.com's Portal 2 boards, and the rules come from rules.portal2.sr ("Portal 2", Timing).
namespace p2sr::fullgame {
	// what a start or end rule watches (docs/triggers.md has the same kinds).
	enum class rule_kind_t : std::uint8_t {
		entity,  // an entity receives an input on the map
		load,    // the map's level starts
		end,     // the map's level leads on to the next one (leads_to); a death or leaving it otherwise isn't one
	};

	// a start or end rule on one map. a start rule only starts a run that isn't going (SAR's START):
	// reloading the first map doesn't restart one, the reset key does.
	struct rule_t {
		rule_kind_t m_kind;
		const char* m_map;

		// for an entity rule only.
		const char* m_target_name;
		const char* m_input_name;
		const char* m_parameter;  // null: any parameter
	};

	constexpr rule_t input_rule( const char* map, const char* target_name, const char* input_name,
	                             const char* parameter = nullptr ) noexcept {
		return { rule_kind_t::entity, map, target_name, input_name, parameter };
	}

	constexpr rule_t load_rule( const char* map ) noexcept {
		return { rule_kind_t::load, map, nullptr, nullptr, nullptr };
	}

	constexpr rule_t map_end_rule( const char* map ) noexcept {
		return { rule_kind_t::end, map, nullptr, nullptr, nullptr };
	}

	// how a category's run is played.
	enum class session_t : std::uint8_t {
		single_player,
		coop,         // with an online partner
		splitscreen,  // alone on the coop maps (Solo Co-op)
	};

	inline constexpr std::size_t max_end_rules{ 2 };

	struct category_t {
		const char* m_id;         // the fullgame_category choice's id; the store key is "fullgame:<id>"
		const char* m_name;       // the choice's label, after speedrun.com's category and level
		const char* m_first_map;  // where the run starts; the store keeps it under this map

		// how it is played and timed.
		bool      m_coop;  // on the coop maps and timed as coop, Solo Co-op too
		session_t m_session;
		bool      m_experimental;  // offered only with fullgame_experimental on
		bool      m_menu_timed;    // time spent at the main menu counts (SLA)

		// full coop runs: which courses must be played, or whether a transition may skip maps.
		std::uint8_t m_required_courses;
		bool         m_allow_skips;

		// how it starts.
		bool         m_start_choice;  // as fullgame_start says (single player's three starts); else on m_start
		rule_t       m_start;
		std::int32_t m_start_ticks;  // the run's time when m_start fires

		// how it ends.
		std::array< rule_t, max_end_rules > m_ends;
		std::size_t                         m_end_count;
		bool                                m_every_end;  // once every end rule fired, at the last one
	};

	// -- the rules of rules.portal2.sr --

	// single player begins when the player gains control at the start of Container Ride.
	inline constexpr rule_t sp_start{ input_rule( "sp_a1_intro1", "camera_intro", "TeleportToView" ) };

	// a single player run may also start from a save, with a fixed time. both inputs fire in a new game too,
	// about that long in, so the same rule in a new game gives the same legal time.
	inline constexpr rule_t container_ride_start{ input_rule( "sp_a1_intro1", "camera_1", "TeleportPlayerToProxy" ) };
	inline constexpr rule_t vault_start{
	    input_rule( "sp_a1_intro1", "@glados", "RunScriptCode", "GladosRelaxationVaultPowerUp()" ) };

	// the run's time at the Container Ride save and at the Vault save.
	inline constexpr std::int32_t container_ride_ticks{ 16868 };
	inline constexpr std::int32_t vault_ticks{ 18980 };

	// single player ends when the player shoots the moon in Finale 4.
	inline constexpr rule_t sp_end{ input_rule( "sp_a4_finale4", "@glados", "RunScriptCode", "BBPortalPlaced()" ) };

	// coop begins when the players are teleported to the droppers of the calibration course.
	inline constexpr rule_t coop_start{ input_rule( "mp_coop_start", "teleport_start", "Enable" ) };

	// a run ending in course 5 or 6 ends when the cutscene of the course's last map starts: Vault Entrance's
	// and Crazier Box's.
	inline constexpr rule_t coop_course_5_end{
	    input_rule( "mp_coop_paint_longjump_intro", "vault-movie_outro", "PlayMovieForAllPlayers" ) };
	inline constexpr rule_t coop_course_6_end{
	    input_rule( "mp_coop_paint_crazy_box", "movie_outro", "PlayMovieForAllPlayers" ) };

	// chapter 6 starts after Long Fall, which the rules count as a fixed time (srconfigs'
	// chapter_cats/portal2.cfg).
	inline constexpr std::int32_t long_fall_ticks{ 4666 };

	// -- the categories --

	namespace detail {
		// a single player full game category: started as fullgame_start says.
		constexpr category_t sp_run( const char* id, const char* name, bool sla, const rule_t& end ) noexcept {
			category_t category{ };
			category.m_id   = id;
			category.m_name = name;

			// from the first map, or a save of the first chapter.
			category.m_first_map    = "sp_a1_intro1";
			category.m_session      = session_t::single_player;
			category.m_experimental = sla;
			category.m_menu_timed   = sla;

			category.m_start_choice = true;
			category.m_start        = sp_start;

			// one rule ends it.
			category.m_ends      = { end };
			category.m_end_count = 1;

			return category;
		}

		// a single player chapter from chapter 2 on: from its first map's load to its last map's end
		// (chapter 9: the moon shot).
		constexpr category_t sp_chapter( const char* id, const char* name, bool sla, const char* first_map,
		                                 std::int32_t start_ticks, const rule_t& end ) noexcept {
			category_t category{ };
			category.m_id        = id;
			category.m_name      = name;
			category.m_first_map = first_map;

			// played alone.
			category.m_session      = session_t::single_player;
			category.m_experimental = sla;
			category.m_menu_timed   = sla;

			// from its first map's load to its end rule.
			category.m_start       = load_rule( first_map );
			category.m_start_ticks = start_ticks;

			category.m_ends      = { end };
			category.m_end_count = 1;

			return category;
		}

		// a coop course, online or Solo Co-op: from its first map's load to its last map's end (courses 5
		// and 6: their outros).
		constexpr category_t course( const char* id, const char* name, bool solo, const char* first_map,
		                             const rule_t& end ) noexcept {
			category_t category{ };
			category.m_id        = id;
			category.m_name      = name;
			category.m_first_map = first_map;

			// one player holds both robots in Solo Co-op.
			category.m_coop    = true;
			category.m_session = solo ? session_t::splitscreen : session_t::coop;

			// from its first map's load to its end rule.
			category.m_start = load_rule( first_map );

			category.m_ends      = { end };
			category.m_end_count = 1;

			return category;
		}

		// a coop full game category, online or Solo Co-op: from the calibration course on.
		constexpr category_t coop_run( const char* id, const char* name, bool solo, std::uint8_t courses ) noexcept {
			category_t category         = course( id, name, solo, "mp_coop_start", coop_course_5_end );
			category.m_start            = coop_start;
			category.m_required_courses = courses;
			category.m_allow_skips      = courses == 0;

			return category;
		}

		// All Courses: course 6 may be played at any point of the run, so it ends at the later of the two
		// outros.
		constexpr category_t all_courses( const char* id, const char* name ) noexcept {
			category_t category  = coop_run( id, name, false, 6 );
			category.m_ends      = { coop_course_5_end, coop_course_6_end };
			category.m_end_count = 2;
			category.m_every_end = true;

			return category;
		}
	}

	// in the order the screens list them; PBs are kept under the ids. SLA times menuing, and the client replaces the
	// stock menu, so single player's SLA categories are experimental and off by default; coop is timed per level, so
	// there the menu never counts. the bool: SLA for single player, Solo Co-op for coop.
	// clang-format off
	inline constexpr category_t categories[]{
	    detail::sp_run( "sp", "Single Player: No SLA", false, sp_end ),
	    detail::coop_run( "coop_amc", "Cooperative: All Main Courses", false, 5 ),
	    detail::coop_run( "coop_any", "Cooperative: Any%", false, 0 ),
	    detail::all_courses( "coop_all", "Cooperative: All Courses" ),
	    detail::sp_run( "sp_sla", "Single Player: SLA", true, sp_end ),
	    detail::coop_run( "solo", "Solo Co-op", true, 5 ),

	    // single player's chapters. chapter 1 starts as the full game does.
	    detail::sp_run( "sp_ch1", "Chapter 1: The Courtesy Call", false, map_end_rule( "sp_a2_intro" ) ),
	    detail::sp_chapter( "sp_ch2", "Chapter 2: The Cold Boot", false, "sp_a2_laser_intro", 0, map_end_rule( "sp_a2_fizzler_intro" ) ),
	    detail::sp_chapter( "sp_ch3", "Chapter 3: The Return", false, "sp_a2_sphere_peek", 0, map_end_rule( "sp_a2_pull_the_rug" ) ),
	    detail::sp_chapter( "sp_ch4", "Chapter 4: The Surprise", false, "sp_a2_column_blocker", 0, map_end_rule( "sp_a2_bts2" ) ),
	    detail::sp_chapter( "sp_ch5", "Chapter 5: The Escape", false, "sp_a2_bts3", 0, map_end_rule( "sp_a2_core" ) ),
	    detail::sp_chapter( "sp_ch6", "Chapter 6: The Fall", false, "sp_a3_01", long_fall_ticks, map_end_rule( "sp_a3_transition01" ) ),
	    detail::sp_chapter( "sp_ch7", "Chapter 7: The Reunion", false, "sp_a3_speed_ramp", 0, map_end_rule( "sp_a3_end" ) ),
	    detail::sp_chapter( "sp_ch8", "Chapter 8: The Itch", false, "sp_a4_intro", 0, map_end_rule( "sp_a4_jump_polarity" ) ),
	    detail::sp_chapter( "sp_ch9", "Chapter 9: The Part Where He Kills You", false, "sp_a4_finale1", 0, sp_end ),

	    // the same chapters with SLA.
	    detail::sp_run( "sp_sla_ch1", "Chapter 1 SLA: The Courtesy Call", true, map_end_rule( "sp_a2_intro" ) ),
	    detail::sp_chapter( "sp_sla_ch2", "Chapter 2 SLA: The Cold Boot", true, "sp_a2_laser_intro", 0, map_end_rule( "sp_a2_fizzler_intro" ) ),
	    detail::sp_chapter( "sp_sla_ch3", "Chapter 3 SLA: The Return", true, "sp_a2_sphere_peek", 0, map_end_rule( "sp_a2_pull_the_rug" ) ),
	    detail::sp_chapter( "sp_sla_ch4", "Chapter 4 SLA: The Surprise", true, "sp_a2_column_blocker", 0, map_end_rule( "sp_a2_bts2" ) ),
	    detail::sp_chapter( "sp_sla_ch5", "Chapter 5 SLA: The Escape", true, "sp_a2_bts3", 0, map_end_rule( "sp_a2_core" ) ),
	    detail::sp_chapter( "sp_sla_ch6", "Chapter 6 SLA: The Fall", true, "sp_a3_01", long_fall_ticks, map_end_rule( "sp_a3_transition01" ) ),
	    detail::sp_chapter( "sp_sla_ch7", "Chapter 7 SLA: The Reunion", true, "sp_a3_speed_ramp", 0, map_end_rule( "sp_a3_end" ) ),
	    detail::sp_chapter( "sp_sla_ch8", "Chapter 8 SLA: The Itch", true, "sp_a4_intro", 0, map_end_rule( "sp_a4_jump_polarity" ) ),
	    detail::sp_chapter( "sp_sla_ch9", "Chapter 9 SLA: The Part Where He Kills You", true, "sp_a4_finale1", 0, sp_end ),

	    // the coop courses.
	    detail::course( "coop_c1", "Course 1: Team Building", false, "mp_coop_doors", map_end_rule( "mp_coop_teambts" ) ),
	    detail::course( "coop_c2", "Course 2: Mass and Velocity", false, "mp_coop_fling_3", map_end_rule( "mp_coop_fan" ) ),
	    detail::course( "coop_c3", "Course 3: Hard-Light Surfaces", false, "mp_coop_wall_intro", map_end_rule( "mp_coop_wall_5" ) ),
	    detail::course( "coop_c4", "Course 4: Excursion Funnels", false, "mp_coop_tbeam_redirect", map_end_rule( "mp_coop_tbeam_end" ) ),
	    detail::course( "coop_c5", "Course 5: Mobility Gels", false, "mp_coop_paint_come_along", coop_course_5_end ),
	    detail::course( "coop_c6", "Course 6: Art Therapy", false, "mp_coop_separation_1", coop_course_6_end ),

	    // the same courses alone in splitscreen, timed the same way.
	    detail::course( "solo_c1", "Solo Co-op Course 1: Team Building", true, "mp_coop_doors", map_end_rule( "mp_coop_teambts" ) ),
	    detail::course( "solo_c2", "Solo Co-op Course 2: Mass and Velocity", true, "mp_coop_fling_3", map_end_rule( "mp_coop_fan" ) ),
	    detail::course( "solo_c3", "Solo Co-op Course 3: Hard-Light Surfaces", true, "mp_coop_wall_intro", map_end_rule( "mp_coop_wall_5" ) ),
	    detail::course( "solo_c4", "Solo Co-op Course 4: Excursion Funnels", true, "mp_coop_tbeam_redirect", map_end_rule( "mp_coop_tbeam_end" ) ),
	    detail::course( "solo_c5", "Solo Co-op Course 5: Mobility Gels", true, "mp_coop_paint_come_along", coop_course_5_end ),
	    detail::course( "solo_c6", "Solo Co-op Course 6: Art Therapy", true, "mp_coop_separation_1", coop_course_6_end ),
	};
	// clang-format on

	// raised with every change of a rule above: a demo says which revision its run was timed by.
	inline constexpr int category_revision{ 1 };

	inline constexpr std::size_t category_count{ sizeof( categories ) / sizeof( categories[ 0 ] ) };

	// the category runs start in until the player picks another.
	inline constexpr const char* default_category{ "sp" };

	// the category with this id (ASCII case ignored); null for an unknown id, and for an experimental one
	// unless experimental is set.
	const category_t* find_category( const char* id, bool experimental ) noexcept;

	// -- how a run starts --

	// single player's three starts, for the full game and chapter 1: a new game, or a save loaded with the
	// time the rules give it. the save names are the client's own saves'.
	struct start_choice_t {
		const char*  m_id;     // the fullgame_start choice's id
		const char*  m_name;   // its label
		rule_t       m_rule;   // what starts the run
		std::int32_t m_ticks;  // the run's time when it does
		const char*  m_save;   // the save to load; null for a new game
	};

	inline constexpr start_choice_t start_choices[]{
	    { "new_game", "New game", sp_start, 0, nullptr },
	    { "container_ride", "Container Ride save", container_ride_start, container_ride_ticks,
	      container_ride_save_name },
	    { "vault", "Vault save", vault_start, vault_ticks, vault_save_name },
	};

	inline constexpr std::size_t start_choice_count{ sizeof( start_choices ) / sizeof( start_choices[ 0 ] ) };

	// a new game until the player picks a save: it needs nothing set up.
	inline constexpr const char* default_start{ "new_game" };

	// the start choice with this id (ASCII case ignored); null for an unknown one.
	const start_choice_t* find_start_choice( const char* id ) noexcept;

	// the rule that starts a category's run, and the run's time when it fires: the start choice's for single
	// player's full game and chapter 1, else the category's own.
	const rule_t& start_rule( const category_t& category, const start_choice_t& choice ) noexcept;
	std::int32_t  start_ticks( const category_t& category, const start_choice_t& choice ) noexcept;

	// how a run begins, for the screens and the reset key: the map or the save to load, and the session it
	// needs.
	struct start_plan_t {
		const char* m_map;   // the map to load; null when a save is loaded
		const char* m_save;  // the save to load; null when a map is
		session_t   m_session;
	};

	start_plan_t start_plan( const category_t& category, const start_choice_t& choice ) noexcept;

	// the console line that loads a save out of challenge mode. `load` keeps sv_bonus_challenge as it is, and
	// a challenge mode chamber leaves it on at the menu, so the save would load as a chamber. false when the
	// line doesn't fit in size, or the name could end the command early (a ';', a quote or a line break).
	bool load_line( const char* save, char* out, std::size_t size ) noexcept;

	// -- a chapter run's setups --

	// what a single player chapter run starts with, as srconfigs gives it. speedrun.com keeps each as a
	// board variable.
	struct chapter_setup_t {
		bool m_betsrighter;  // the player takes no damage, as a full game run carries it out of sp_a1_wakeup
		bool m_fly;          // the funnel crouch fly carried over from Repulsion Polarity

		bool any( ) const noexcept {
			return m_betsrighter || m_fly;
		}
	};

	// what a run of the category starts with: betsrighter for chapters 2 to 9, the fly for chapter 9, each
	// when its setting is on; nothing for a full game, chapter 1 or coop.
	chapter_setup_t chapter_setup( const category_t& category, bool betsrighter, bool fly ) noexcept;

	// the store key: "fullgame:<id>", then "_bets" and "_fly" for a chapter run's setups, so each board
	// variable keeps its own PBs.
	void store_category( const category_t& category, char* out, std::size_t size,
	                     const chapter_setup_t& setup = { } ) noexcept;

	// -- a run's maps --

	// is the map one of a run's: an official one of the category's game mode? how it is played, as a chamber or in
	// a demo, is not asked here.
	bool run_map( const category_t& category, const char* map ) noexcept;

	// does the game lead on from map to next once map is done? single player goes on in play order, and a coop
	// course's last map leads back to the hub.
	bool leads_to( const category_t& category, const char* map, const char* next ) noexcept;

	// a run got as far as furthest and is on map now, one of its own: did it leave out a map in between? going back is
	// no skip, and neither is what is picked in the hub.
	bool skips_to( const char* furthest, const char* map ) noexcept;

	// how far the run is then: one of the two. a full coop run goes on from the hub to any level, but a course's levels
	// keep their order over a visit there.
	const char* furthest_map( const category_t& category, const char* furthest, const char* map ) noexcept;

	// -- a run's splits and rules --

	// the chapter a map belongs to (single player chapters 1 to 9, coop courses 1 to 6). 0 for a map outside
	// every chapter (coop's calibration course and lobbies), which belongs to the chapter played before it.
	std::uint8_t map_chapter( const char* map ) noexcept;

	// what a split is called: the map's display name, else its file name. a chapter split is named after the
	// chapter, else after the map it started on.
	void map_split_name( const char* map, char* out, std::size_t size ) noexcept;
	void chapter_split_name( std::uint8_t chapter, bool coop, const char* first_map, char* out,
	                         std::size_t size ) noexcept;

	// a split name that isn't taken yet in splits: name, else "name (2)", "name (3)", ... (the coop lobby
	// comes back between courses).
	void unique_split_name( const timer::live_split_t* splits, std::size_t count, const char* name, char* out,
	                        std::size_t size ) noexcept;

	// the triggers matcher's set for one rule on its map: one rule of the same kind that starts the matcher's
	// run, which is how the matcher reports a match.
	triggers::trigger_set_t rule_set( const rule_t& rule );
}
