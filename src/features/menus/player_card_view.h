#pragma once

#include "board.h"
#include "fullgame/speedrun_board.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

// what the main menu's player card shows, as text: the player's points and places on the challenge mode boards and
// their fullgame runs. free of the UI and the network; player_card.h asks for the answers and binds it.
namespace p2sr::menu {
	// one board: its points in the colour of the role they give, and the place.
	struct card_board_t {
		char m_name[ 16 ];
		char m_points[ 16 ];
		char m_colour[ 8 ];
		char m_rank[ 8 ];
	};

	// one of speedrun.com's fullgame boards.
	struct card_run_t {
		const char*  m_category;  // the client's category id, which a click opens
		std::int32_t m_index;
		char         m_name[ 24 ];
		char         m_time[ 24 ];
		char         m_rank[ 8 ];
	};

	struct player_card_view_t {
		// who, and the highest role any board gives them.
		char m_name[ leaderboard::max_name ];
		char m_role[ 16 ];
		char m_role_colour[ 8 ];

		card_board_t                  m_overall;
		std::array< card_board_t, 2 > m_boards;  // single player and coop
		std::size_t                   m_board_count;

		// their places on the maps' boards.
		char m_world_records[ 8 ];
		char m_top_ten[ 8 ];
		char m_maps[ 16 ];  // "108 / 108"

		// a row for each category they have a run of.
		static constexpr std::size_t       max_runs{ 6 };
		std::array< card_run_t, max_runs > m_runs;
		std::size_t                        m_run_count;
	};

	// the challenge mode half; standing is null while it isn't known.
	void fill_standing( const leaderboard::standing_t* standing, player_card_view_t& view );

	// the fullgame half.
	void fill_runs( const std::vector< speedrun::personal_best_t >& bests, player_card_view_t& view );
}
