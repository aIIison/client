#pragma once

#include "cm_maps.h"

#include <cstddef>
#include <cstdint>
#include <iterator>

// every official Portal 2 map: the challenge mode chambers (cm_maps.h) and
// the maps a playthrough passes that have no challenge mode. Fullgame runs
// name and split them; the Practice screen lists them in play order, without the
// coop hubs.
namespace p2sr {
	// a map without challenge mode.
	struct transition_map_t {
		const char*  m_file;
		const char*  m_name;
		cm_mode_t    m_mode;
		std::uint8_t m_chapter;  // 0: no chapter; a run counts it in the chapter played before it
		const char*  m_after;    // the chamber it follows in play order; null: before every chamber of its mode
	};

	inline constexpr transition_map_t transition_maps[]{
	    { "sp_a2_bts6", "Tube Ride", cm_mode_t::single_player, 5, "sp_a2_bts5" },
	    { "sp_a3_00", "Long Fall", cm_mode_t::single_player, 6, "sp_a2_core" },
	    { "sp_a5_credits", "Credits", cm_mode_t::single_player, 9, "sp_a4_finale4" },
	    { "mp_coop_start", "Calibration Course", cm_mode_t::coop, 0, nullptr },
	    { "mp_coop_lobby_2", "Hub (original)", cm_mode_t::coop, 0, "mp_coop_start" },
	    { "mp_coop_lobby_3", "Hub", cm_mode_t::coop, 0, "mp_coop_lobby_2" },
	    { "mp_coop_credits", "Credits", cm_mode_t::coop, 0, "mp_coop_paint_longjump_intro" },
	};

	inline constexpr std::size_t transition_map_count{ std::size( transition_maps ) };
	inline constexpr std::size_t game_map_count{ cm_map_count + transition_map_count };

	// the transition map for a file name; null for any other map.
	const transition_map_t* find_transition_map( const char* file ) noexcept;

	// the coop hub between the courses, or the one from before Art Therapy.
	bool coop_hub( const char* file ) noexcept;

	// every official map once, in play order: single player, then coop; game_map_count entries, built on the
	// first call. a map without a chapter gets the chapter of the map before it (else the first one), so a
	// menu can show it under a chapter.
	const cm_map_t* game_maps( ) noexcept;
}
