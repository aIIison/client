#pragma once

#include <cstdint>

// the community's roles: what a player's points on the boards make them, each with its colour (preview.portal2.sr).
namespace p2sr::boards {
	enum class points_board_t : std::uint8_t {
		overall,
		single_player,
		coop,
	};

	struct role_t {
		const char*  m_name;
		const char*  m_colour;  // "#RRGGBB"
		std::int32_t m_overall;
		std::int32_t m_single_player;
		std::int32_t m_coop;  // the points each board asks for; 0 for a board that doesn't give the role
	};

	// the highest role points give on a board; null for none.
	const role_t* role_for( points_board_t board, float points ) noexcept;

	// the role that is never lost: once a player's points reached it on any board, they keep it.
	const role_t* kept_role( ) noexcept;

	// the higher of two roles; either may be null.
	const role_t* higher_role( const role_t* first, const role_t* second ) noexcept;
}
