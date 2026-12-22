#include "timer.h"

#include "checkpoints.h"
#include "clock.h"
#include "text.h"
#include "triggers/triggers.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <vector>

namespace p2sr::timer {
	namespace {
		// a non-negative count of hundredths as text; prefix is "" or a sign.
		std::size_t format_centiseconds( std::int64_t centiseconds, const char* prefix, char* buffer,
		                                 std::size_t size ) noexcept {
			if( !buffer || size == 0 )
				return 0;

			const std::int64_t hundredths = centiseconds % 100;
			const std::int64_t seconds    = centiseconds / 100 % 60;
			const std::int64_t minutes    = centiseconds / 6000 % 60;
			const std::int64_t hours      = centiseconds / 360000;

			int written;
			if( hours > 0 )
				written = std::snprintf( buffer, size, "%s%lld:%02lld:%02lld.%02lld", prefix,
				                         static_cast< long long >( hours ), static_cast< long long >( minutes ),
				                         static_cast< long long >( seconds ), static_cast< long long >( hundredths ) );
			else if( minutes > 0 )
				written = std::snprintf( buffer, size, "%s%lld:%02lld.%02lld", prefix,
				                         static_cast< long long >( minutes ), static_cast< long long >( seconds ),
				                         static_cast< long long >( hundredths ) );
			else
				written = std::snprintf( buffer, size, "%s%lld.%02lld", prefix, static_cast< long long >( seconds ),
				                         static_cast< long long >( hundredths ) );

			if( written < 0 || static_cast< std::size_t >( written ) >= size ) {
				buffer[ 0 ] = '\0';
				return 0;
			}

			return static_cast< std::size_t >( written );
		}

		std::size_t format_missing( char* buffer, std::size_t size ) noexcept {
			if( !buffer || size < 2 ) {
				if( buffer && size > 0 )
					buffer[ 0 ] = '\0';
				return 0;
			}

			buffer[ 0 ] = '-';
			buffer[ 1 ] = '\0';
			return 1;
		}
	}

	bool delta_centiseconds( std::int32_t current, std::int32_t reference, std::int64_t& centiseconds,
	                         float interval_per_tick ) noexcept {
		if( current == no_time || reference == no_time )
			return false;

		centiseconds = ticks_to_centiseconds( current, interval_per_tick ) -
		               ticks_to_centiseconds( reference, interval_per_tick );
		return true;
	}

	std::size_t format_time( std::int32_t ticks, char* buffer, std::size_t size, float interval_per_tick ) noexcept {
		if( ticks == no_time )
			return format_missing( buffer, size );

		const std::int64_t centi = ticks_to_centiseconds( ticks, interval_per_tick );

		return format_centiseconds( centi < 0 ? -centi : centi, centi < 0 ? "-" : "", buffer, size );
	}

	std::size_t format_delta_centiseconds( std::int64_t centiseconds, char* buffer, std::size_t size ) noexcept {
		if( centiseconds == 0 )
			return format_centiseconds( 0, "", buffer, size );

		return format_centiseconds( centiseconds < 0 ? -centiseconds : centiseconds, centiseconds < 0 ? "-" : "+",
		                            buffer, size );
	}

	std::size_t format_delta( std::int32_t ticks, char* buffer, std::size_t size, float interval_per_tick ) noexcept {
		if( ticks == no_time )
			return format_missing( buffer, size );

		return format_delta_centiseconds( ticks_to_centiseconds( ticks, interval_per_tick ), buffer, size );
	}

	std::int32_t segment_ticks( const split_t* splits, std::size_t count, std::size_t index ) noexcept {
		if( !splits || index >= count || splits[ index ].m_ticks == no_time )
			return no_time;
		if( index == 0 )
			return splits[ 0 ].m_ticks;
		if( splits[ index - 1 ].m_ticks == no_time )
			return no_time;

		return splits[ index ].m_ticks - splits[ index - 1 ].m_ticks;
	}

	const split_t* find_split( const split_t* splits, std::size_t count, const char* name ) noexcept {
		if( !splits || !name || !name[ 0 ] )
			return nullptr;

		for( std::size_t index = 0; index < count; ++index ) {
			if( std::strncmp( splits[ index ].m_name, name, max_store_split_name ) == 0 )
				return &splits[ index ];
		}

		return nullptr;
	}

	namespace {
		// a split's best segment: its gold, or the attempt's segment that beat
		// it; no_time without either.
		std::int32_t best_segment( const char* name, const split_t* golds, std::size_t gold_count,
		                           const live_split_t* splits, std::size_t split_count ) noexcept {
			const split_t* gold = find_split( golds, gold_count, name );
			std::int32_t   best = gold ? gold->m_ticks : no_time;
			for( std::size_t index = 0; splits && index < split_count; ++index ) {
				if( splits[ index ].m_new_gold && std::strcmp( splits[ index ].m_split.m_name, name ) == 0 &&
				    is_gold( splits[ index ].m_segment, best ) )
					best = splits[ index ].m_segment;
			}

			return best;
		}

		// adds a segment to a sum; both stay no_time once one is missing.
		std::int32_t add_segment( std::int32_t sum, std::int32_t segment ) noexcept {
			if( sum == no_time || segment == no_time || segment < 0 )
				return no_time;

			const std::int64_t total = static_cast< std::int64_t >( sum ) + segment;
			return total > std::numeric_limits< std::int32_t >::max( ) ? no_time : static_cast< std::int32_t >( total );
		}
	}

	std::int32_t sum_of_best( const split_t* route, std::size_t route_count, const split_t* golds,
	                          std::size_t gold_count, const live_split_t* splits, std::size_t split_count ) noexcept {
		std::int32_t sum = route && route_count > 0 ? 0 : no_time;
		for( std::size_t index = 0; index < route_count && sum != no_time; ++index )
			sum = add_segment( sum, best_segment( route[ index ].m_name, golds, gold_count, splits, split_count ) );

		return sum;
	}

	bool route_segment( const split_t* route, std::size_t route_count, const split_t* run,
	                    std::size_t index ) noexcept {
		const split_t* at = run ? find_split( route, route_count, run[ index ].m_name ) : nullptr;
		if( !at )
			return true;

		const auto position = static_cast< std::size_t >( at - route );
		if( position == 0 || index == 0 )
			return position == 0 && index == 0;

		return std::strncmp( route[ position - 1 ].m_name, run[ index - 1 ].m_name, max_store_split_name ) == 0;
	}

	std::size_t fold_golds( const split_t* run, std::size_t run_count, split_t* golds, std::size_t gold_count,
	                        std::size_t capacity, const split_t* route, std::size_t route_count ) noexcept {
		for( std::size_t index = 0; run && index < run_count; ++index ) {
			const std::int32_t segment = segment_ticks( run, run_count, index );
			const char*        name    = run[ index ].m_name;
			if( segment == no_time || segment < 0 || !name[ 0 ] || !route_segment( route, route_count, run, index ) )
				continue;

			std::size_t at = 0;
			while( at < gold_count && std::strcmp( golds[ at ].m_name, name ) != 0 )
				++at;
			if( at == capacity )
				continue;
			if( at == gold_count ) {
				golds[ at ]         = run[ index ];
				golds[ at ].m_ticks = no_time;
				++gold_count;
			}
			if( is_gold( segment, golds[ at ].m_ticks ) )
				golds[ at ].m_ticks = segment;
		}

		return gold_count;
	}

	std::int32_t finish_segment( const split_t* splits, std::size_t count, std::int32_t ticks, const split_t* route,
	                             std::size_t route_count ) noexcept {
		if( !splits || count == 0 || ticks == no_time || splits[ count - 1 ].m_ticks == no_time ||
		    splits[ count - 1 ].m_ticks > ticks )
			return no_time;
		if( route && route_count > 0 &&
		    std::strncmp( route[ route_count - 1 ].m_name, splits[ count - 1 ].m_name, max_store_split_name ) != 0 )
			return no_time;

		return ticks - splits[ count - 1 ].m_ticks;
	}

	std::int32_t finished_sum_of_best( const split_t* golds, std::size_t gold_count, const live_split_t* splits,
	                                   std::size_t split_count ) noexcept {
		std::int32_t sum = splits && split_count > 0 ? 0 : no_time;
		for( std::size_t index = 0; index < split_count && sum != no_time; ++index )
			sum = add_segment( sum,
			                   best_segment( splits[ index ].m_split.m_name, golds, gold_count, splits, split_count ) );

		return sum;
	}

	// ---- comparisons ------------------------------------------------------------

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
		case comparison_t::personal_best:
			count = std::min( pb_count, capacity );
			std::copy_n( source.m_pb_splits, count, splits );
			final_ticks = source.m_pb_ticks;
			break;

		case comparison_t::best_segments: {
			// a missing gold leaves every split after it unknown.
			count = std::min( route_count, capacity );
			std::int32_t sum{ };
			for( std::size_t index = 0; index < count; ++index ) {
				splits[ index ] = route[ index ];
				sum = add_segment( sum, best_segment( route[ index ].m_name, source.m_golds, gold_count, nullptr, 0 ) );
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
			if( source.m_board_run_splits && source.m_board_run_split_count > 0 ) {
				count = std::min( source.m_board_run_split_count, capacity );
				std::copy_n( source.m_board_run_splits, count, splits );
				break;
			}

			// the route's names, so the splits ahead still list.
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

	std::size_t build_player_comparison( comparison_t comparison, const comparison_source_t& source,
	                                     const split_t* compare, std::size_t compare_count, split_t* splits,
	                                     std::size_t capacity ) noexcept {
		std::size_t count{ };
		const auto  add = [ & ]( const split_t& split ) {
            if( count < capacity )
                splits[ count++ ] = split;
		};
		const auto halves = [ & ]( const split_t* hits, std::size_t hit_count ) {
			for( std::size_t index = 0; hits && index < hit_count; ++index ) {
				player_split_t player{ };
				if( player_split( hits[ index ].m_name, player ) )
					add( hits[ index ] );
			}
		};
		if( !splits )
			return 0;

		switch( comparison ) {
		case comparison_t::personal_best:
			halves( source.m_pb_hits, source.m_pb_hit_count );
			break;

		case comparison_t::world_record:
		case comparison_t::board_run:
			halves( source.m_board_run_hits, source.m_board_run_hit_count );
			break;

		case comparison_t::best_segments: {
			// a half the route keeps as it is (one player's only) is its own
			// checkpoint; a pair's halves start at the checkpoint before.
			const std::size_t gold_count = source.m_golds ? source.m_gold_count : 0;
			for( std::size_t index = 0; compare && index < compare_count; ++index ) {
				player_split_t player{ };
				if( player_split( compare[ index ].m_name, player ) ) {
					add( compare[ index ] );
					continue;
				}

				const std::int32_t start = index > 0 ? compare[ index - 1 ].m_ticks : 0;
				for( std::size_t gold = 0; gold < gold_count; ++gold ) {
					if( !player_split( source.m_golds[ gold ].m_name, player ) ||
					    std::strcmp( player.m_checkpoint, compare[ index ].m_name ) != 0 )
						continue;

					split_t split{ source.m_golds[ gold ] };
					split.m_ticks = add_segment( start, split.m_ticks );
					add( split );
				}
			}
			break;
		}

		default:
			break;
		}

		return count;
	}

	void row_players( const char* row, const char* const* rules, std::size_t rule_count, const live_split_t* hits,
	                  std::size_t hit_count, const split_t* compare, std::size_t compare_count,
	                  row_players_t& players ) noexcept {
		players = { };
		for( player_pill_t& pill : players.m_players ) {
			pill.m_ticks   = no_time;
			pill.m_compare = no_time;
		}
		if( !row )
			return;

		copy_text( players.m_name, row );
		// every split name the row's players can come from, in turn.
		const auto each = [ & ]( auto&& visit ) {
			for( std::size_t index = 0; rules && index < rule_count; ++index )
				visit( rules[ index ] );
			for( std::size_t index = 0; hits && index < hit_count; ++index )
				visit( hits[ index ].m_split.m_name );
			for( std::size_t index = 0; compare && index < compare_count; ++index )
				visit( compare[ index ].m_name );
		};

		// a coop chamber: some split's partner is named too.
		bool coop = false;
		each( [ & ]( const char* name ) {
			player_split_t player{ };
			if( coop || !player_split( name, player ) )
				return;

			each( [ & ]( const char* other ) { coop = coop || std::strcmp( other, player.m_partner ) == 0; } );
		} );
		if( !coop )
			return;

		// a split of this row's: one player's only (the row itself), or a
		// half of the checkpoint the row is.
		player_split_t own{ };
		const bool     single = player_split( row, own );
		if( single )
			copy_text( players.m_name, own.m_checkpoint );
		each( [ & ]( const char* name ) {
			player_split_t player{ };
			if( !player_split( name, player ) ||
			    ( single ? std::strcmp( name, row ) != 0 : std::strcmp( player.m_checkpoint, row ) != 0 ) )
				return;

			copy_text( players.m_players[ player.m_orange ? 1 : 0 ].m_split, name );
		} );

		for( player_pill_t& pill : players.m_players ) {
			if( !pill.m_split[ 0 ] )
				continue;

			const split_t* reference = find_split( compare, compare_count, pill.m_split );
			pill.m_compare           = reference ? reference->m_ticks : no_time;
			for( std::size_t index = 0; hits && index < hit_count; ++index ) {
				if( std::strcmp( hits[ index ].m_split.m_name, pill.m_split ) != 0 )
					continue;

				pill.m_ticks = hits[ index ].m_split.m_ticks;
				pill.m_gold  = hits[ index ].m_new_gold;
			}
		}
	}

	std::size_t match_path( const path_point_t* path, std::size_t count, const vector_t& position,
	                        std::size_t hint ) noexcept {
		if( !path || count == 0 )
			return count;

		// the nearest point between first and last within the distance;
		// with a hint, each point on from it along the path counts as a unit
		// further and each point back as two, so of two passes of the same
		// place the one the player is on wins, and the path runs forward.
		const float limit   = path_match_distance * path_match_distance;
		const auto  nearest = [ path, count, &position, limit, hint ]( std::size_t first, std::size_t last,
                                                                      bool along ) noexcept {
            std::size_t best = count;
            float       best_cost{ };
            for( std::size_t index = first; index < last; ++index ) {
                const float x        = path[ index ].m_position.m_x - position.m_x;
                const float y        = path[ index ].m_position.m_y - position.m_y;
                const float z        = path[ index ].m_position.m_z - position.m_z;
                const float distance = x * x + y * y + z * z;
                if( distance >= limit )
                    continue;

                const float away = along ? ( index < hint ? 2.0f * static_cast< float >( hint - index )
				                                           : static_cast< float >( index - hint ) )
				                          : 0.0f;
                const float cost = distance + away * away;
                if( best == count || cost < best_cost ) {
                    best      = index;
                    best_cost = cost;
                }
            }
            return best;
		};

		// a window of 2 s back and 10 s on (a point every second tick)
		// around the last match; off it (far ahead, or a reset of the route)
		// the whole path is searched again.
		constexpr std::size_t back{ 60 };
		constexpr std::size_t ahead{ 300 };
		if( hint < count ) {
			const std::size_t found = nearest( hint > back ? hint - back : 0,
			                                   count - hint > ahead ? hint + ahead : count, true );
			if( found < count )
				return found;
		}

		return nearest( 0, count, false );
	}

	bool compare_command( Timer& timer, const char* id, char* line, std::size_t size ) {
		comparison_t comparison{ };
		if( comparison_named( id, comparison ) ) {
			timer.set_comparison( comparison );
			return true;
		}

		std::snprintf( line, size, "[p2sr] compare: unknown comparison '%s'; use pb, best, wr or run", id ? id : "" );
		return false;
	}

	std::size_t format_attempt_splits( const Timer& timer, char* line, std::size_t size ) {
		if( !line || size == 0 )
			return 0;

		line[ 0 ]        = '\0';
		std::size_t used = 0;
		for( std::size_t index = 0; index < timer.checkpoint_count( ); ++index ) {
			const split_t& split   = timer.checkpoints( )[ index ].m_split;
			const split_t* compare = find_split( timer.compare_splits( ), timer.compare_split_count( ), split.m_name );
			char           time[ 16 ];
			char           delta[ 16 ];
			std::int64_t   centiseconds{ };
			format_time( split.m_ticks, time, sizeof( time ), timer.interval_per_tick( ) );
			if( compare &&
			    delta_centiseconds( split.m_ticks, compare->m_ticks, centiseconds, timer.interval_per_tick( ) ) )
				format_delta_centiseconds( centiseconds, delta, sizeof( delta ) );
			else
				copy_text( delta, "-" );

			const int written = std::snprintf( line + used, size - used, "%s%s %s (%s)",
			                                   index == 0 ? "[p2sr] compare: " : ", ", split.m_name, time, delta );
			if( written < 0 || static_cast< std::size_t >( written ) >= size - used )
				break;
			used += static_cast< std::size_t >( written );
		}

		return used;
	}

	std::size_t format_player_rows( const Timer& timer, char* line, std::size_t size ) {
		if( !line || size == 0 )
			return 0;

		line[ 0 ]        = '\0';
		std::size_t used = 0;
		const auto  add  = [ & ]( const char* text ) {
            const int written = std::snprintf( line + used, size - used, "%s", text );
            if( written > 0 )
                used = std::min( used + static_cast< std::size_t >( written ), size - 1 );
		};
		for( std::size_t index = 0; index < timer.split_count( ); ++index ) {
			player_split_t player{ };
			if( !player_split( timer.splits( )[ index ].m_split.m_name, player ) )
				continue;

			// each row once: at its first player's split.
			bool before{ };
			for( std::size_t earlier = 0; earlier < index && !before; ++earlier ) {
				player_split_t other{ };
				before = player_split( timer.splits( )[ earlier ].m_split.m_name, other ) &&
				         std::strcmp( other.m_checkpoint, player.m_checkpoint ) == 0;
			}
			if( before )
				continue;

			// a solo chamber's "Orange Portal Trigger" has no players.
			row_players_t players{ };
			timer.players( player.m_checkpoint, players );
			if( !players.m_players[ 0 ].m_split[ 0 ] && !players.m_players[ 1 ].m_split[ 0 ] )
				continue;

			add( used == 0 ? "[p2sr] compare: players " : "; " );
			add( players.m_name );
			add( ":" );
			for( std::size_t side = 0; side < 2; ++side ) {
				const player_pill_t& pill = players.m_players[ side ];
				if( !pill.m_split[ 0 ] )
					continue;

				char         time[ 16 ];
				char         delta[ 16 ];
				char         text[ 48 ];
				std::int64_t centiseconds{ };
				copy_text( time, "-" );
				copy_text( delta, "-" );
				if( pill.m_ticks != no_time )
					format_time( pill.m_ticks, time, sizeof( time ), timer.interval_per_tick( ) );
				if( pill.m_ticks != no_time && pill.m_compare != no_time &&
				    delta_centiseconds( pill.m_ticks, pill.m_compare, centiseconds, timer.interval_per_tick( ) ) )
					format_delta_centiseconds( centiseconds, delta, sizeof( delta ) );
				std::snprintf( text, sizeof( text ), " %s %s (%s)", side == 0 ? "Blue" : "Orange", time, delta );
				add( text );
			}
		}

		return used;
	}

	std::size_t format_history( const Store& store, const char* map, char* line, std::size_t size,
	                            float interval_per_tick ) {
		if( !line || size == 0 )
			return 0;

		if( !store.opened( ) ) {
			const int written = std::snprintf( line, size,
			                                   "[p2sr]   run history: unavailable, so no attempt is saved" );
			return written < 0 ? 0 : std::min( static_cast< std::size_t >( written ), size - 1 );
		}

		session_stats_t session{ };
		store.session( session );
		int written = std::snprintf( line, size, "[p2sr]   run history: this session %u attempt%s, %u PB%s",
		                             static_cast< unsigned >( session.m_attempts ), session.m_attempts == 1 ? "" : "s",
		                             static_cast< unsigned >( session.m_pbs ), session.m_pbs == 1 ? "" : "s" );
		if( written < 0 || static_cast< std::size_t >( written ) >= size || !map || !map[ 0 ] )
			return written < 0 ? 0 : std::min( static_cast< std::size_t >( written ), size - 1 );

		const std::size_t used = static_cast< std::size_t >( written );
		chamber_stats_t   stats{ };
		if( !store.chamber( map, cm_category, stats ) )
			stats = { no_time, 0, 0, 0, 0, no_time, no_time, no_time };
		std::array< split_t, max_store_splits > splits{ };
		const std::size_t split_count = store.pb_splits( map, cm_category, splits.data( ), splits.size( ) );
		char              pb[ 16 ];
		format_time( stats.m_local_pb_ticks, pb, sizeof( pb ), interval_per_tick );

		// newest first: the first demo that was a PB when it was recorded is the PB's.
		std::vector< demo_t > demos( max_store_history );
		const std::size_t     demo_count = store.demos( map, demos.data( ), demos.size( ) );
		const char*           pb_demo    = nullptr;
		for( std::size_t index = 0; index < demo_count && !pb_demo; ++index ) {
			if( demos[ index ].m_pb )
				pb_demo = demos[ index ].m_file;
		}

		// a line too long for size is cut there.
		written = std::snprintf(
		    line + used, size - used, "; %s: %u attempt%s, %u finished, PB %s with %u split%s, PB demo %s", map,
		    static_cast< unsigned >( stats.m_attempts ), stats.m_attempts == 1 ? "" : "s",
		    static_cast< unsigned >( stats.m_finished ), pb, static_cast< unsigned >( split_count ),
		    split_count == 1 ? "" : "s", pb_demo ? pb_demo : "none" );

		return written < 0 ? used : std::min( used + static_cast< std::size_t >( written ), size - 1 );
	}

	std::size_t format_comparison( const Timer& timer, char* line, std::size_t size ) {
		if( !line || size == 0 )
			return 0;

		char final_time[ 16 ];
		format_time( timer.compare_ticks( ), final_time, sizeof( final_time ), timer.interval_per_tick( ) );
		char pace[ 16 ];
		format_delta( timer.pace( ), pace, sizeof( pace ), timer.interval_per_tick( ) );
		char pb[ 16 ];
		format_time( timer.pb_ticks( ), pb, sizeof( pb ), timer.interval_per_tick( ) );
		char local[ 16 ];
		format_time( timer.local_pb_ticks( ), local, sizeof( local ), timer.interval_per_tick( ) );
		const int written = std::snprintf(
		    line, size,
		    "[p2sr] compare: %s (%s) on %s, %u splits, final %s, path %u points, pace %s; this attempt %u splits; your "
		    "PB %s from %s with %u splits, the client's %s",
		    comparison_id( timer.comparison( ) ), timer.compare_label( ), timer.map( )[ 0 ] ? timer.map( ) : "no map",
		    static_cast< unsigned >( timer.compare_split_count( ) ), final_time,
		    static_cast< unsigned >( timer.compare_path_count( ) ), pace,
		    static_cast< unsigned >( timer.split_count( ) ), pb,
		    timer.pb_from_board( ) ? "your board run" : "the client",
		    static_cast< unsigned >( timer.pb_split_count( ) ), local );
		if( written < 0 || static_cast< std::size_t >( written ) >= size ) {
			line[ 0 ] = '\0';
			return 0;
		}

		return static_cast< std::size_t >( written );
	}

	std::size_t splits_reached( const split_t* splits, std::size_t count, std::int32_t ticks ) noexcept {
		std::size_t reached = 0;
		while( splits && reached < count && splits[ reached ].m_ticks <= ticks )
			++reached;

		return reached;
	}

	// ---- Timer ------------------------------------------------------------------

	Timer::~Timer( ) {
		remove( );
	}

	bool Timer::install( const timer_sources_t& sources ) {
		if( !sources.m_events )
			return false;

		remove( );
		m_sources = sources;
		if( !m_sources.m_unix_time )
			m_sources.m_unix_time = &unix_time;

		// a compared run's path loads into this, never growing it; without
		// the memory there is just no pace.
		if( m_sources.m_board_run ) {
			try {
				m_path.resize( max_path_points );
			} catch( const std::bad_alloc& ) {
				m_path.clear( );
			}
		}

		Events&    events = *m_sources.m_events;
		const bool added  = events.add_listener< map_loaded_event_t >( &on_map_loaded, this ) &&
		                   events.add_listener< cm_timer_start_event_t >( &on_start, this ) &&
		                   events.add_listener< cm_timer_stop_event_t >( &on_stop, this ) &&
		                   events.add_listener< restart_event_t >( &on_restart, this ) &&
		                   events.add_listener< level_end_event_t >( &on_level_end, this ) &&
		                   events.add_listener< mode_changed_event_t >( &on_mode_changed, this ) &&
		                   events.add_listener< frame_event_t >( &on_frame, this );
		if( !added ) {
			remove( );
			return false;
		}

		// the comparison setting; the config may have it from an earlier install.
		if( Config* config = m_sources.m_config ) {
			m_compare_setting = config->find( compare_setting );
			if( m_compare_setting == invalid_setting ) {
				setting_info_t info{ compare_setting,
				                     "client",
				                     "Timer",
				                     "Compare against",
				                     "What the timer's splits and final time are measured against: your PB, your best "
				                     "segments added up, the world record, or a run you chose on a chamber's board.",
				                     setting_type_t::choice,
				                     0.0,
				                     0.0,
				                     0.0,
				                     comparison_id( comparison_t::personal_best ) };
				info.m_choices      = comparison_choices( );
				info.m_choice_count = comparison_count;
				m_compare_setting   = config->add( info );
			}
			m_listening = m_compare_setting != invalid_setting && config->add_listener( &on_setting, this );
		}
		load_comparison( );

		return true;
	}

	void Timer::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		if( m_listening && m_sources.m_config )
			m_sources.m_config->remove_listener( &on_setting, this );
		m_listening       = false;
		m_compare_setting = invalid_setting;
		m_sources         = { };
		m_state           = timer_state_t::idle;
		m_ticks           = 0;
		m_following       = false;
		m_held_finish     = no_time;
	}

	void Timer::on_map_loaded( void* context, const map_loaded_event_t& event ) {
		auto*       timer = static_cast< Timer* >( context );
		const char* map   = event.m_map ? event.m_map : "";

		// another map: the last attempt's splits and its chamber's
		// comparison no longer apply. a restart reloads the same map and
		// keeps them until the next attempt starts.
		if( std::strncmp( timer->m_map, map, sizeof( timer->m_map ) ) != 0 ) {
			if( timer->m_state == timer_state_t::running && !timer->m_watching )
				timer->end_running( );
			copy_text( timer->m_map, map );
			timer->clear( );
			// the chamber's PB from the start, so the boards are asked for
			// the player's run before the first attempt.
			timer->load_pb( );
			timer->pick_pb( );
			timer->load_comparison( );
		}
	}

	void Timer::on_setting( void* context, setting_id_t setting ) {
		auto* timer = static_cast< Timer* >( context );
		if( setting == timer->m_compare_setting )
			timer->load_comparison( );
	}

	void Timer::set_comparison( comparison_t comparison ) {
		if( !comparison_id( comparison ) )
			return;

		if( m_sources.m_config && m_compare_setting != invalid_setting ) {
			m_sources.m_config->set_text( m_compare_setting, comparison_id( comparison ) );
			return;
		}

		m_chosen = comparison;
		load_comparison( );
	}

	void Timer::clear( ) {
		m_state                = timer_state_t::idle;
		m_ticks                = 0;
		m_split_count          = 0;
		m_following            = false;
		m_held_finish          = no_time;
		m_pb_ticks             = no_time;
		m_pb_split_count       = 0;
		m_pb_from_board        = false;
		m_local_pb_ticks       = no_time;
		m_local_pb_split_count = 0;
		m_stored_board_ticks   = no_time;
		m_gold_count           = 0;
		m_compare_split_count  = 0;
		m_compare_player_count = 0;
		m_compare_ticks        = no_time;
		m_path_count           = 0;
		m_path_match           = 0;
		m_pace                 = no_time;
		++m_revision;
	}

	void Timer::load_pb( ) {
		m_local_pb_ticks       = no_time;
		m_stored_board_ticks   = no_time;
		m_local_pb_split_count = 0;
		m_gold_count           = 0;
		m_finish_gold          = no_time;
		if( Store* store = m_sources.m_store; store && m_map[ 0 ] ) {
			chamber_stats_t stats{ };
			if( store->chamber( m_map, cm_category, stats ) ) {
				m_local_pb_ticks     = stats.m_local_pb_ticks;
				m_stored_board_ticks = stats.m_board_pb_ticks;
			}
			m_local_pb_split_count = store->pb_splits( m_map, cm_category, m_local_pb_splits.data( ),
			                                           m_local_pb_splits.size( ) );
			m_gold_count           = store->gold_splits( m_map, cm_category, m_golds.data( ), m_golds.size( ) );

			// the finish's gold is no split's: it counts, but never lists.
			const split_t* finish = find_split( m_golds.data( ), m_gold_count, finish_name( ) );
			if( finish ) {
				m_finish_gold = finish->m_ticks;
				const auto at = m_golds.begin( ) + ( finish - m_golds.data( ) );
				std::copy( at + 1, m_golds.begin( ) + static_cast< std::ptrdiff_t >( m_gold_count ), at );
				--m_gold_count;
			}
			// a run from before checkpoints has no golds of theirs.
			improve_golds( m_local_pb_splits.data( ), m_local_pb_split_count, m_local_pb_ticks );
		}
	}

	const char* Timer::finish_name( ) const noexcept {
		return m_sources.m_triggers ? m_sources.m_triggers->finish_name( ) : "Finish";
	}

	std::size_t Timer::set_route( split_t* route, std::size_t capacity ) const noexcept {
		const char*                             names[ max_store_splits ]{ };
		std::array< split_t, max_store_splits > splits{ };
		const std::size_t count = m_sources.m_triggers ? m_sources.m_triggers->split_names( names, max_store_splits )
		                                               : 0;
		for( std::size_t index = 0; index < count; ++index ) {
			copy_text( splits[ index ].m_name, names[ index ] );
			splits[ index ].m_ticks = no_time;
		}

		return fold_checkpoints( splits.data( ), count, route, capacity );
	}

	void Timer::improve_golds( const split_t* run, std::size_t count, std::int32_t ticks ) noexcept {
		std::array< split_t, max_store_splits > route{ };
		const std::size_t                       route_count = set_route( route.data( ), route.size( ) );
		std::array< split_t, max_store_splits > checkpoints{ };
		const std::size_t folded = fold_checkpoints( run, count, checkpoints.data( ), checkpoints.size( ) );
		m_gold_count = fold_golds( checkpoints.data( ), folded, m_golds.data( ), m_gold_count, m_golds.size( ),
		                           route.data( ), route_count );

		const std::int32_t finish = finish_segment( checkpoints.data( ), folded, ticks, route.data( ), route_count );
		if( is_gold( finish, m_finish_gold ) )
			m_finish_gold = finish;
	}

	void Timer::pick_pb( ) {
		// the player's own run as the boards know it now (time, and splits
		// once known); while they know none, the store's board time.
		board_run_t own{ };
		own.m_ticks            = no_time;
		own.m_splits           = m_own_splits.data( );
		own.m_split_capacity   = m_own_splits.size( );
		std::int32_t board     = m_stored_board_ticks;
		std::size_t  own_count = 0;
		if( m_sources.m_board_run && m_map[ 0 ] &&
		    m_sources.m_board_run( m_sources.m_context, m_map, comparison_t::personal_best, own ) &&
		    own.m_ticks != no_time ) {
			board     = own.m_ticks;
			own_count = std::min( own.m_split_count, own.m_split_capacity );
		}
		improve_golds( m_own_splits.data( ), own_count, own.m_ticks );

		// a local PB counts only when it beats the board run.
		m_pb_from_board              = board_pb_wins( m_local_pb_ticks, board );
		m_pb_ticks                   = m_pb_from_board ? board : m_local_pb_ticks;
		const split_t*    from       = m_pb_from_board ? m_own_splits.data( ) : m_local_pb_splits.data( );
		const std::size_t from_count = m_pb_from_board ? own_count : m_local_pb_split_count;
		std::copy_n( from, from_count, m_pb_splits.data( ) );
		m_pb_split_count = from_count;

		// splits already taken measure against the PB picked now.
		for( std::size_t index = 0; index < m_split_count; ++index ) {
			live_split_t&  live = m_splits[ index ];
			const split_t* pb   = find_split( m_pb_splits.data( ), m_pb_split_count, live.m_split.m_name );
			live.m_pb_delta     = pb ? delta( live.m_split.m_ticks, pb->m_ticks ) : no_time;
		}
	}

	void Timer::load_route( ) {
		m_route_revision = m_sources.m_triggers ? m_sources.m_triggers->revision( ) : 0;
		std::array< split_t, max_store_splits > pb{ };
		const std::size_t pb_count  = fold_checkpoints( m_pb_splits.data( ), m_pb_split_count, pb.data( ), pb.size( ) );
		const std::size_t set_count = set_route( m_route.data( ), m_route.size( ) );

		// a PB with splits the set doesn't have (another set's, a mod's) is
		// the route. else the set's checkpoints are, with the PB's times: a
		// board run read with an older category lacks some of them,
		// and the sum of best counts every one.
		const bool within = set_count > 0 &&
		                    std::all_of( pb.begin( ), pb.begin( ) + static_cast< std::ptrdiff_t >( pb_count ),
		                                 [ & ]( const split_t& split ) {
			                                 return find_split( m_route.data( ), set_count, split.m_name ) != nullptr;
		                                 } );
		if( pb_count > 0 && !within ) {
			std::copy_n( pb.data( ), pb_count, m_route.data( ) );
			m_route_count = pb_count;
			return;
		}

		m_route_count = set_count;
		for( std::size_t index = 0; index < pb_count; ++index ) {
			const split_t* at = find_split( m_route.data( ), set_count, pb[ index ].m_name );
			m_route[ static_cast< std::size_t >( at - m_route.data( ) ) ].m_ticks = pb[ index ].m_ticks;
		}
	}

	comparison_source_t Timer::comparison_source( comparison_t comparison, board_run_t& run,
	                                              std::array< split_t, max_store_splits >& checkpoints,
	                                              bool                                     view ) const {
		// the board run as the boards know it now; asking never waits.
		const bool board = comparison == comparison_t::world_record || comparison == comparison_t::board_run;
		const auto ask   = view && m_sources.m_view_board_run ? m_sources.m_view_board_run : m_sources.m_board_run;
		if( !board || !ask || !m_map[ 0 ] || !ask( m_sources.m_context, m_map, comparison, run ) ) {
			run.m_ticks       = no_time;
			run.m_label[ 0 ]  = '\0';
			run.m_split_count = run.m_path_count = 0;
		}

		// the PB's checkpoints are the route.
		const std::size_t run_count        = run.m_splits ? std::min( run.m_split_count, run.m_split_capacity ) : 0;
		const std::size_t checkpoint_count = fold_checkpoints( run.m_splits, run_count, checkpoints.data( ),
		                                                       checkpoints.size( ) );
		const std::size_t pb_count         = m_pb_split_count > 0 ? m_route_count : 0;
		return {
		    m_route.data( ),     pb_count,         m_pb_ticks,      m_golds.data( ), m_gold_count,  run.m_ticks,
		    checkpoints.data( ), checkpoint_count, m_route.data( ), m_route_count,   m_finish_gold, m_pb_splits.data( ),
		    m_pb_split_count,    run.m_splits,     run_count };
	}

	std::size_t Timer::comparison_splits( comparison_t comparison, split_t* splits, std::size_t capacity,
	                                      std::int32_t& final_ticks ) const {
		std::array< split_t, max_store_splits > run_splits{ };
		std::array< split_t, max_store_splits > checkpoints{ };
		board_run_t                             run{ };
		run.m_splits         = run_splits.data( );
		run.m_split_capacity = run_splits.size( );
		return build_comparison( comparison, comparison_source( comparison, run, checkpoints, true ), splits, capacity,
		                         final_ticks );
	}

	void Timer::load_comparison( ) {
		load_route( );

		comparison_t chosen = m_chosen;
		if( m_sources.m_config && m_compare_setting != invalid_setting &&
		    !comparison_named( m_sources.m_config->text( m_compare_setting ), chosen ) )
			chosen = comparison_t::personal_best;

		board_run_t run{ };
		run.m_splits         = m_board_run_splits.data( );
		run.m_split_capacity = m_board_run_splits.size( );
		run.m_path           = m_path.data( );
		run.m_path_capacity  = m_path.size( );
		if( m_sources.m_board_revision )
			m_board_revision = m_sources.m_board_revision( m_sources.m_context );
		std::array< split_t, max_store_splits > checkpoints{ };
		const comparison_source_t               source = comparison_source( chosen, run, checkpoints );
		const bool board       = chosen == comparison_t::world_record || chosen == comparison_t::board_run;
		m_comparison           = chosen;
		m_compare_split_count  = build_comparison( chosen, source, m_compare_splits.data( ), m_compare_splits.size( ),
		                                           m_compare_ticks );
		m_compare_player_count = build_player_comparison( chosen, source, m_compare_splits.data( ),
		                                                  m_compare_split_count, m_compare_players.data( ),
		                                                  m_compare_players.size( ) );
		copy_text( m_compare_label, board && run.m_label[ 0 ] ? run.m_label : comparison_short_label( chosen ) );

		// a new path matches from its start (the whole path is searched when
		// the player is far past it); the same one keeps its place.
		const std::size_t path_count = std::min( run.m_path_count, run.m_path_capacity );
		if( path_count != m_path_count ) {
			m_path_count = path_count;
			m_path_match = 0;
			m_pace       = no_time;
		}
		update_checkpoints( );
		++m_revision;
	}

	void Timer::on_mode_changed( void* context, const mode_changed_event_t& event ) {
		auto* timer = static_cast< Timer* >( context );

		// an attempt that touched practice mode is never a PB.
		timer->m_practice_mode = event.m_mode == run_mode_t::practice;
		if( timer->m_state == timer_state_t::running && !timer->m_watching )
			timer->m_practice = timer->m_practice || timer->m_practice_mode;
	}

	void Timer::on_frame( void* context, const frame_event_t& event ) {
		auto*               timer = static_cast< Timer* >( context );
		const game_state_t& state = *event.m_state;
		if( state.m_interval_per_tick > 0.0f )
			timer->m_interval = state.m_interval_per_tick;
		timer->m_challenge_mode = state.m_challenge_mode;

		// a board, or a compared board run's splits or path, arrived: the
		// PB (the player's own run may beat the local one) and the
		// comparison are worked out again, once.
		if( timer->m_sources.m_board_revision &&
		    timer->m_sources.m_board_revision( timer->m_sources.m_context ) != timer->m_board_revision ) {
			timer->pick_pb( );
			timer->load_comparison( );
		} else if( timer->m_sources.m_triggers &&
		           timer->m_sources.m_triggers->revision( ) != timer->m_route_revision ) {
			// another trigger set: the route and the finish's name may have
			// changed with it.
			timer->load_pb( );
			timer->pick_pb( );
			timer->load_comparison( );
		}

		if( timer->m_watching ) {
			timer->follow_watch( state );
			return;
		}

		if( timer->m_state != timer_state_t::running ) {
			timer->m_coop = state.m_coop_role != coop_role_t::none;
			return;
		}

		// a held finish is the time shown until the host's stop.
		if( timer->m_held_finish != no_time ) {
			timer->m_ticks = timer->m_held_finish;
			return;
		}

		timer->check_legal( );

		// ticks, never wall clock: the game's tick since the start.
		const std::int32_t elapsed = state.m_tick - timer->m_start_tick;
		timer->m_ticks             = elapsed > 0 ? elapsed : 0;

		// the pace against a compared run's path, once per tick: the player
		// standing still falls behind; off the run's route it holds.
		if( timer->m_path_count > 0 && state.m_player.m_known && state.m_tick != timer->m_pace_tick ) {
			timer->m_pace_tick      = state.m_tick;
			const std::size_t match = match_path( timer->m_path.data( ), timer->m_path_count, state.m_player.m_position,
			                                      timer->m_path_match );
			if( match < timer->m_path_count ) {
				timer->m_path_match = match;
				timer->m_pace       = timer->m_ticks - timer->m_path[ match ].m_ticks;
			}
		}
	}

	void Timer::on_start( void* context, const cm_timer_start_event_t& event ) {
		auto* timer = static_cast< Timer* >( context );

		// the engine's timer runs: the game is played, not a demo.
		timer->stop_watching( );

		// a start while running is the same attempt: the game
		// counting it again from zero within the level, which the attempt's
		// time follows, or a coop guest's own start of an attempt that
		// already follows the host's, seen a snapshot later. only a held
		// finish ends here.
		if( timer->m_state == timer_state_t::running ) {
			if( timer->m_held_finish == no_time ) {
				if( !timer->m_following ) {
					timer->m_start_tick = event.m_tick;
					timer->m_ticks      = 0;
				}
				return;
			}
			timer->end_running( );
		}
		if( timer->m_enabled.load( std::memory_order_relaxed ) )
			timer->start( event.m_tick );
	}

	void Timer::on_stop( void* context, const cm_timer_stop_event_t& event ) {
		auto* timer = static_cast< Timer* >( context );
		if( timer->m_state != timer_state_t::running || timer->m_watching )
			return;

		// a coop guest's own finish of the host's attempt waits for the
		// host's stop, which brings the host's last splits before it.
		if( timer->m_following ) {
			if( !event.m_finished ) {
				timer->end_running( );
				return;
			}
			timer->m_held_finish = event.m_ticks;
			timer->m_ticks       = event.m_ticks;
			return;
		}

		// the game's own count is the official time.
		timer->end( event.m_finished ? attempt_result_t::finished : attempt_result_t::reset, event.m_ticks );
	}

	void Timer::on_restart( void* context, const restart_event_t& ) {
		auto* timer = static_cast< Timer* >( context );
		if( timer->m_state == timer_state_t::running && !timer->m_watching )
			timer->end_running( );
	}

	void Timer::on_level_end( void* context, const level_end_event_t& ) {
		auto* timer = static_cast< Timer* >( context );
		if( timer->m_state == timer_state_t::running && !timer->m_watching )
			timer->end_running( );
	}

	void Timer::save_state( timer_snapshot_t& snapshot ) const noexcept {
		snapshot.m_taken = true;
		snapshot.m_state = m_state;
		std::memcpy( snapshot.m_map, m_map, sizeof( snapshot.m_map ) );
		snapshot.m_start_tick  = m_start_tick;
		snapshot.m_ticks       = m_ticks;
		snapshot.m_started_at  = m_started_at;
		snapshot.m_not_legal   = m_not_legal;
		snapshot.m_following   = m_following;
		snapshot.m_held_finish = m_held_finish;
		snapshot.m_splits      = m_splits;
		snapshot.m_split_count = m_split_count;
		snapshot.m_path_match  = m_path_match;
		snapshot.m_pace_tick   = m_pace_tick;
		snapshot.m_pace        = m_pace;
	}

	bool Timer::restore_state( const timer_snapshot_t& snapshot ) noexcept {
		if( !snapshot.m_taken || m_watching || std::strncmp( snapshot.m_map, m_map, sizeof( m_map ) ) != 0 )
			return false;

		m_state       = snapshot.m_state;
		m_start_tick  = snapshot.m_start_tick;
		m_ticks       = snapshot.m_ticks;
		m_started_at  = snapshot.m_started_at;
		m_not_legal   = snapshot.m_not_legal;
		m_following   = snapshot.m_following;
		m_held_finish = snapshot.m_held_finish;
		m_splits      = snapshot.m_splits;
		m_split_count = snapshot.m_split_count;
		m_path_match  = snapshot.m_path_match;
		m_pace_tick   = snapshot.m_pace_tick;
		m_pace        = snapshot.m_pace;
		update_checkpoints( );
		// a loaded savestate is practice: the attempt can never be stored.
		m_practice = true;
		m_saved    = false;
		++m_revision;
		return true;
	}

	void Timer::start( std::int32_t tick ) {
		m_state       = timer_state_t::running;
		m_start_tick  = tick;
		m_ticks       = 0;
		m_split_count = 0;
		m_started_at  = m_sources.m_unix_time ? m_sources.m_unix_time( ) : 0;
		m_practice    = m_practice_mode;
		m_golds_shown = !m_practice_mode;
		m_not_legal   = 0;
		m_saved       = false;
		m_following   = false;
		m_held_finish = no_time;

		// the pace starts again from the run's first point.
		m_path_match = 0;
		m_pace       = no_time;

		// the comparison comes from the store's cache and what the boards
		// know: read once here, never per tick.
		load_pb( );
		pick_pb( );
		load_comparison( );

		if( m_sources.m_events )
			m_sources.m_events->dispatch(
			    timer_start_event_t{ timer_kind_t::challenge_mode, m_map, cm_category, tick } );
		// after the start went out: run mode forgets the last attempt's
		// settings there, so they don't mark this one.
		check_legal( );
	}

	void Timer::end( attempt_result_t result, std::int32_t ticks ) {
		m_ticks       = ticks;
		m_state       = result == attempt_result_t::finished ? timer_state_t::finished : timer_state_t::idle;
		m_held_finish = no_time;
		check_legal( );

		// an attempt that doesn't count is never stored: not as a PB,
		// a gold or a finished attempt.
		m_saved = false;
		if( Store* store = m_sources.m_store; store && m_map[ 0 ] && counts( ) ) {
			attempt_t attempt{ };
			copy_text( attempt.m_map, m_map );
			copy_text( attempt.m_category, cm_category );
			attempt.m_result     = result;
			attempt.m_ticks      = ticks;
			attempt.m_started_at = m_started_at;
			attempt.m_practice   = m_practice;
			attempt.m_coop       = m_coop;

			std::array< split_t, max_store_splits + 1 > splits{ };
			for( std::size_t index = 0; index < m_split_count; ++index )
				splits[ index ] = m_splits[ index ].m_split;

			// the finish, without a time, after the splits: its segment's gold.
			std::size_t count = m_split_count;
			if( result == attempt_result_t::finished && count > 0 ) {
				copy_text( splits[ count ].m_name, finish_name( ) );
				splits[ count++ ].m_ticks = no_time;
			}
			store->record_attempt( attempt, splits.data( ), count );
			// a store that couldn't open drops the write; the panel then
			// mustn't say "Saved".
			m_saved = store->opened( );
		}

		if( Events* events = m_sources.m_events ) {
			if( result == attempt_result_t::finished )
				events->dispatch(
				    timer_finish_event_t{ timer_kind_t::challenge_mode, ticks, m_interval,
				                          static_cast< double >( ticks ) * static_cast< double >( m_interval ) } );
			else
				events->dispatch( timer_reset_event_t{ timer_kind_t::challenge_mode, ticks } );
		}

		if( result == attempt_result_t::reset )
			m_ticks = 0;
	}

	void Timer::check_legal( ) {
		if( m_sources.m_not_legal )
			m_not_legal |= m_sources.m_not_legal( m_sources.m_context );
	}

	void Timer::end_running( ) {
		if( m_held_finish != no_time )
			end( attempt_result_t::finished, m_held_finish );
		else
			end( attempt_result_t::reset, m_ticks );
	}

	bool Timer::split( const char* name, std::int32_t tick ) {
		if( m_state != timer_state_t::running || m_following || m_watching )
			return false;

		return add_split( name, tick - m_start_tick );
	}

	bool Timer::follow_start( std::int32_t tick ) {
		if( m_watching )
			return false;

		// the guest's own start came first: the host's tick is the start, and
		// the host's splits, all of them, replace any taken locally.
		if( m_state == timer_state_t::running && !m_following ) {
			m_start_tick  = tick;
			m_split_count = 0;
			m_following   = true;
			update_checkpoints( );
			return true;
		}

		// a new attempt of the host's while its last one still runs here.
		if( m_state == timer_state_t::running )
			end_running( );
		if( !m_enabled.load( std::memory_order_relaxed ) )
			return false;

		start( tick );
		m_following = true;
		return true;
	}

	bool Timer::follow_split( const char* name, std::int32_t ticks ) {
		return m_state == timer_state_t::running && m_following && add_split( name, ticks );
	}

	bool Timer::follow_stop( std::int32_t ticks, bool finished ) {
		if( m_state != timer_state_t::running || !m_following )
			return false;

		end( finished ? attempt_result_t::finished : attempt_result_t::reset, ticks );
		return true;
	}

	bool Timer::add_split( const char* name, std::int32_t ticks ) {
		if( !name || !name[ 0 ] || m_split_count >= m_splits.size( ) )
			return false;

		measure_split( name, ticks );
		const live_split_t& live = m_splits[ m_split_count++ ];
		update_checkpoints( );

		// the CM timer's splits all come from split triggers.
		if( m_sources.m_events )
			m_sources.m_events->dispatch( timer_split_event_t{ timer_kind_t::challenge_mode, live.m_split.m_name,
			                                                   static_cast< std::int32_t >( m_split_count - 1 ),
			                                                   live.m_split.m_ticks, live.m_segment, true } );

		return true;
	}

	void Timer::measure_split( const char* name, std::int32_t ticks ) {
		// a player's own split of a pair is a segment from the last
		// checkpoint both passed (player_segment_start), as golds store it;
		// every other split's is from the split before.
		std::int32_t previous = m_split_count ? m_splits[ m_split_count - 1 ].m_split.m_ticks : 0;
		// the hits so far and this one, which pairs a half before it too.
		std::array< split_t, max_store_splits + 1 > hits{ };
		for( std::size_t index = 0; index < m_split_count; ++index )
			hits[ index ] = m_splits[ index ].m_split;
		copy_text( hits[ m_split_count ].m_name, name );
		hits[ m_split_count ].m_ticks = ticks;
		// the pairs still to come: the trigger set's, and the comparison's
		// players without a set, as update_checkpoints waits for them.
		const char* names[ 2 * max_store_splits ]{ };
		std::size_t name_count = m_sources.m_triggers ? m_sources.m_triggers->split_names( names, max_store_splits )
		                                              : 0;
		for( std::size_t index = 0; index < m_compare_player_count; ++index )
			names[ name_count++ ] = m_compare_players[ index ].m_name;
		player_split_t player{ };
		if( player_split( name, player ) && paired_split( player, hits.data( ), m_split_count + 1, names, name_count ) )
			previous = player_segment_start( hits.data( ), m_split_count + 1, m_split_count, names, name_count );
		measure( name, ticks, previous, m_pb_splits.data( ), m_pb_split_count, m_splits[ m_split_count ] );
	}

	void Timer::players( const char* row, row_players_t& players ) const noexcept {
		const char*       rules[ max_store_splits ]{ };
		const std::size_t rule_count =
		    m_sources.m_triggers ? m_sources.m_triggers->split_names( rules, max_store_splits ) : 0;
		row_players( row, rules, rule_count, m_splits.data( ), m_split_count, m_compare_players.data( ),
		             m_compare_player_count, players );
	}

	void Timer::measure( const char* name, std::int32_t ticks, std::int32_t previous, const split_t* pb_splits,
	                     std::size_t pb_count, live_split_t& live ) const noexcept {
		live = { };
		copy_text( live.m_split.m_name, name );

		live.m_split.m_ticks = ticks > 0 ? ticks : 0;
		live.m_segment       = live.m_split.m_ticks - previous;

		const split_t* pb = find_split( pb_splits, pb_count, name );
		// no gold in practice: nothing shows one or a time save.
		const split_t* gold = shows_golds( ) ? find_split( m_golds.data( ), m_gold_count, name ) : nullptr;
		live.m_pb_delta     = pb ? delta( live.m_split.m_ticks, pb->m_ticks ) : no_time;
		live.m_gold         = gold ? gold->m_ticks : no_time;
		live.m_new_gold     = shows_golds( ) && is_gold( live.m_segment, live.m_gold );
	}

	void Timer::update_checkpoints( ) noexcept {
		const char*       names[ max_store_splits ]{ };
		const std::size_t name_count =
		    m_sources.m_triggers ? m_sources.m_triggers->split_names( names, max_store_splits ) : 0;
		const auto waits_for = [ & ]( const char* partner ) {
			const auto is_partner = [ partner ]( const char* name ) { return std::strcmp( name, partner ) == 0; };
			return std::none_of( m_splits.begin( ), m_splits.begin( ) + static_cast< std::ptrdiff_t >( m_split_count ),
			                     [ & ]( const live_split_t& live ) { return is_partner( live.m_split.m_name ); } ) &&
			       ( std::any_of( names, names + name_count, is_partner ) ||
			         find_split( m_compare_players.data( ), m_compare_player_count, partner ) );
		};

		// a checkpoint only one player has reached isn't one yet: its other
		// half is in the trigger set, or in the comparison without a set.
		std::array< split_t, max_store_splits > hits{ };
		std::size_t                             count{ };
		for( std::size_t index = 0; index < m_split_count; ++index ) {
			player_split_t player{ };
			if( !player_split( m_splits[ index ].m_split.m_name, player ) || !waits_for( player.m_partner ) )
				hits[ count++ ] = m_splits[ index ].m_split;
		}

		std::array< split_t, max_store_splits > checkpoints{ };
		m_checkpoint_count = fold_checkpoints( hits.data( ), count, checkpoints.data( ), checkpoints.size( ) );
		std::int32_t previous{ };
		for( std::size_t index = 0; index < m_checkpoint_count; ++index ) {
			measure( checkpoints[ index ].m_name, checkpoints[ index ].m_ticks, previous, m_route.data( ),
			         m_route_count, m_checkpoints[ index ] );
			previous = m_checkpoints[ index ].m_split.m_ticks;
		}
	}

	// ---- a watched demo's run -------------------------------------------------

	bool Timer::watch( const char* map, watched_poll_fn_t poll, void* poll_context ) {
		if( !map || !map[ 0 ] || !m_enabled.load( std::memory_order_relaxed ) )
			return false;

		// a live attempt still running ends as the level's end would end it.
		if( m_state == timer_state_t::running && !m_watching )
			end_running( );

		m_watching           = true;
		m_watch_seen         = false;
		m_watch_base         = 0;
		m_watch_idle         = 0;
		m_watch_offset       = 0;
		m_watch_ticks        = no_time;
		m_watch_split_count  = 0;
		m_watch_start        = no_time;
		m_watch_poll         = poll;
		m_watch_poll_context = poll_context;
		m_saved              = false;

		// the chamber's PB, golds and comparison as they are now: the demo
		// may be of the attempt that just set them.
		copy_text( m_map, map );
		clear( );
		load_pb( );
		pick_pb( );
		load_comparison( );

		return true;
	}

	bool Timer::set_watched_run( const watched_run_t& run ) {
		if( !m_watching )
			return false;

		m_watch_offset      = run.m_offset;
		m_watch_ticks       = run.m_ticks;
		m_watch_start       = run.m_start_tick;
		m_watch_split_count = run.m_splits ? std::min( run.m_split_count, m_watch_splits.size( ) ) : 0;
		std::copy_n( run.m_splits, m_watch_split_count, m_watch_splits.data( ) );

		// the splits are taken again at the next frame.
		m_split_count = 0;
		update_checkpoints( );
		++m_revision;

		return true;
	}

	void Timer::stop_watching( ) {
		if( !m_watching )
			return;

		m_watching          = false;
		m_watch_split_count = 0;
		m_watch_poll        = nullptr;
		m_state             = timer_state_t::idle;
		m_ticks             = 0;
		m_split_count       = 0;
		update_checkpoints( );
		++m_revision;
	}

	void Timer::follow_watch( const game_state_t& state ) {
		// the splits, once the demo's reader has them.
		watched_run_t run{ };
		if( m_watch_poll && m_watch_poll( m_watch_poll_context, run ) ) {
			m_watch_poll = nullptr;
			set_watched_run( run );
		}

		// a seek back stops playback and loads the map again; only a longer
		// stop (the demo's end, or a demo that never started) ends the watch.
		if( !state.m_demo_playback || state.m_loading ) {
			if( !state.m_loading && ++m_watch_idle > ( m_watch_seen ? watch_gap_frames : watch_start_frames ) )
				stop_watching( );
			return;
		}

		// the game's tick during playback is the demo's own: counted from
		// the first frame shown, it holds through a seek back.
		m_watch_idle = 0;
		if( !m_watch_seen ) {
			m_watch_seen = true;
			m_watch_base = state.m_tick;
		}
		const std::int32_t position = state.m_tick - m_watch_base;
		show_watched( m_watch_start != no_time ? state.m_tick - m_watch_start
		                                       : ( position > 0 ? position : 0 ) + m_watch_offset );
	}

	void Timer::show_watched( std::int32_t ticks ) {
		const bool         finished = m_watch_ticks != no_time && ticks >= m_watch_ticks - watch_end_ticks;
		const std::int32_t shown    = finished ? m_watch_ticks : ( ticks > 0 ? ticks : 0 );

		// the splits change only when one is reached, or a rewind went back
		// past one: then they are taken again from the first.
		const std::size_t reached = splits_reached( m_watch_splits.data( ), m_watch_split_count, shown );
		const bool        changed = reached != m_split_count;
		if( reached < m_split_count )
			m_split_count = 0;
		while( m_split_count < reached ) {
			measure_split( m_watch_splits[ m_split_count ].m_name, m_watch_splits[ m_split_count ].m_ticks );
			++m_split_count;
		}
		if( changed )
			update_checkpoints( );

		m_state = finished ? timer_state_t::finished : timer_state_t::running;
		m_ticks = shown;
	}

	std::int32_t Timer::chamber_sum_of_best( ) const noexcept {
		if( !shows_golds( ) )
			return no_time;

		// this attempt's new golds count only while it does: one that
		// doesn't never sets a gold.
		const std::size_t counted = counts( ) ? m_checkpoint_count : 0;
		std::int32_t      finish  = m_finish_gold;
		if( m_state == timer_state_t::finished && counted > 0 ) {
			const std::int32_t segment = m_ticks - m_checkpoints[ counted - 1 ].m_split.m_ticks;
			finish                     = is_gold( segment, finish ) ? segment : finish;
		}
		if( m_route_count > 0 )
			return add_segment( sum_of_best( m_route.data( ), m_route_count, m_golds.data( ), m_gold_count,
			                                 m_checkpoints.data( ), counted ),
			                    finish );

		return m_state == timer_state_t::finished
		           ? add_segment( finished_sum_of_best( m_golds.data( ), m_gold_count, m_checkpoints.data( ), counted ),
		                          finish )
		           : no_time;
	}
}
