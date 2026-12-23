#include "run/comparison.h"

#include "checkpoints.h"
#include "text.h"

#include <algorithm>
#include <cstring>

// builds what an attempt is measured against: the splits, each coop player's, and the place on a run's path.
namespace p2sr::timer {
	// ---- the comparisons by name ----------------------------------------------------

	namespace {
		// in comparison_t order.
		constexpr setting_choice_t comparisons[]{
		    { "pb", "Personal best" },
		    { "best", "Best segments" },
		    { "wr", "World record" },
		    { "run", "Board run" },
		};

		constexpr const char* short_labels[]{ "PB", "Best segments", "WR", "Board run" };
		static_assert( sizeof( comparisons ) / sizeof( comparisons[ 0 ] ) == comparison_count &&
		                   sizeof( short_labels ) / sizeof( short_labels[ 0 ] ) == comparison_count,
		               "one entry per comparison" );
	}

	const setting_choice_t* comparison_choices( ) noexcept {
		return comparisons;
	}

	const char* comparison_id( comparison_t comparison ) noexcept {
		const auto index = static_cast< std::size_t >( comparison );
		return index < comparison_count ? comparisons[ index ].m_id : nullptr;
	}

	const char* comparison_short_label( comparison_t comparison ) noexcept {
		const auto index = static_cast< std::size_t >( comparison );
		return index < comparison_count ? short_labels[ index ] : "";
	}

	bool comparison_named( const char* id, comparison_t& comparison ) noexcept {
		if( !id )
			return false;

		for( std::size_t index = 0; index < comparison_count; ++index ) {
			if( std::strcmp( comparisons[ index ].m_id, id ) == 0 ) {
				comparison = static_cast< comparison_t >( index );
				return true;
			}
		}

		return false;
	}

	// ---- the comparison's splits --------------------------------------------------

	std::size_t build_comparison( comparison_t comparison, const comparison_source_t& source, split_t* splits,
	                              std::size_t capacity, std::int32_t& final_ticks ) noexcept {
		final_ticks = no_time;

		if( !splits )
			return 0;

		const std::size_t pb_count   = source.m_pb_splits ? source.m_pb_split_count : 0;
		const std::size_t gold_count = source.m_golds ? source.m_gold_count : 0;

		// while no route is known the golds still list, without a final.
		const bool        has_route   = source.m_route && source.m_route_count > 0;
		const split_t*    route       = has_route ? source.m_route : source.m_golds;
		const std::size_t route_count = has_route ? source.m_route_count : gold_count;
		std::size_t       count{ };

		switch( comparison ) {
		// the PB as it is.
		case comparison_t::personal_best:
			count = std::min( pb_count, capacity );
			std::copy_n( source.m_pb_splits, count, splits );
			final_ticks = source.m_pb_ticks;
			break;

		// the golds added up; a missing one leaves every split after it unknown.
		case comparison_t::best_segments: {
			count = std::min( route_count, capacity );
			std::int32_t sum{ };

			for( std::size_t index = 0; index < count; ++index ) {
				const std::int32_t gold = best_segment( route[ index ].m_name, source.m_golds, gold_count, nullptr, 0 );

				sum                     = add_segment( sum, gold );
				splits[ index ]         = route[ index ];
				splits[ index ].m_ticks = sum;
			}

			if( has_route )
				final_ticks = add_segment( sum_of_best( route, route_count, source.m_golds, gold_count ),
				                           source.m_finish_gold );

			break;
		}

		case comparison_t::world_record:
		case comparison_t::board_run: {
			final_ticks = source.m_board_run_ticks;

			// the run's own splits, when they are known.
			if( source.m_board_run_splits && source.m_board_run_split_count > 0 ) {
				count = std::min( source.m_board_run_split_count, capacity );
				std::copy_n( source.m_board_run_splits, count, splits );
				break;
			}

			// else the route's names, so the splits ahead still list.
			count = std::min( route_count, capacity );

			for( std::size_t index = 0; index < count; ++index ) {
				splits[ index ]         = route[ index ];
				splits[ index ].m_ticks = no_time;
			}

			break;
		}

		default:
			break;
		}

		return count;
	}

	// ---- each coop player -----------------------------------------------------------

	namespace {
		// splits written into a caller's array, dropping what doesn't fit.
		struct split_writer_t {
			split_t*    m_splits;
			std::size_t m_capacity;
			std::size_t m_count{ };

			void add( const split_t& split ) noexcept {
				if( m_count < m_capacity )
					m_splits[ m_count++ ] = split;
			}

			// only the hits that are one player's.
			void add_players( const split_t* hits, std::size_t hit_count ) noexcept {
				for( std::size_t index = 0; hits && index < hit_count; ++index ) {
					player_split_t player{ };

					if( player_split( hits[ index ].m_name, player ) )
						add( hits[ index ] );
				}
			}
		};

		// each player's gold at the comparison's checkpoints, on top of the checkpoint before.
		void add_player_golds( split_writer_t& writer, const comparison_source_t& source, const split_t* compare,
		                       std::size_t compare_count ) noexcept {
			const std::size_t gold_count = source.m_golds ? source.m_gold_count : 0;

			for( std::size_t index = 0; compare && index < compare_count; ++index ) {
				player_split_t player{ };

				// a split only one player has is a checkpoint of its own.
				if( player_split( compare[ index ].m_name, player ) ) {
					writer.add( compare[ index ] );
					continue;
				}

				// both players start from the checkpoint before.
				const std::int32_t start = index > 0 ? compare[ index - 1 ].m_ticks : 0;

				for( std::size_t gold = 0; gold < gold_count; ++gold ) {
					if( !player_split( source.m_golds[ gold ].m_name, player ) ||
					    std::strcmp( player.m_checkpoint, compare[ index ].m_name ) != 0 )
						continue;

					split_t split{ source.m_golds[ gold ] };
					split.m_ticks = add_segment( start, split.m_ticks );
					writer.add( split );
				}
			}
		}
	}

	std::size_t build_player_comparison( comparison_t comparison, const comparison_source_t& source,
	                                     const split_t* compare, std::size_t compare_count, split_t* splits,
	                                     std::size_t capacity ) noexcept {
		if( !splits )
			return 0;

		split_writer_t writer{ splits, capacity };

		switch( comparison ) {
		case comparison_t::personal_best:
			writer.add_players( source.m_pb_hits, source.m_pb_hit_count );
			break;
		case comparison_t::world_record:
		case comparison_t::board_run:
			writer.add_players( source.m_board_run_hits, source.m_board_run_hit_count );
			break;
		case comparison_t::best_segments:
			add_player_golds( writer, source, compare, compare_count );
			break;
		default:
			break;
		}

		return writer.m_count;
	}

	namespace {
		// every split name a row's players can come from: the trigger set's, the attempt's, the comparison's.
		struct split_names_t {
			const char* const*  m_rules;
			std::size_t         m_rule_count;
			const live_split_t* m_hits;
			std::size_t         m_hit_count;
			const split_t*      m_compare;
			std::size_t         m_compare_count;

			std::size_t count( ) const noexcept {
				return m_rule_count + m_hit_count + m_compare_count;
			}

			const char* name( std::size_t index ) const noexcept {
				if( index < m_rule_count )
					return m_rules[ index ];

				index -= m_rule_count;

				if( index < m_hit_count )
					return m_hits[ index ].m_split.m_name;

				return m_compare[ index - m_hit_count ].m_name;
			}

			bool contains( const char* wanted ) const noexcept {
				for( std::size_t index = 0; index < count( ); ++index ) {
					if( std::strcmp( name( index ), wanted ) == 0 )
						return true;
				}

				return false;
			}
		};

		// a coop chamber: some player's split has its partner's there too.
		bool names_a_pair( const split_names_t& names ) noexcept {
			for( std::size_t index = 0; index < names.count( ); ++index ) {
				player_split_t player{ };

				if( player_split( names.name( index ), player ) && names.contains( player.m_partner ) )
					return true;
			}

			return false;
		}
	}

	void row_players( const char* row, const char* const* rules, std::size_t rule_count, const live_split_t* hits,
	                  std::size_t hit_count, const split_t* compare, std::size_t compare_count,
	                  row_players_t& players ) noexcept {
		// nobody yet.
		players = { };
		for( player_pill_t& pill : players.m_players ) {
			pill.m_ticks   = no_time;
			pill.m_compare = no_time;
		}

		if( !row )
			return;

		copy_text( players.m_name, row );

		// only a coop chamber has players.
		split_names_t names{ };
		names.m_rules         = rules;
		names.m_rule_count    = rules ? rule_count : 0;
		names.m_hits          = hits;
		names.m_hit_count     = hits ? hit_count : 0;
		names.m_compare       = compare;
		names.m_compare_count = compare ? compare_count : 0;

		if( !names_a_pair( names ) )
			return;

		// a row that is one player's own split reads as its checkpoint.
		player_split_t own{ };
		const bool     single = player_split( row, own );
		if( single )
			copy_text( players.m_name, own.m_checkpoint );

		// who has a split here? the row itself, or a half of the checkpoint the row is.
		for( std::size_t index = 0; index < names.count( ); ++index ) {
			const char*    name = names.name( index );
			player_split_t player{ };

			if( !player_split( name, player ) )
				continue;

			const char* wanted = single ? name : player.m_checkpoint;
			if( std::strcmp( wanted, row ) == 0 )
				copy_text( players.m_players[ player.m_orange ? 1 : 0 ].m_split, name );
		}

		// each one's time, and the same player's in the comparison.
		for( player_pill_t& pill : players.m_players ) {
			if( !pill.m_split[ 0 ] )
				continue;

			const split_t* reference = find_split( compare, compare_count, pill.m_split );
			pill.m_compare           = reference ? reference->m_ticks : no_time;

			for( std::size_t index = 0; index < names.m_hit_count; ++index ) {
				if( std::strcmp( hits[ index ].m_split.m_name, pill.m_split ) != 0 )
					continue;

				pill.m_ticks = hits[ index ].m_split.m_ticks;
				pill.m_gold  = hits[ index ].m_new_gold;
			}
		}
	}

	// ---- the place on a run's path ------------------------------------------------

	namespace {
		// what is searched, and from where: the last match, or the path's count without one.
		struct path_search_t {
			const path_point_t* m_path;
			std::size_t         m_count;
			vector_t            m_position;
			std::size_t         m_hint;

			// the nearest point from first up to last within path_match_distance; m_count for none. along
			// the path from the hint, each point further on counts as a unit further away and each point
			// back as two: of two passes of the same place the one the player is on wins, and the path
			// runs forward.
			std::size_t nearest( std::size_t first, std::size_t last, bool along ) const noexcept {
				constexpr float limit = path_match_distance * path_match_distance;
				std::size_t     best  = m_count;
				float           best_cost{ };

				for( std::size_t index = first; index < last; ++index ) {
					const float x = m_path[ index ].m_position.m_x - m_position.m_x;
					const float y = m_path[ index ].m_position.m_y - m_position.m_y;
					const float z = m_path[ index ].m_position.m_z - m_position.m_z;

					const float distance = x * x + y * y + z * z;
					if( distance >= limit )
						continue;

					const float away = along ? steps_from_hint( index ) : 0.0f;
					const float cost = distance + away * away;

					if( best == m_count || cost < best_cost ) {
						best      = index;
						best_cost = cost;
					}
				}

				return best;
			}

			float steps_from_hint( std::size_t index ) const noexcept {
				if( index < m_hint )
					return 2.0f * static_cast< float >( m_hint - index );

				return static_cast< float >( index - m_hint );
			}
		};
	}

	std::size_t match_path( const path_point_t* path, std::size_t count, const vector_t& position,
	                        std::size_t hint ) noexcept {
		if( !path || count == 0 )
			return count;

		const path_search_t search{ path, count, position, hint };

		// around the last match first: 2 s back and 10 s on (a point every second tick).
		constexpr std::size_t back{ 60 };
		constexpr std::size_t ahead{ 300 };

		if( hint < count ) {
			const std::size_t first = hint > back ? hint - back : 0;
			const std::size_t last  = count - hint > ahead ? hint + ahead : count;
			const std::size_t found = search.nearest( first, last, true );

			if( found < count )
				return found;
		}

		// off it (far ahead, or a reset of the route) the whole path.
		return search.nearest( 0, count, false );
	}
}
