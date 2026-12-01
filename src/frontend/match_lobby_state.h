#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

// what the coop lobby knows of the game's match session and of Steam, as
// plain data (frontend/match_lobby.h fills it; the coop lobby screen shows
// it). No game or Steam types, so a feature may include it.
namespace p2sr {

	// this game's part in the session.
	enum class lobby_role_t : std::uint8_t {
		none,   // no online coop session
		host,   // it created the session; it picks the map and starts
		guest,  // it joined a friend's session
	};

	enum class lobby_phase_t : std::uint8_t {
		none,     // no session
		joining,  // asked to join; the session isn't there yet
		lobby,    // in the lobby: the map isn't loaded yet
		game,     // the map started (or is loading)
		failed,   // creating or joining failed; m_error says why
	};

	// what a coop session plays (game/mode): a challenge mode chamber, or
	// the campaign the coop fullgame categories run, out of challenge mode.
	enum class lobby_mode_t : std::uint8_t {
		challenge,  // coop_challenge
		campaign,   // coop
	};

	struct lobby_state_t {
		lobby_role_t  m_role;
		lobby_phase_t m_phase;
		std::uint64_t m_lobby;          // the Steam lobby (system data xuidReserve); 0 unknown
		std::int32_t  m_machines;       // computers in the session, this one included
		bool          m_partner;        // a second computer is in the session
		bool          m_partner_ready;  // the host has the guest's ClientReadyToStart
		char          m_partner_name[ 64 ];
		char          m_map[ 64 ];   // game/map
		char          m_mode[ 32 ];  // game/mode: coop_challenge, coop
		char          m_error[ 96 ];
	};

	// a session that plays the campaign (game/mode coop).
	inline bool campaign_session( const lobby_state_t& state ) noexcept {
		return std::strcmp( state.m_mode, "coop" ) == 0;
	}

	// a Steam friend who could be invited: online, playing Portal 2 or not.
	struct lobby_friend_t {
		std::uint64_t m_id;
		char          m_name[ 64 ];
		bool          m_in_game;  // playing Portal 2 now
	};

	// where a friend's Steam picture is.
	enum class avatar_status_t : std::uint8_t {
		pending,  // Steam is still fetching it: ask again later
		ready,    // the pixels are in the lobby_avatar_t
		none,     // no picture, or no Steam to ask
	};

	// a friend's small Steam avatar (32x32): straight-alpha RGBA, rows top
	// first.
	struct lobby_avatar_t {
		static constexpr std::int32_t max_side{ 64 };

		std::int32_t m_width;
		std::int32_t m_height;
		std::uint8_t m_rgba[ max_side * max_side * 4 ];
	};

	// a friend's lobby invite Steam told the game about.
	struct lobby_invite_t {
		std::uint64_t m_from;
		std::uint64_t m_lobby;
		char          m_name[ 64 ];
	};

}
