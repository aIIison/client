#include "picker.h"

#include "cm_maps.h"
#include "fullgame/fullgame_categories.h"
#include "ticks.h"

#include <algorithm>
#include <cstdio>
#include <limits>
#include <utility>

// match the campaign first, then compare every possible set of at most ten downloads.
namespace p2sr::picker {
	std::vector< level_t > route( ) {
		std::vector< level_t > levels{ { fullgame::coop_start.m_map, 0 } };
		std::int32_t           course{ };

		// the hub comes before each course, including the first.
		for( const auto& map : cm_maps ) {
			if( map.m_mode != cm_mode_t::coop || map.m_chapter > 5 )
				continue;

			if( course != map.m_chapter ) {
				course = map.m_chapter;
				levels.push_back( { "mp_coop_lobby_3", course } );
			}

			levels.push_back( { map.m_file, 0 } );
		}

		return levels;
	}

	bool matches_board( const std::vector< load_t >& loads, std::int64_t milliseconds ) {
		// every attempt counts, even the ones the partner mustn't play.
		std::int64_t total{ };
		for( const auto& load : loads ) {
			if( load.m_pair.m_ticks <= 0 )
				return false;

			total += load.m_pair.m_ticks;
		}

		// compare in thousandths of a tick so the board's rounded milliseconds stay intact.
		constexpr std::int64_t rate      = static_cast< std::int64_t >( ticks_per_second );
		constexpr std::int64_t tolerance = 100 * rate;
		if( milliseconds <= 0 || milliseconds > ( std::numeric_limits< std::int64_t >::max )( ) / rate )
			return false;

		const auto difference = total * 1000 - milliseconds * rate;
		return difference >= -tolerance && difference <= tolerance;
	}

	bool group_levels( const std::vector< load_t >& loads, candidate_t& run ) {
		run.m_choices.clear( );
		if( !matches_board( loads, run.m_download.m_run.m_time_ms ) )
			return false;

		// consecutive loads of one map are attempts at the same level.
		std::size_t next{ };
		for( const auto& level : route( ) ) {
			const std::size_t first = next;
			deaths_t          deaths;
			bool              played              = false;
			bool              died_before_restart = false;
			std::int64_t      elapsed{ };

			while( next < loads.size( ) && loads[ next ].m_pair.m_map == level.m_map ) {
				deaths.m_blue += loads[ next ].m_deaths.m_blue;
				deaths.m_orange += loads[ next ].m_deaths.m_orange;
				played = played || loads[ next ].m_played;
				if( next + 1 < loads.size( ) && loads[ next + 1 ].m_pair.m_map == level.m_map )
					died_before_restart = died_before_restart || loads[ next ].m_deaths.total( );

				elapsed += loads[ next ].m_pair.m_ticks;
				++next;
			}

			if( next == first )
				return false;

			// the Hub 5 skip plays both loads. every other early restart plays just the last pair.
			auto& choice    = run.m_choices.emplace_back( );
			choice.m_deaths = deaths;

			if( level.m_visit == 5 && next - first == 2 && !died_before_restart ) {
				choice.m_first           = loads[ first ].m_pair;
				choice.m_first.m_visit   = level.m_visit;
				choice.m_restart         = loads[ first + 1 ].m_pair;
				choice.m_restart.m_visit = 6;
				continue;
			}

			// two seconds cover the opening drop. a later restart or one after play loses the level.
			constexpr auto opening         = static_cast< std::int32_t >( 2 * ticks_per_second );
			const auto&    last            = loads[ next - 1 ].m_pair;
			const bool     retried         = next - first > 1;
			const bool     late            = elapsed - last.m_ticks > opening;
			const bool     invalid_restart = played || died_before_restart || level.m_visit || late;
			if( retried && invalid_restart )
				continue;

			if( elapsed > ( std::numeric_limits< std::int32_t >::max )( ) )
				return false;

			choice.m_first         = last;
			choice.m_first.m_ticks = static_cast< std::int32_t >( elapsed );
			choice.m_first.m_visit = level.m_visit;
		}

		return next == loads.size( );
	}

	namespace {
		using mask_t  = std::uint32_t;
		using order_t = std::vector< std::size_t >;

		// ties keep board order.
		bool better( const choice_t& left, const choice_t& right ) {
			if( left.m_deaths.total( ) != right.m_deaths.total( ) )
				return left.m_deaths.total( ) < right.m_deaths.total( );

			return left.ticks( ) < right.ticks( );
		}

		order_t ranked( const std::vector< candidate_t >& runs, std::size_t level ) {
			order_t order;
			for( std::size_t index = 0; index < runs.size( ); ++index ) {
				if( runs[ index ].m_choices[ level ].ticks( ) > 0 )
					order.push_back( index );
			}

			std::stable_sort( order.begin( ), order.end( ), [ & ]( std::size_t left, std::size_t right ) {
				return better( runs[ left ].m_choices[ level ], runs[ right ].m_choices[ level ] );
			} );

			return order;
		}

		void print_choice( const choice_t& choice ) {
			const auto& pair = choice.m_first;
			std::printf( "  %s  %lld ticks  %s + %s", pair.m_run_id.c_str( ), static_cast< long long >( choice.ticks( ) ),
			             pair.m_blue.c_str( ), pair.m_orange.c_str( ) );

			const auto& again = choice.m_restart;
			if( again.m_ticks )
				std::printf( " then %s + %s", again.m_blue.c_str( ), again.m_orange.c_str( ) );

			std::printf( "  deaths Blue %zu Orange %zu\n", choice.m_deaths.m_blue, choice.m_deaths.m_orange );
		}

		// the fastest pair with the fewest deaths at each level.
		struct selection_t {
			order_t      m_winners;
			std::int64_t m_ticks{ };
			std::int64_t m_cost{ };
		};

		selection_t select_runs( const std::vector< candidate_t >& runs, const std::vector< order_t >& orders, mask_t mask ) {
			selection_t selection;
			mask_t      used{ };

			for( std::size_t level = 0; level < orders.size( ); ++level ) {
				if( orders[ level ].empty( ) )
					return { };

				const auto first  = orders[ level ].front( );
				const auto fewest = runs[ first ].m_choices[ level ].m_deaths.total( );
				for( const auto index : orders[ level ] ) {
					if( runs[ index ].m_choices[ level ].m_deaths.total( ) > fewest )
						break;

					const mask_t bit = 1u << index;
					if( !( mask & bit ) )
						continue;

					selection.m_winners.push_back( index );
					selection.m_ticks += runs[ index ].m_choices[ level ].ticks( );
					used |= bit;
					break;
				}
			}

			// charge one second per download. an extra run must save at least that much overall.
			selection.m_cost = selection.m_ticks;
			for( ; used; used >>= 1 ) {
				if( used & 1u )
					selection.m_cost += static_cast< std::int64_t >( ticks_per_second );
			}

			return selection;
		}
	}

	list_t choose( const std::vector< candidate_t >& runs, bool report ) {
		const auto levels = route( );
		if( runs.empty( ) || runs.size( ) > board_depth )
			return { };

		for( const auto& run : runs ) {
			if( run.m_choices.size( ) != levels.size( ) )
				return { };
		}

		// print all alternatives even when one level has none.
		std::vector< order_t > orders;
		for( std::size_t level = 0; level < levels.size( ); ++level ) {
			const auto& order = orders.emplace_back( ranked( runs, level ) );
			if( !report )
				continue;

			std::printf( "%s", levels[ level ].m_map );
			if( levels[ level ].m_visit )
				std::printf( " visit %d", levels[ level ].m_visit );

			std::puts( order.empty( ) ? "  NO ELIGIBLE PAIR" : "" );
			for( const auto index : order )
				print_choice( runs[ index ].m_choices[ level ] );
		}

		// on equal cost take the faster set, including a saving of exactly one second.
		selection_t best;
		for( mask_t mask = 1; mask < ( 1u << runs.size( ) ); ++mask ) {
			auto current = select_runs( runs, orders, mask );
			if( current.m_winners.size( ) != levels.size( ) )
				continue;

			const bool faster = current.m_cost == best.m_cost && current.m_ticks < best.m_ticks;
			if( best.m_winners.empty( ) || current.m_cost < best.m_cost || faster )
				best = std::move( current );
		}

		// keep only the downloads these pairs need.
		list_t set;
		for( std::size_t index = 0; index < runs.size( ); ++index ) {
			if( std::find( best.m_winners.begin( ), best.m_winners.end( ), index ) != best.m_winners.end( ) )
				set.m_downloads.push_back( runs[ index ].m_download );
		}

		for( std::size_t level = 0; level < best.m_winners.size( ); ++level ) {
			const auto& choice = runs[ best.m_winners[ level ] ].m_choices[ level ];
			set.m_levels.push_back( choice );
			if( !report )
				continue;

			std::printf( "Picked %s", choice.m_first.m_map.c_str( ) );
			if( choice.m_first.m_visit )
				std::printf( " visit %d", choice.m_first.m_visit );

			print_choice( choice );

			// flag an unusually fast route with extra deaths for a runner to check.
			for( const auto index : orders[ level ] ) {
				const auto& other = runs[ index ].m_choices[ level ];
				if( other.m_deaths.total( ) <= choice.m_deaths.total( ) )
					continue;

				if( choice.ticks( ) - other.ticks( ) > static_cast< std::int64_t >( ticks_per_second ) ) {
					std::printf( "Review %s instead of %s", choice.m_first.m_map.c_str( ), choice.m_first.m_run_id.c_str( ) );
					print_choice( other );
				}
			}
		}

		return set;
	}
}
