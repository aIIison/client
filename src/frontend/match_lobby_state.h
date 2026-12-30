#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

// what the coop lobby knows of the game's match session and of Steam, as plain data without game or Steam
// types, so a feature may include it. match_lobby.h fills it, and the coop lobby screen shows it.
namespace p2sr {
	// how many waiting invites are kept.
	inline constexpr std::size_t max_invites{ 8 };

	// this game's part in the session.
	enum class lobby_role_t : std::uint8_t {
		none,   // no online coop session
		host,   // it created the session, picks the map and starts it
		guest,  // it joined a friend's session
	};

	enum class lobby_phase_t : std::uint8_t {
		none,     // no session
		joining,  // asked to join, but the session isn't there yet
		lobby,    // in the lobby: the map isn't loaded yet
		game,     // the map started (or is loading)
		failed,   // creating or joining failed, and m_error says why
	};

	// what a coop session plays (game/mode): a challenge mode chamber, the campaign, outside challenge
	// mode, which the coop fullgame categories run, or a workshop map.
	enum class lobby_mode_t : std::uint8_t {
		challenge,  // coop_challenge
		campaign,   // coop
		workshop,   // coop_community
	};

	// a map on the Steam Workshop, by its numbers there. 0: unknown.
	struct workshop_ids_t {
		std::uint64_t m_item;     // its page
		std::uint64_t m_file;     // the one in "workshop/<number>/<file>"
		std::uint64_t m_picture;  // its picture's file
	};

	// a partner's Steam ID where there is no partner, and where the session doesn't tell it.
	inline constexpr std::uint64_t no_partner{ 0 };
	inline constexpr std::uint64_t unknown_partner{ ~std::uint64_t{ 0 } };

	struct lobby_state_t {
		lobby_role_t  m_role;
		lobby_phase_t m_phase;
		std::uint64_t m_lobby;          // the Steam lobby (system data xuidReserve), or 0
		std::int32_t  m_machines;       // computers in the session, this one included
		bool          m_partner;        // a second computer is in the session
		bool          m_partner_ready;  // the host has the guest's ClientReadyToStart
		char          m_partner_name[ 64 ];
		std::uint64_t m_partner_id;  // tells them from the next one; no demo has it
		char          m_map[ 128 ];  // game/map
		char          m_mode[ 32 ];  // game/mode: coop_challenge, coop, coop_community
		char          m_error[ 96 ];

		// a workshop map's session.
		bool           m_partner_listens;  // the host: the guest's game is in the lobby and can be told the map
		std::int32_t   m_partner_percent;  // how much of the map the partner has; -1 until they say
		std::uint32_t  m_offers;           // the guest: how often the host named a map
		workshop_ids_t m_offer;            // the last one
	};

	// "" without a partner, or without a session (null).
	inline const char* partner_name( const lobby_state_t* session ) noexcept {
		return session ? session->m_partner_name : "";
	}

	inline std::uint64_t partner_id( const lobby_state_t* session ) noexcept {
		return session ? session->m_partner_id : no_partner;
	}

	// whether the session plays the campaign.
	inline bool campaign_session( const lobby_state_t& state ) noexcept {
		return std::strcmp( state.m_mode, "coop" ) == 0;
	}

	inline bool workshop_session( const lobby_state_t& state ) noexcept {
		return std::strcmp( state.m_mode, "coop_community" ) == 0;
	}

	// why the engine dropped this game from a map, as its OnEngineDisconnectReason event says
	// (docs/re/coop_lobby.md).
	enum class disconnect_reason_t : std::uint8_t {
		other,            // any other reason: a kick, a map that differs, ...
		partner_left,     // the host's server: "Partner disconnected"
		connection_lost,  // a guest's server stopped answering
		server_shutdown,  // a guest's host closed its server: the host quit
	};

	// a Steam friend who could be invited.
	struct lobby_friend_t {
		std::uint64_t m_id;
		char          m_name[ 64 ];
		bool          m_in_game;  // playing Portal 2 now
	};

	// a friend's lobby invite.
	struct lobby_invite_t {
		std::uint64_t m_from;
		std::uint64_t m_lobby;
		char          m_name[ 64 ];
	};

}
