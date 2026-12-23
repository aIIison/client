#include "run/splits.h"

#include "text.h"

#include <cstdio>
#include <cstring>
#include <limits>

// times as text, and the arithmetic of splits, segments and golds.
namespace p2sr::timer {
	// ---- times ------------------------------------------------------------------

	namespace {
		// a non-negative count of hundredths as text; prefix is "" or a sign.
		std::size_t format_centiseconds( std::int64_t centiseconds, const char* prefix, char* buffer,
		                                 std::size_t size ) noexcept {
			if( !buffer || size == 0 )
				return 0;

			// take the time apart.
			const std::int64_t hundredths = centiseconds % 100;
			const std::int64_t seconds    = centiseconds / 100 % 60;
			const std::int64_t minutes    = centiseconds / 6000 % 60;
			const std::int64_t hours      = centiseconds / 360000;

			// write only the units it reaches: "1:02:03.45", "1:35.13" or "9.42".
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

			// a buffer too small gives an empty text.
			if( written < 0 || static_cast< std::size_t >( written ) >= size ) {
				buffer[ 0 ] = '\0';
				return 0;
			}

			return static_cast< std::size_t >( written );
		}

		// a time that isn't known: "-".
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

		const std::int64_t centiseconds = ticks_to_centiseconds( ticks, interval_per_tick );
		const bool         negative     = centiseconds < 0;

		return format_centiseconds( negative ? -centiseconds : centiseconds, negative ? "-" : "", buffer, size );
	}

	std::size_t format_delta_centiseconds( std::int64_t centiseconds, char* buffer, std::size_t size ) noexcept {
		if( centiseconds == 0 )
			return format_centiseconds( 0, "", buffer, size );

		const bool negative = centiseconds < 0;

		return format_centiseconds( negative ? -centiseconds : centiseconds, negative ? "-" : "+", buffer, size );
	}

	std::size_t format_delta( std::int32_t ticks, char* buffer, std::size_t size, float interval_per_tick ) noexcept {
		if( ticks == no_time )
			return format_missing( buffer, size );

		return format_delta_centiseconds( ticks_to_centiseconds( ticks, interval_per_tick ), buffer, size );
	}

	std::int32_t segment_ticks( const split_t* splits, std::size_t count, std::size_t index ) noexcept {
		if( !splits || index >= count || splits[ index ].m_ticks == no_time )
			return no_time;

		// the first segment starts at 0.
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

	// ---- golds and the sum of best ----------------------------------------------

	std::int32_t best_segment( const char* name, const split_t* golds, std::size_t gold_count,
	                           const live_split_t* splits, std::size_t split_count ) noexcept {
		const split_t* gold = find_split( golds, gold_count, name );
		std::int32_t   best = gold ? gold->m_ticks : no_time;

		// did the attempt beat it?
		for( std::size_t index = 0; splits && index < split_count; ++index ) {
			const live_split_t& live = splits[ index ];

			if( live.m_new_gold && std::strcmp( live.m_split.m_name, name ) == 0 && is_gold( live.m_segment, best ) )
				best = live.m_segment;
		}

		return best;
	}

	std::int32_t add_segment( std::int32_t sum, std::int32_t segment ) noexcept {
		if( sum == no_time || segment == no_time || segment < 0 )
			return no_time;

		// a sum too long to hold is no time either.
		const std::int64_t total = static_cast< std::int64_t >( sum ) + segment;
		return total > std::numeric_limits< std::int32_t >::max( ) ? no_time : static_cast< std::int32_t >( total );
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

		// the first of one has to be the first of the other.
		const auto position = static_cast< std::size_t >( at - route );
		if( position == 0 || index == 0 )
			return position == 0 && index == 0;

		// the split before it has to be the same one.
		return std::strncmp( route[ position - 1 ].m_name, run[ index - 1 ].m_name, max_store_split_name ) == 0;
	}

	std::size_t fold_golds( const split_t* run, std::size_t run_count, split_t* golds, std::size_t gold_count,
	                        std::size_t capacity, const split_t* route, std::size_t route_count ) noexcept {
		for( std::size_t index = 0; run && index < run_count; ++index ) {
			const std::int32_t segment = segment_ticks( run, run_count, index );
			const char*        name    = run[ index ].m_name;
			if( segment == no_time || segment < 0 || !name[ 0 ] )
				continue;

			// a segment over two of the route's is no gold.
			if( !route_segment( route, route_count, run, index ) )
				continue;

			// the split's gold, or the place for a new one.
			std::size_t at = 0;
			while( at < gold_count && std::strcmp( golds[ at ].m_name, name ) != 0 )
				++at;

			if( at == capacity )
				continue;

			// a split without a gold gets a row, still without a time.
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
		if( !splits || count == 0 || ticks == no_time )
			return no_time;

		const split_t& last = splits[ count - 1 ];
		if( last.m_ticks == no_time || last.m_ticks > ticks )
			return no_time;

		// does the run's last split end the route too?
		if( route && route_count > 0 &&
		    std::strncmp( route[ route_count - 1 ].m_name, last.m_name, max_store_split_name ) != 0 )
			return no_time;

		return ticks - last.m_ticks;
	}

	std::int32_t finished_sum_of_best( const split_t* golds, std::size_t gold_count, const live_split_t* splits,
	                                   std::size_t split_count ) noexcept {
		std::int32_t sum = splits && split_count > 0 ? 0 : no_time;

		for( std::size_t index = 0; index < split_count && sum != no_time; ++index )
			sum = add_segment( sum,
			                   best_segment( splits[ index ].m_split.m_name, golds, gold_count, splits, split_count ) );

		return sum;
	}
}
