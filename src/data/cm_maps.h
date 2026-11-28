#pragma once

#include <cstddef>
#include <cstdint>

namespace p2sr {
	class Store;

	enum class cm_mode_t : std::uint8_t {
		single_player,
		coop,
	};

	// one official challenge mode chamber. chapters are numbered from 1 as
	// the game numbers them: single player chapters, and coop courses.
	struct cm_map_t {
		const char*  m_file;  // map file name, without .bsp
		const char*  m_name;  // display name
		cm_mode_t    m_mode;
		std::uint8_t m_chapter;
	};

	struct cm_chapter_t {
		cm_mode_t    m_mode;
		std::uint8_t m_number;
		const char*  m_name;
	};

	inline constexpr cm_chapter_t cm_chapters[]{
	    { cm_mode_t::single_player, 1, "The Courtesy Call" },
	    { cm_mode_t::single_player, 2, "The Cold Boot" },
	    { cm_mode_t::single_player, 3, "The Return" },
	    { cm_mode_t::single_player, 4, "The Surprise" },
	    { cm_mode_t::single_player, 5, "The Escape" },
	    { cm_mode_t::single_player, 6, "The Fall" },
	    { cm_mode_t::single_player, 7, "The Reunion" },
	    { cm_mode_t::single_player, 8, "The Itch" },
	    { cm_mode_t::single_player, 9, "The Part Where He Kills You" },
	    { cm_mode_t::coop, 1, "Team Building" },
	    { cm_mode_t::coop, 2, "Mass and Velocity" },
	    { cm_mode_t::coop, 3, "Hard-Light Surfaces" },
	    { cm_mode_t::coop, 4, "Excursion Funnels" },
	    { cm_mode_t::coop, 5, "Mobility Gels" },
	    { cm_mode_t::coop, 6, "Art Therapy" },
	};

	// every Portal 2 chamber with a challenge mode leaderboard, in play
	// order: 60 single player chambers and 48 coop ones (Art Therapy is the
	// Peer Review course). transition maps without challenge mode (sp_a2_bts6,
	// sp_a3_00, mp_coop_start, the lobbies) are left out.
	inline constexpr cm_map_t cm_maps[]{
	    { "sp_a1_intro1", "Container Ride", cm_mode_t::single_player, 1 },
	    { "sp_a1_intro2", "Portal Carousel", cm_mode_t::single_player, 1 },
	    { "sp_a1_intro3", "Portal Gun", cm_mode_t::single_player, 1 },
	    { "sp_a1_intro4", "Smooth Jazz", cm_mode_t::single_player, 1 },
	    { "sp_a1_intro5", "Cube Momentum", cm_mode_t::single_player, 1 },
	    { "sp_a1_intro6", "Future Starter", cm_mode_t::single_player, 1 },
	    { "sp_a1_intro7", "Secret Panel", cm_mode_t::single_player, 1 },
	    { "sp_a1_wakeup", "Wakeup", cm_mode_t::single_player, 1 },
	    { "sp_a2_intro", "Incinerator", cm_mode_t::single_player, 1 },
	    { "sp_a2_laser_intro", "Laser Intro", cm_mode_t::single_player, 2 },
	    { "sp_a2_laser_stairs", "Laser Stairs", cm_mode_t::single_player, 2 },
	    { "sp_a2_dual_lasers", "Dual Lasers", cm_mode_t::single_player, 2 },
	    { "sp_a2_laser_over_goo", "Laser Over Goo", cm_mode_t::single_player, 2 },
	    { "sp_a2_catapult_intro", "Catapult Intro", cm_mode_t::single_player, 2 },
	    { "sp_a2_trust_fling", "Trust Fling", cm_mode_t::single_player, 2 },
	    { "sp_a2_pit_flings", "Pit Flings", cm_mode_t::single_player, 2 },
	    { "sp_a2_fizzler_intro", "Fizzler Intro", cm_mode_t::single_player, 2 },
	    { "sp_a2_sphere_peek", "Ceiling Catapult", cm_mode_t::single_player, 3 },
	    { "sp_a2_ricochet", "Ricochet", cm_mode_t::single_player, 3 },
	    { "sp_a2_bridge_intro", "Bridge Intro", cm_mode_t::single_player, 3 },
	    { "sp_a2_bridge_the_gap", "Bridge the Gap", cm_mode_t::single_player, 3 },
	    { "sp_a2_turret_intro", "Turret Intro", cm_mode_t::single_player, 3 },
	    { "sp_a2_laser_relays", "Laser Relays", cm_mode_t::single_player, 3 },
	    { "sp_a2_turret_blocker", "Turret Blocker", cm_mode_t::single_player, 3 },
	    { "sp_a2_laser_vs_turret", "Laser vs Turret", cm_mode_t::single_player, 3 },
	    { "sp_a2_pull_the_rug", "Pull the Rug", cm_mode_t::single_player, 3 },
	    { "sp_a2_column_blocker", "Column Blocker", cm_mode_t::single_player, 4 },
	    { "sp_a2_laser_chaining", "Laser Chaining", cm_mode_t::single_player, 4 },
	    { "sp_a2_triple_laser", "Triple Laser", cm_mode_t::single_player, 4 },
	    { "sp_a2_bts1", "Jailbreak", cm_mode_t::single_player, 4 },
	    { "sp_a2_bts2", "Escape", cm_mode_t::single_player, 4 },
	    { "sp_a2_bts3", "Turret Factory", cm_mode_t::single_player, 5 },
	    { "sp_a2_bts4", "Turret Sabotage", cm_mode_t::single_player, 5 },
	    { "sp_a2_bts5", "Neurotoxin Sabotage", cm_mode_t::single_player, 5 },
	    { "sp_a2_core", "Core", cm_mode_t::single_player, 5 },
	    { "sp_a3_01", "Underground", cm_mode_t::single_player, 6 },
	    { "sp_a3_03", "Cave Johnson", cm_mode_t::single_player, 6 },
	    { "sp_a3_jump_intro", "Repulsion Intro", cm_mode_t::single_player, 6 },
	    { "sp_a3_bomb_flings", "Bomb Flings", cm_mode_t::single_player, 6 },
	    { "sp_a3_crazy_box", "Crazy Box", cm_mode_t::single_player, 6 },
	    { "sp_a3_transition01", "PotatOS", cm_mode_t::single_player, 6 },
	    { "sp_a3_speed_ramp", "Propulsion Intro", cm_mode_t::single_player, 7 },
	    { "sp_a3_speed_flings", "Propulsion Flings", cm_mode_t::single_player, 7 },
	    { "sp_a3_portal_intro", "Conversion Intro", cm_mode_t::single_player, 7 },
	    { "sp_a3_end", "Three Gels", cm_mode_t::single_player, 7 },
	    { "sp_a4_intro", "Test", cm_mode_t::single_player, 8 },
	    { "sp_a4_tb_intro", "Funnel Intro", cm_mode_t::single_player, 8 },
	    { "sp_a4_tb_trust_drop", "Ceiling Button", cm_mode_t::single_player, 8 },
	    { "sp_a4_tb_wall_button", "Wall Button", cm_mode_t::single_player, 8 },
	    { "sp_a4_tb_polarity", "Polarity", cm_mode_t::single_player, 8 },
	    { "sp_a4_tb_catch", "Funnel Catch", cm_mode_t::single_player, 8 },
	    { "sp_a4_stop_the_box", "Stop the Box", cm_mode_t::single_player, 8 },
	    { "sp_a4_laser_catapult", "Laser Catapult", cm_mode_t::single_player, 8 },
	    { "sp_a4_laser_platform", "Laser Platform", cm_mode_t::single_player, 8 },
	    { "sp_a4_speed_tb_catch", "Propulsion Catch", cm_mode_t::single_player, 8 },
	    { "sp_a4_jump_polarity", "Repulsion Polarity", cm_mode_t::single_player, 8 },
	    { "sp_a4_finale1", "Finale 1", cm_mode_t::single_player, 9 },
	    { "sp_a4_finale2", "Finale 2", cm_mode_t::single_player, 9 },
	    { "sp_a4_finale3", "Finale 3", cm_mode_t::single_player, 9 },
	    { "sp_a4_finale4", "Finale 4", cm_mode_t::single_player, 9 },
	    { "mp_coop_doors", "Doors", cm_mode_t::coop, 1 },
	    { "mp_coop_race_2", "Buttons", cm_mode_t::coop, 1 },
	    { "mp_coop_laser_2", "Lasers", cm_mode_t::coop, 1 },
	    { "mp_coop_rat_maze", "Rat Maze", cm_mode_t::coop, 1 },
	    { "mp_coop_laser_crusher", "Laser Crusher", cm_mode_t::coop, 1 },
	    { "mp_coop_teambts", "Behind the Scenes", cm_mode_t::coop, 1 },
	    { "mp_coop_fling_3", "Flings", cm_mode_t::coop, 2 },
	    { "mp_coop_infinifling_train", "Infinifling", cm_mode_t::coop, 2 },
	    { "mp_coop_come_along", "Team Retrieval", cm_mode_t::coop, 2 },
	    { "mp_coop_fling_1", "Vertical Flings", cm_mode_t::coop, 2 },
	    { "mp_coop_catapult_1", "Catapults", cm_mode_t::coop, 2 },
	    { "mp_coop_multifling_1", "Multifling", cm_mode_t::coop, 2 },
	    { "mp_coop_fling_crushers", "Fling Crushers", cm_mode_t::coop, 2 },
	    { "mp_coop_fan", "Industrial Fan", cm_mode_t::coop, 2 },
	    { "mp_coop_wall_intro", "Cooperative Bridges", cm_mode_t::coop, 3 },
	    { "mp_coop_wall_2", "Bridge Swap", cm_mode_t::coop, 3 },
	    { "mp_coop_catapult_wall_intro", "Fling Block", cm_mode_t::coop, 3 },
	    { "mp_coop_wall_block", "Catapult Block", cm_mode_t::coop, 3 },
	    { "mp_coop_catapult_2", "Bridge Fling", cm_mode_t::coop, 3 },
	    { "mp_coop_turret_walls", "Turret Walls", cm_mode_t::coop, 3 },
	    { "mp_coop_turret_ball", "Turret Assassin", cm_mode_t::coop, 3 },
	    { "mp_coop_wall_5", "Bridge Testing", cm_mode_t::coop, 3 },
	    { "mp_coop_tbeam_redirect", "Cooperative Funnels", cm_mode_t::coop, 4 },
	    { "mp_coop_tbeam_drill", "Funnel Drill", cm_mode_t::coop, 4 },
	    { "mp_coop_tbeam_catch_grind_1", "Funnel Catch", cm_mode_t::coop, 4 },
	    { "mp_coop_tbeam_laser_1", "Funnel Laser", cm_mode_t::coop, 4 },
	    { "mp_coop_tbeam_polarity", "Cooperative Polarity", cm_mode_t::coop, 4 },
	    { "mp_coop_tbeam_polarity2", "Funnel Hop", cm_mode_t::coop, 4 },
	    { "mp_coop_tbeam_polarity3", "Advanced Polarity", cm_mode_t::coop, 4 },
	    { "mp_coop_tbeam_maze", "Funnel Maze", cm_mode_t::coop, 4 },
	    { "mp_coop_tbeam_end", "Turret Warehouse", cm_mode_t::coop, 4 },
	    { "mp_coop_paint_come_along", "Repulsion Jumps", cm_mode_t::coop, 5 },
	    { "mp_coop_paint_redirect", "Double Bounce", cm_mode_t::coop, 5 },
	    { "mp_coop_paint_bridge", "Bridge Repulsion", cm_mode_t::coop, 5 },
	    { "mp_coop_paint_walljumps", "Wall Repulsion", cm_mode_t::coop, 5 },
	    { "mp_coop_paint_speed_fling", "Propulsion Crushers", cm_mode_t::coop, 5 },
	    { "mp_coop_paint_red_racer", "Turret Ninja", cm_mode_t::coop, 5 },
	    { "mp_coop_paint_speed_catch", "Propulsion Retrieval", cm_mode_t::coop, 5 },
	    { "mp_coop_paint_longjump_intro", "Vault Entrance", cm_mode_t::coop, 5 },
	    { "mp_coop_separation_1", "Separation", cm_mode_t::coop, 6 },
	    { "mp_coop_tripleaxis", "Triple Axis", cm_mode_t::coop, 6 },
	    { "mp_coop_catapult_catch", "Catapult Catch", cm_mode_t::coop, 6 },
	    { "mp_coop_2paints_1bridge", "Bridge Gels", cm_mode_t::coop, 6 },
	    { "mp_coop_paint_conversion", "Maintenance", cm_mode_t::coop, 6 },
	    { "mp_coop_bridge_catch", "Bridge Catch", cm_mode_t::coop, 6 },
	    { "mp_coop_laser_tbeam", "Double Lift", cm_mode_t::coop, 6 },
	    { "mp_coop_paint_rat_maze", "Gel Maze", cm_mode_t::coop, 6 },
	    { "mp_coop_paint_crazy_box", "Crazier Box", cm_mode_t::coop, 6 },
	};

	inline constexpr std::size_t cm_map_count{ sizeof( cm_maps ) / sizeof( cm_maps[ 0 ] ) };
	static_assert( cm_map_count == 60 + 48, "60 single player and 48 coop chambers" );

	// the chamber for a map file name; null for a map without challenge mode.
	const cm_map_t* find_cm_map( const char* file ) noexcept;

	// the chapter's name; null for an unknown chapter.
	const char* cm_chapter_name( cm_mode_t mode, std::uint8_t chapter ) noexcept;

	// the CM browser's "Sum of PBs" for one chapter.
	struct chapter_sum_t {
		std::int64_t  m_ticks;     // sum of the PBs that exist
		std::uint32_t m_chambers;  // chambers in the chapter
		std::uint32_t m_with_pb;   // chambers that have a PB
	};

	// sum the chapter's PBs in category from the store's cache. false for an
	// unknown chapter; m_ticks is complete only when m_with_pb == m_chambers.
	bool chapter_pb_sum( const Store& store, cm_mode_t mode, std::uint8_t chapter, const char* category, chapter_sum_t& sum );

}
