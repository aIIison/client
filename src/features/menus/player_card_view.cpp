#include "player_card_view.h"

#include "boards/roles.h"
#include "cm_maps.h"
#include "display_format.h"
#include "text.h"

#include <climits>
#include <cstdio>
#include <cstring>

namespace p2sr::menu {
	namespace {
		using boards::points_board_t;

		// for points and players without a role.
		constexpr const char* no_role_colour{ "#9BA1AB" };

		// the fullgame categories in the few words the card has room for.
		struct short_name_t {
			const char* m_category;
			const char* m_name;
		};

		constexpr short_name_t short_names[]{
		    { "sp", "Single player" },
		    { "sp_sla", "Single player SLA" },
		    { "coop_amc", "Coop AMC" },
		    { "coop_any", "Coop Any%" },
		    { "coop_all", "Coop All Courses" },
		    { "solo", "Solo Co-op" },
		};

		const char* short_name( const char* category ) noexcept {
			for( const short_name_t& known : short_names ) {
				if( std::strcmp( known.m_category, category ) == 0 )
					return known.m_name;
			}

			return category;
		}

		card_board_t card_board( const char* name, points_board_t board,
		                         const leaderboard::board_points_t& points ) noexcept {
			card_board_t row{ };
			copy_text( row.m_name, name );
			display::format_rank( points.m_place, row.m_rank, sizeof( row.m_rank ) );

			// the points, in their role's colour.
			const boards::role_t* role = boards::role_for( board, points.m_points );
			copy_text( row.m_colour, role ? role->m_colour : no_role_colour );

			if( points.m_place > 0 )
				display::format_points( points.m_points, row.m_points, sizeof( row.m_points ) );
			else
				copy_text( row.m_points, display::missing_text );

			return row;
		}

		// the highest role any board gives for these points.
		const boards::role_t* best_role( float overall, float single_player, float coop ) noexcept {
			const boards::role_t* by_overall = role_for( points_board_t::overall, overall );
			const boards::role_t* by_single  = role_for( points_board_t::single_player, single_player );
			const boards::role_t* by_coop    = role_for( points_board_t::coop, coop );

			return higher_role( by_overall, higher_role( by_single, by_coop ) );
		}

		// the role the player's points give now, or the one they keep from their best days.
		const boards::role_t* player_role( const leaderboard::standing_t& standing ) noexcept {
			const leaderboard::peak_points_t& peak = standing.m_peak;
			const boards::role_t*             best = best_role( peak.m_overall, peak.m_single_player, peak.m_coop );

			if( best == boards::kept_role( ) )
				return best;

			return best_role( standing.m_overall.m_points, standing.m_single_player.m_points,
			                  standing.m_coop.m_points );
		}

		template < std::size_t size >
		void write_number( char ( &text )[ size ], std::int32_t number ) {
			std::snprintf( text, size, "%d", static_cast< int >( number ) );
		}
	}

	void fill_standing( const leaderboard::standing_t* standing, player_card_view_t& view ) {
		const leaderboard::standing_t  none{ };
		const leaderboard::standing_t& shown = standing ? *standing : none;

		copy_text( view.m_name, shown.m_name[ 0 ] ? shown.m_name : "You" );

		// "Professional", in its colour.
		const boards::role_t* role = player_role( shown );
		copy_text( view.m_role, role ? role->m_name : "" );
		copy_text( view.m_role_colour, role ? role->m_colour : no_role_colour );

		// each board.
		view.m_overall     = card_board( "Overall", points_board_t::overall, shown.m_overall );
		view.m_boards[ 0 ] = card_board( "Single player", points_board_t::single_player, shown.m_single_player );
		view.m_boards[ 1 ] = card_board( "Coop", points_board_t::coop, shown.m_coop );
		view.m_board_count = view.m_boards.size( );

		// the maps.
		write_number( view.m_world_records, shown.m_world_records );
		write_number( view.m_top_ten, shown.m_top_ten );
		display::format_count( static_cast< std::size_t >( shown.m_maps ), cm_map_count, view.m_maps,
		                       sizeof( view.m_maps ) );
	}

	void fill_runs( const std::vector< speedrun::personal_best_t >& bests, player_card_view_t& view ) {
		view.m_run_count = 0;

		for( const speedrun::personal_best_t& best : bests ) {
			if( view.m_run_count >= view.m_runs.size( ) )
				break;

			card_run_t& row = view.m_runs[ view.m_run_count ];
			row             = { };
			row.m_category  = best.m_board->m_client;
			row.m_index     = static_cast< std::int32_t >( view.m_run_count );
			copy_text( row.m_name, short_name( row.m_category ) );
			display::format_rank( best.m_place, row.m_rank, sizeof( row.m_rank ) );

			// speedrun.com's times are in milliseconds.
			const bool         timed        = best.m_time_ms > 0 && best.m_time_ms < INT32_MAX;
			const std::int32_t milliseconds = timed ? static_cast< std::int32_t >( best.m_time_ms ) : no_time;
			display::format_time( milliseconds, row.m_time, sizeof( row.m_time ), 0.001f );

			++view.m_run_count;
		}
	}
}
