#include "falls.h"
#include "console.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <map>

namespace p2sr::recorded_partner {
	namespace {
		using path_points_t = std::vector< demos::demo_moment_t >;

		// an object's way since it last lay still or was made.
		struct loose_t {
			path_points_t m_path;
			bool          m_held{ };
			bool          m_thrown{ };  // a player's doing, or it came out of a portal
		};

		// the fall in a way, from the last place before it.
		void close( std::int32_t entity, loose_t& loose, std::vector< partner_fall_t >& falls ) {
			const path_points_t& path = loose.m_path;
			std::size_t          from{ };
			for( std::size_t index = 1; !loose.m_thrown && index < path.size( ); ++index ) {
				if( path[ index ].m_position.m_z >= path[ index - 1 ].m_position.m_z )
					from = index;
				else if( path[ from ].m_position.m_z - path[ index ].m_position.m_z >= fall_least ) {
					falls.push_back( { entity, { path.begin( ) + static_cast< std::ptrdiff_t >( from ), path.end( ) } } );
					break;
				}
			}
			loose.m_path.clear( );
		}

		// a cube at a place would be in a player.
		bool in_way( const player_state_t& player, const vector_t& cube ) noexcept {
			constexpr float half_cube{ 20.0f }, half_player{ 16.0f };
			const float     over = cube.m_z - player.m_position.m_z;
			return player.m_known && std::abs( cube.m_x - player.m_position.m_x ) < half_cube + half_player && std::abs( cube.m_y - player.m_position.m_y ) < half_cube + half_player &&
			       over > -half_cube && over < player_height + half_cube;
		}
	}

	void falls_from( const std::vector< demos::object_place_t >& own, const std::vector< demos::object_place_t >& others, std::vector< partner_fall_t >& falls ) {
		falls.clear( );
		std::vector< demos::object_place_t > all;
		all.reserve( own.size( ) + others.size( ) );
		std::merge( own.begin( ), own.end( ), others.begin( ), others.end( ), std::back_inserter( all ),
		            []( const demos::object_place_t& left, const demos::object_place_t& right ) { return left.m_place.m_tick < right.m_place.m_tick; } );

		std::map< std::int32_t, loose_t > objects;
		for( const demos::object_place_t& one : all ) {
			loose_t& loose = objects[ one.m_entity ];
			if( one.m_event != demos::object_event_t::moved ) {
				close( one.m_entity, loose, falls );
				loose.m_held   = one.m_event == demos::object_event_t::held;
				loose.m_thrown = one.m_event == demos::object_event_t::dropped;
				continue;
			}
			// the other demo has the same places.
			if( loose.m_held || ( !loose.m_path.empty( ) && loose.m_path.back( ).m_tick == one.m_place.m_tick ) )
				continue;
			if( !loose.m_path.empty( ) && !( drawn_step( loose.m_path.back( ), one.m_place ) && one.m_place.m_tick - loose.m_path.back( ).m_tick <= demos::catch_gap ) ) {
				const bool lay = one.m_place.m_tick - loose.m_path.back( ).m_tick > demos::catch_gap;
				close( one.m_entity, loose, falls );
				loose.m_thrown = !lay;
			}
			loose.m_path.push_back( one.m_place );
		}
		for( auto& object : objects )
			close( object.first, object.second, falls );
		std::stable_sort( falls.begin( ), falls.end( ), []( const partner_fall_t& left, const partner_fall_t& right ) { return left.m_path.front( ).m_tick < right.m_path.front( ).m_tick; } );
	}

	std::int32_t fall_tick( const partner_fall_t& fall, const vector_t& ours, float down ) noexcept {
		for( std::size_t index = 1; index < fall.m_path.size( ); ++index ) {
			const demos::demo_moment_t &from = fall.m_path[ index - 1 ], &to = fall.m_path[ index ];
			if( from.m_position.m_z < ours.m_z || to.m_position.m_z >= from.m_position.m_z )
				return -1;
			if( to.m_position.m_z > ours.m_z )
				continue;
			const float speed = ( from.m_position.m_z - to.m_position.m_z ) / static_cast< float >( to.m_tick - from.m_tick );
			if( std::abs( speed - down ) > fall_speed_reach || std::hypot( from.m_position.m_x - ours.m_x, from.m_position.m_y - ours.m_y ) > fall_reach )
				return -1;
			return from.m_tick + static_cast< std::int32_t >( std::lround( ( from.m_position.m_z - ours.m_z ) / speed ) );
		}
		return -1;
	}

	bool Replay::falling( const partner_fall_t& fall, path_t& path ) const {
		server_entity_t found{ };
		return fall.m_at <= fall.m_path.back( ).m_tick && path_at( fall.m_path, fall.m_at, path ) && m_sources.m_entity( m_sources.m_context, fall.m_ours, found ) &&
		       carriable( found.m_class ) && !holds( 0, fall.m_ours ) && !holds( 1, fall.m_ours ) && !in_way( m_watched, path.m_position );
	}

	void Replay::fall( std::int32_t server_tick, std::int32_t ran ) {
		std::vector< partner_fall_t >& falls = m_demo.m_falls;
		// the test drive's runner leaves them to the partner.
		if( !m_gives_way || falls.empty( ) || !m_sources.m_entity || !m_sources.m_move )
			return;

		server_entity_t found{ };
		if( m_seen_looked < 0 || server_tick - m_seen_looked >= fall_look_ticks ) {
			m_seen_looked     = server_tick;
			const auto before = m_seen_objects;
			const auto known  = before.begin( ) + static_cast< std::ptrdiff_t >( m_seen_count );
			m_seen_count      = 0;
			for( std::int32_t index = 1; index < max_entity_index && m_seen_count < m_seen_objects.size( ); ++index ) {
				if( !m_sources.m_entity( m_sources.m_context, index, found ) || !carriable( found.m_class ) )
					continue;
				const auto was                   = std::find_if( before.begin( ), known, [ index ]( const seen_object_t& one ) { return one.m_index == index; } );
				m_seen_objects[ m_seen_count++ ] = { index, was == known ? found.m_position : was->m_position };
			}
		}

		for( std::size_t at = 0; at < m_seen_count; ++at ) {
			seen_object_t& seen = m_seen_objects[ at ];
			if( !m_sources.m_entity( m_sources.m_context, seen.m_index, found ) || !carriable( found.m_class ) )
				continue;
			const float down = ( seen.m_position.m_z - found.m_position.m_z ) / static_cast< float >( ran );
			seen.m_position  = found.m_position;
			if( down < fall_slowest || std::any_of( falls.begin( ), falls.end( ), [ & ]( const partner_fall_t& one ) { return one.m_ours == seen.m_index; } ) )
				continue;
			// a dropper can let several fall: the run's nearest in time.
			const std::int32_t now = run_tick( server_tick );
			partner_fall_t*    way = nullptr;
			std::int32_t       off{ };
			for( partner_fall_t& one : falls ) {
				const std::int32_t tick = one.m_ours >= 0 ? -1 : fall_tick( one, found.m_position, down );
				if( tick < 0 || ( way && std::abs( tick - now ) >= off ) )
					continue;
				one.m_at = tick;
				way      = &one;
				off      = std::abs( tick - now );
			}
			if( !way )
				continue;
			path_t path{ };
			way->m_ours = seen.m_index;
			if( falling( *way, path ) )
				console_detail( "[p2sr] %s: ours of %s (%d) falls as the run's %d did at its tick %d: it goes the same way, to %d\n", m_name, found.m_class, way->m_ours, way->m_entity,
				                way->m_at, way->m_path.back( ).m_tick );
			else
				way->m_ours = -1;
		}

		for( partner_fall_t& one : falls ) {
			if( one.m_ours < 0 )
				continue;
			path_t path{ };
			one.m_at += ran;
			if( !falling( one, path ) || !m_sources.m_move( m_sources.m_context, one.m_ours, &path.m_position, &path.m_angles, &path.m_velocity ) )
				one.m_ours = -1;
		}
	}
}
