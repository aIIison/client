#include "roles.h"

#include <iterator>

namespace p2sr::boards {
	namespace {
		// lowest first. overall points only give the four highest.
		constexpr role_t roles[]{
		    { "Beginner", "#FEFA8D", 0, 250, 1000 },
		    { "Amateur", "#92D8A3", 0, 1500, 2000 },
		    { "Intermediate", "#2A806A", 0, 3000, 3000 },
		    { "Advanced", "#FFB200", 0, 5000, 4500 },
		    { "Expert", "#CD01EC", 12500, 7000, 6000 },
		    { "Professional", "#73FAFF", 17250, 10000, 8000 },
		    { "Elite", "#EE362E", 20300, 11500, 9300 },
		    { "Legends", "#0074D9", 21000, 11700, 9450 },
		};

		std::int32_t points_needed( const role_t& role, points_board_t board ) noexcept {
			if( board == points_board_t::overall )
				return role.m_overall;

			return board == points_board_t::single_player ? role.m_single_player : role.m_coop;
		}
	}

	const role_t* role_for( points_board_t board, float points ) noexcept {
		const role_t* reached{ };

		for( const role_t& role : roles ) {
			const std::int32_t needed = points_needed( role, board );
			if( needed > 0 && points >= static_cast< float >( needed ) )
				reached = &role;
		}

		return reached;
	}

	const role_t* kept_role( ) noexcept {
		return std::end( roles ) - 1;
	}

	const role_t* higher_role( const role_t* first, const role_t* second ) noexcept {
		if( !first || !second )
			return first ? first : second;

		// both are in the table, the higher one later.
		return first > second ? first : second;
	}
}
