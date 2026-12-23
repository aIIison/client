#include "demo_robot_track.h"

#include <algorithm>
#include <iterator>
#include <limits>
#include <utility>

// a robot's finished track: what it stood on and rode at a tick, and the tracks of two demos of a run made one.
namespace p2sr::demos {
	namespace {
		constexpr std::int32_t earliest_tick{ std::numeric_limits< std::int32_t >::min( ) };
		constexpr std::int32_t latest_tick{ std::numeric_limits< std::int32_t >::max( ) };
	}

	// -- a track at a tick --

	namespace {
		std::int32_t entity_at( const std::vector< track_ground_t >& changes, std::int32_t tick ) noexcept {
			const auto after = std::upper_bound(
			    changes.begin( ), changes.end( ), tick,
			    []( std::int32_t wanted, const track_ground_t& one ) { return wanted < one.m_tick; } );

			return after == changes.begin( ) ? -1 : std::prev( after )->m_entity;
		}
	}

	std::int32_t ground_at( const robot_track_t& track, std::int32_t tick ) noexcept {
		return entity_at( track.m_grounds, tick );
	}

	bool hangs_on( const robot_track_t& track, std::int32_t entity, std::int32_t other ) noexcept {
		const std::vector< track_parent_t >& parents = track.m_parents;

		// each entity has one parent in the list at most, and no parent is its own child.
		for( std::size_t depth = 0; entity != other && depth <= parents.size( ); ++depth ) {
			const auto found =
			    std::find_if( parents.begin( ), parents.end( ),
			                  [ entity ]( const track_parent_t& one ) { return one.m_entity == entity; } );

			if( found == parents.end( ) )
				return false;

			entity = found->m_parent;
		}

		return entity == other;
	}

	std::int32_t funnel_at( const robot_track_t& track, std::int32_t tick ) noexcept {
		return entity_at( track.m_funnels, tick );
	}

	// -- two demos of the same run --

	namespace {
		// what a track stood on from a tick until another, after what out has.
		void add_grounds( const robot_track_t& of, std::int32_t from, std::int32_t until,
		                  std::vector< track_ground_t >& out ) {
			// what it stood on already at the start.
			const std::int32_t ground = entity_at( of.m_grounds, from );

			if( from > of.m_grounds.front( ).m_tick )
				out.push_back( { from, ground } );

			// then each change until the end.
			for( const track_ground_t& one : of.m_grounds ) {
				if( one.m_tick < from || one.m_tick >= until )
					continue;

				if( out.empty( ) || one.m_tick > out.back( ).m_tick )
					out.push_back( one );
			}
		}

		// what a list has after a tick goes to another.
		template < typename value_t >
		void add_after( std::int32_t end, const std::vector< value_t >& from, std::vector< value_t >& to ) {
			std::copy_if( from.begin( ), from.end( ), std::back_inserter( to ),
			              [ end ]( const value_t& one ) { return one.m_tick > end; } );
		}

		void add_ticks_after( std::int32_t end, const std::vector< std::int32_t >& from,
		                      std::vector< std::int32_t >& to ) {
			std::copy_if( from.begin( ), from.end( ), std::back_inserter( to ),
			              [ end ]( std::int32_t tick ) { return tick > end; } );
		}
	}

	void take_grounds( robot_track_t& track, const robot_track_t& host ) {
		if( host.m_grounds.empty( ) || host.m_moments.empty( ) )
			return;

		// the host didn't see it in its gaps, and after its last tick.
		std::vector< track_gap_t > unseen = host.m_gaps;

		if( unseen.empty( ) || unseen.back( ).m_to >= 0 )
			unseen.push_back( { host.m_moments.back( ).m_tick, -1 } );

		// the host's grounds up to each gap, and the track's own in it.
		std::vector< track_ground_t > out;
		std::int32_t                  from = earliest_tick;

		for( const track_gap_t& gap : unseen ) {
			const std::int32_t unseen_from  = gap.m_from + 1;
			const std::int32_t unseen_until = gap.m_to < 0 ? latest_tick : gap.m_to;

			add_grounds( host, from, unseen_from, out );

			if( !track.m_grounds.empty( ) )
				add_grounds( track, unseen_from, unseen_until, out );

			from = gap.m_to;
		}

		track.m_grounds = std::move( out );
		track.m_parents.insert( track.m_parents.end( ), host.m_parents.begin( ), host.m_parents.end( ) );
	}

	void continue_track( robot_track_t& track, const robot_track_t& seen ) {
		const std::int32_t end = track.m_moments.empty( ) ? earliest_tick : track.m_moments.back( ).m_tick;

		add_after( end, seen.m_moments, track.m_moments );
		add_after( end, seen.m_portals, track.m_portals );
		add_after( end, seen.m_presses, track.m_presses );
		add_after( end, seen.m_grounds, track.m_grounds );
		add_after( end, seen.m_funnels, track.m_funnels );
		add_ticks_after( end, seen.m_trips, track.m_trips );
		add_ticks_after( end, seen.m_deaths, track.m_deaths );

		// parents have no tick: all of them.
		track.m_parents.insert( track.m_parents.end( ), seen.m_parents.begin( ), seen.m_parents.end( ) );

		// a gap across the end starts there.
		for( const track_gap_t& gap : seen.m_gaps ) {
			if( gap.m_to < 0 || gap.m_to > end )
				track.m_gaps.push_back( { std::max( gap.m_from, end ), gap.m_to } );
		}
	}
}
