#include "runner_way.h"

#include "replay.h"
#include "vector_maths.h"

#include <algorithm>
#include <limits>

// where the run's runner was, and whether ours is as far.
namespace p2sr::recorded_partner {
	namespace {
		// the runner's moments are a tick later than the partner's own of the same
		// packet (in all 96 record demos): with the partner on a tick of its track, the
		// run's runner was where theirs has them on the next.
		constexpr std::int32_t runner_lag{ 1 };

		// for how long, and within how far, a robot is still.
		constexpr std::int32_t still_ticks{ 10 };
		constexpr float        still_reach{ 0.5f };
	}

	// -- where the run's was --

	bool runner_place( const std::vector< demos::track_moment_t >& moments, std::int32_t tick,
	                   vector_t& place ) noexcept {
		tick += runner_lag;

		// the packet before.
		const demos::track_moment_t* from = moment_at( moments, tick );

		if( !from )
			return false;

		place = from->m_position;

		// is there one after it, not past a gap?
		const demos::track_moment_t* to = from + 1;

		if( to == moments.data( ) + moments.size( ) || to->m_tick - from->m_tick > max_moment_gap )
			return true;

		const float part = static_cast< float >( tick - from->m_tick ) /
		                   static_cast< float >( to->m_tick - from->m_tick );

		if( !tripped( *from, *to ) ) {
			place = between( from->m_position, to->m_position, part );
			return true;
		}

		// a trip whose portals aren't known.
		if( !to->m_trip )
			return true;

		// into the one portal and on from the other.
		const float before = apart( from->m_position, to->m_entry );
		const float after  = apart( to->m_exit, to->m_position );
		const float way    = part * ( before + after );

		if( way < before )
			place = between( from->m_position, to->m_entry, way / before );
		else if( after > 0.0f )
			place = between( to->m_exit, to->m_position, ( way - before ) / after );

		return true;
	}

	std::int32_t known_at( const std::vector< demos::track_moment_t >& moments, std::int32_t tick ) noexcept {
		const demos::track_moment_t* one = moment_at( moments, tick + runner_lag );
		return one ? one->m_tick - runner_lag : tick;
	}

	float away_at( const std::vector< demos::track_moment_t >& moments, std::int32_t tick,
	               const vector_t& place ) noexcept {
		vector_t there{ };

		if( !runner_place( moments, tick, there ) )
			return ( std::numeric_limits< float >::max )( );

		return apart( there, place );
	}

	bool was_near( const std::vector< demos::track_moment_t >& moments, std::int32_t from, std::int32_t to,
	               const vector_t& place, float reach ) noexcept {
		const demos::track_moment_t* one = moment_at( moments, from );

		if( !one )
			return false;

		const demos::track_moment_t* end = moments.data( ) + moments.size( );

		for( ; one != end && one->m_tick <= to; ++one ) {
			if( apart( one->m_position, place ) <= reach )
				return true;
		}

		return false;
	}

	bool was_still( const std::vector< demos::track_moment_t >& moments, std::int32_t tick ) noexcept {
		const demos::track_moment_t* const first = moment_at( moments, tick - still_ticks );
		const demos::track_moment_t* const end   = moments.data( ) + moments.size( );

		if( !first )
			return false;

		// up to the next packet of theirs: how far they were between two nobody knows.
		const demos::track_moment_t* const next =
		    std::find_if( first, end, [ & ]( const demos::track_moment_t& one ) { return one.m_tick >= tick; } );

		return next != end && std::all_of( first, next, [ & ]( const demos::track_moment_t& one ) {
			return apart( one.m_position, next->m_position ) <= still_reach;
		} );
	}

	// -- how far along ours is --

	std::int32_t along( const std::vector< demos::track_moment_t >& moments, std::int32_t first, std::int32_t last,
	                    const vector_t& place ) noexcept {
		std::int32_t found{ none };
		float        nearest{ ready_reach };

		for( std::int32_t tick = first; tick <= last; ++tick ) {
			const float away = away_at( moments, tick, place );

			if( away <= nearest ) {
				nearest = away;
				found   = tick;
			}
			else if( away > ready_reach && found >= 0 ) {
				// the first stretch near it is over.
				break;
			}
		}

		return found;
	}

	namespace {
		// how near they came to a place, from the tick first up to end.
		float nearest( const std::vector< demos::track_moment_t >& moments, std::int32_t first, std::int32_t end,
		               const vector_t& place ) noexcept {
			float away = ( std::numeric_limits< float >::max )( );

			for( std::int32_t tick = first; tick < end; ++tick )
				away = std::min( away, away_at( moments, tick, place ) );

			return away;
		}

		// the run's runner stood on a tick.
		bool stood_at( const std::vector< demos::track_moment_t >& moments, std::int32_t tick ) noexcept {
			vector_t before{ };

			if( !runner_place( moments, tick - 1, before ) )
				return true;

			return away_at( moments, tick, before ) * ticks_per_second < standing_speed;
		}
	}

	bool got_to( const std::vector< demos::track_moment_t >& moments, std::int32_t from, std::int32_t last,
	             const vector_t& place, float spare ) noexcept {
		const std::int32_t second = static_cast< std::int32_t >( ticks_per_second );

		return nearest( moments, from, last + 1, place ) <= nearest( moments, from - second, from, place ) + spare;
	}

	bool in_time( const std::vector< demos::track_moment_t >& moments, std::int32_t tick, std::int32_t last,
	              std::int32_t slack, const player_state_t& runner ) noexcept {
		const vector_t& place = runner.m_position;

		if( !runner.m_known )
			return false;

		// how long before that tick was the run's near where ours is?
		slack = std::max( slack, 1 );
		std::int32_t first{ tick };

		while( tick - first < slack && first > 0 && away_at( moments, first, place ) <= ready_reach )
			--first;

		// how far along are they, then?
		const std::int32_t at = along( moments, first, last, place );

		if( at < 0 || tick - at >= slack )
			return false;

		// where the run's waited, one who waits a little short of it is in place.
		if( !got_to( moments, first, last, place, stood_at( moments, at ) ? loiter_reach : 0.0f ) )
			return false;

		if( at >= tick || !runner.m_grounded )
			return true;

		// one who stands behind there, where the run's was moving, isn't on their way.
		return apart( runner.m_velocity, { } ) >= standing_speed || stood_at( moments, tick );
	}
}
