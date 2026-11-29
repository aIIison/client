#pragma once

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

	// held buttons, using the public Source SDK's IN_* bit values (in_buttons.h).
	inline constexpr std::uint32_t button_attack{ 1u << 0 };
	inline constexpr std::uint32_t button_jump{ 1u << 1 };
	inline constexpr std::uint32_t button_duck{ 1u << 2 };
	inline constexpr std::uint32_t button_forward{ 1u << 3 };
	inline constexpr std::uint32_t button_back{ 1u << 4 };
	inline constexpr std::uint32_t button_use{ 1u << 5 };
	inline constexpr std::uint32_t button_move_left{ 1u << 9 };
	inline constexpr std::uint32_t button_move_right{ 1u << 10 };
	inline constexpr std::uint32_t button_attack2{ 1u << 11 };

	// one player as seen this tick. m_known is false when the client can't
	// see this player, e.g. a partner whose position a stock host never sends.
	struct player_state_t {
		vector_t      m_position;
		vector_t      m_velocity;
		vector_t      m_angles;
		std::uint32_t m_buttons;       // button_* bits held this tick
		float         m_forward_move;  // analog movement, -1 to 1
		float         m_side_move;     // analog movement, -1 to 1
		bool          m_grounded;
		bool          m_ducked;
		bool          m_known;
		std::uint32_t m_buttons_seen;  // button_* bits held in any user command since the last snapshot, m_buttons included (#145)
	};

	// our side of a coop session.
	enum class coop_role_t : std::uint8_t {
		none,   // single player
		host,   // we run the server and see everything
		guest,  // a partner hosts; server-only facts may be unavailable
	};

	// long enough for workshop paths such as "workshop/<id>/<name>".
	inline constexpr std::size_t max_map_name{ 128 };

	// the read-only snapshot the engine bridge fills once per tick on the game
	// thread. plain data with fixed buffers: copying it never allocates, and
	// the mod API exposes it as is.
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
	};

	static_assert( std::is_trivially_copyable_v< game_state_t >, "game_state_t is copied as plain data" );
	static_assert( std::is_standard_layout_v< game_state_t >, "game_state_t is exposed to C mods" );

}
