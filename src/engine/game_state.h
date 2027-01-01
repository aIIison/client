#pragma once

#include "in_buttons.h"

#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace p2sr {

	// a position, velocity or angle triple in Source units.
	struct vector_t {
		float m_x;
		float m_y;
		float m_z;
	};

	// one player as seen this tick.
	struct player_state_t {
		vector_t      m_position;
		vector_t      m_velocity;
		vector_t      m_angles;
		std::uint32_t m_buttons;       // IN_* bits held this tick
		float         m_forward_move;  // analog movement, -1 to 1
		float         m_side_move;     // analog movement, -1 to 1
		bool          m_grounded;
		bool          m_ducked;

		// false when the client can't see this player, such as a partner whose position a stock host never sends.
		bool m_known;

		// IN_* bits held in any user command since the last snapshot, m_buttons included.
		std::uint32_t m_buttons_seen;
	};

	// our side of a coop session.
	enum class coop_role_t : std::uint8_t {
		none,   // single player
		host,   // we run the server and see everything
		guest,  // a partner hosts; server-only facts may be unavailable
	};

	// long enough for workshop paths such as "workshop/<id>/<name>".
	inline constexpr std::size_t max_map_name{ 128 };

	// the snapshot the engine bridge fills once per tick on the game thread, and everyone else only reads.
	// plain data with fixed buffers: copying it never allocates, and the mod API exposes it as is.
	struct game_state_t {
		char           m_map[ max_map_name ];  // map file name without extension; empty in the menu
		std::int32_t   m_tick;                 // server tick, or the client's tick on a coop guest
		float          m_interval_per_tick;    // seconds per tick, 1/60 in Portal 2
		bool           m_loading;              // a map is loading
		bool           m_paused;               // the game is paused (menu, console, pause command)
		bool           m_challenge_mode;       // the current map is played in challenge mode
		bool           m_demo_recording;       // any demo recording runs, ours or another tool's
		bool           m_demo_playback;        // a demo plays back
		bool           m_server_visible;       // the server is in this process (single player or coop host)
		coop_role_t    m_coop_role;            // none, host or guest
		bool           m_splitscreen;          // two players on this machine
		player_state_t m_player;               // the local player (splitscreen: the one in control)
		player_state_t m_partner;              // the coop partner; m_known is false when not visible

		// an online coop session, not both players on this screen; and whether this player hosts it.
		bool online_coop( ) const noexcept {
			return m_coop_role != coop_role_t::none && !m_splitscreen;
		}

		bool online_host( ) const noexcept {
			return m_coop_role == coop_role_t::host && !m_splitscreen;
		}
	};

	// between two maps with none loading.
	inline bool at_menu( const game_state_t& state ) noexcept {
		return !state.m_map[ 0 ] && !state.m_loading;
	}

	static_assert( std::is_trivially_copyable_v< game_state_t >, "game_state_t is copied as plain data" );
	static_assert( std::is_standard_layout_v< game_state_t >, "game_state_t is exposed to C mods" );

}
