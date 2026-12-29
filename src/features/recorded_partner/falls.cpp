#include "falls.h"

#include "console.h"
#include "given_objects.h"
#include "vector_maths.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <limits>
#include <map>
#include <utility>

// finds what fell in the run with nobody's hand in it, and puts what falls in our game on the same way.
namespace p2sr::recorded_partner {
	namespace {
		using path_points_t = std::vector< demos::demo_moment_t >;

		// an object's way since it last lay still or was made.
		struct loose_t {
			path_points_t        m_path;
			demos::demo_moment_t m_rest{ -1, { }, { }, { }, 0, 0, -1 };  // where it has been since that tick
			bool                 m_lay{ };                               // it lay there before the way
			bool                 m_held{ };
			bool                 m_thrown{ };  // a player's doing, or it came out of a portal
		};

		// the way of a fall: down from from, seen at index.
		partner_fall_t make_fall( std::int32_t entity, const loose_t& loose, std::size_t from, std::size_t index ) {
			const path_points_t& path = loose.m_path;

			// moved on every tick to its last wobble, ours would never settle.
			std::size_t still = path.size( ) - 1;

			while( still > index && apart( path[ still - 1 ].m_position, path.back( ).m_position ) < fall_still )
				--still;

			// a dropper's doors push it about before it goes.
			const bool lay   = loose.m_lay && apart( path.front( ).m_position, path[ from ].m_position ) <= fall_reach;
			const auto first = path.begin( ) + ( lay ? 0 : static_cast< std::ptrdiff_t >( from ) );
			const auto end   = path.begin( ) + static_cast< std::ptrdiff_t >( still ) + 1;

			partner_fall_t fall{ };
			fall.m_entity = entity;
			fall.m_lay    = lay;
			fall.m_path.assign( first, end );

			// lost from sight on its way, into a portal say: ours goes on as fast.
			if( still + 1 == path.size( ) )
				fall.m_path.back( ).m_velocity = moment_velocity( fall.m_path, fall.m_path.size( ) - 1 );

			return fall;
		}

		// the fall in a way, if there is one, from the last place before it.
		void find_fall( std::int32_t entity, const loose_t& loose, std::vector< partner_fall_t >& falls ) {
			const path_points_t& path = loose.m_path;
			std::size_t          from{ };

			for( std::size_t index = 1; index < path.size( ); ++index ) {
				if( path[ index ].m_position.m_z >= path[ index - 1 ].m_position.m_z ) {
					from = index;
					continue;
				}

				if( path[ from ].m_position.m_z - path[ index ].m_position.m_z >= fall_least ) {
					falls.push_back( make_fall( entity, loose, from, index ) );
					return;
				}
			}
		}

		// its way ends here: the next one starts afresh.
		void close( std::int32_t entity, loose_t& loose, std::vector< partner_fall_t >& falls ) {
			if( !loose.m_thrown )
				find_fall( entity, loose, falls );

			loose.m_path.clear( );
			loose.m_lay = false;
		}

		// a cube or a ball: a turret does more than fall.
		bool falls_by_itself( const char* class_name ) noexcept {
			return carriable( class_name ) && std::strncmp( class_name, "npc_", 4 ) != 0;
		}

		// a cube at a place would be in a player.
		bool in_way( const player_state_t& player, const vector_t& cube ) noexcept {
			constexpr float half_cube{ 20.0f };
			constexpr float reach = half_cube + hull_half;
			const float     over  = cube.m_z - player.m_position.m_z;
			const bool      level = over > -half_cube && over < player_height + half_cube;

			const bool close = std::abs( cube.m_x - player.m_position.m_x ) < reach &&
			                   std::abs( cube.m_y - player.m_position.m_y ) < reach;

			return player.m_known && level && close;
		}
	}

	// -- in the run --

	void falls_from( const std::vector< demos::object_place_t >& own,
	                 const std::vector< demos::object_place_t >& others, std::vector< partner_fall_t >& falls ) {
		falls.clear( );

		// both demos' places, by tick.
		std::vector< demos::object_place_t > all;
		all.reserve( own.size( ) + others.size( ) );
		std::merge( own.begin( ), own.end( ), others.begin( ), others.end( ), std::back_inserter( all ),
		            []( const demos::object_place_t& left, const demos::object_place_t& right ) {
			            return left.m_place.m_tick < right.m_place.m_tick;
		            } );

		std::map< std::int32_t, loose_t > objects;

		for( const demos::object_place_t& one : all ) {
			loose_t& loose = objects[ one.m_entity ];

			// taken, let go of or gone: that ends its way.
			if( one.m_event != demos::object_event_t::moved ) {
				close( one.m_entity, loose, falls );
				loose.m_rest.m_tick = -1;
				loose.m_held        = one.m_event == demos::object_event_t::held;
				loose.m_thrown      = one.m_event == demos::object_event_t::dropped;
				continue;
			}

			// the other demo has the same places.
			if( loose.m_held || ( !loose.m_path.empty( ) && loose.m_path.back( ).m_tick == one.m_place.m_tick ) )
				continue;

			// not one step with the place before: it lay there since, or came out of a portal.
			if( !loose.m_path.empty( ) ) {
				const demos::demo_moment_t& before = loose.m_path.back( );
				const bool                  lay    = one.m_place.m_tick - before.m_tick > demos::catch_gap;

				if( lay || !drawn_step( before, one.m_place ) ) {
					close( one.m_entity, loose, falls );
					loose.m_thrown = !lay;
				}
			}

			// it moved: had it lain still until now?
			if( loose.m_rest.m_tick < 0 || apart( loose.m_rest.m_position, one.m_place.m_position ) >= fall_rest ) {
				const demos::demo_moment_t rest = std::exchange( loose.m_rest, one.m_place );

				if( rest.m_tick >= 0 && one.m_place.m_tick - rest.m_tick >= fall_look_ticks &&
				    apart( rest.m_position, one.m_place.m_position ) < fall_speed_reach ) {
					close( one.m_entity, loose, falls );
					loose.m_lay    = true;
					loose.m_thrown = false;
				}
			}

			loose.m_path.push_back( one.m_place );
		}

		// the ones still on their way at the end.
		for( auto& object : objects )
			close( object.first, object.second, falls );

		std::stable_sort( falls.begin( ), falls.end( ), []( const partner_fall_t& left, const partner_fall_t& right ) {
			return left.m_path.front( ).m_tick < right.m_path.front( ).m_tick;
		} );
	}

	std::int32_t fall_tick( const partner_fall_t& fall, const vector_t& ours, float down ) noexcept {
		for( std::size_t index = 1; index < fall.m_path.size( ); ++index ) {
			const demos::demo_moment_t& from = fall.m_path[ index - 1 ];
			const demos::demo_moment_t& to   = fall.m_path[ index ];

			// is it the step past our height?
			if( from.m_position.m_z < ours.m_z || to.m_position.m_z >= ours.m_z )
				continue;

			// did it go down as fast there, and as near?
			const float speed = ( from.m_position.m_z - to.m_position.m_z ) /
			                    static_cast< float >( to.m_tick - from.m_tick );

			if( std::abs( speed - down ) > fall_speed_reach || across( ours, from.m_position ) > fall_reach )
				return -1;

			return from.m_tick +
			       static_cast< std::int32_t >( std::lround( ( from.m_position.m_z - ours.m_z ) / speed ) );
		}

		return -1;
	}

	// -- in our game --

	void Replay::fall( std::int32_t server_tick, std::int32_t ran ) {
		std::vector< partner_fall_t >& falls = m_demo.m_falls;

		// the test drive's runner leaves them to the partner.
		if( !m_gives_way || falls.empty( ) )
			return;

		if( !m_sources.m_entity || !m_sources.m_move )
			return;

		// what of ours starts to fall, and on which of the run's ways?
		look_for_falling( server_tick );

		for( std::size_t at = 0; at < m_game.m_seen_count; ++at ) {
			server_entity_t found{ };
			float           down{ };

			if( starts_falling( m_game.m_seen_objects[ at ], server_tick, ran, found, down ) )
				take_way( m_game.m_seen_objects[ at ], found, down, server_tick, ran );
		}

		// the ones on their way go on.
		const std::int32_t now = run_tick( server_tick );

		for( partner_fall_t& one : falls ) {
			if( one.m_ours < 0 )
				continue;

			path_t path{ };
			one.m_at += ran;
			one.m_easing = std::max( one.m_easing - ran, 0 );

			// one the partner takes a second time waits for it, on its way.
			if( awaited( one ) )
				one.m_at = std::min( one.m_at, std::max( one.m_path.front( ).m_tick, now ) );

			// the game has it again, or somebody put it elsewhere: a player's throw, a portal, or a catch's flight.
			server_entity_t found{ };
			const bool      ours = m_sources.m_entity( m_sources.m_context, one.m_ours, found );

			if( !ours || !falling( one, path ) ||
			    apart( found.m_position, path.m_position ) > fall_reach * static_cast< float >( ran + 1 ) ||
			    !m_sources.m_move( m_sources.m_context, one.m_ours, &path.m_position, &path.m_angles, &path.m_velocity ) )
				one.m_ours = -1;
		}
	}

	void Replay::look_for_falling( std::int32_t server_tick ) {
		if( m_game.m_seen_looked >= 0 && server_tick - m_game.m_seen_looked < fall_look_ticks )
			return;

		m_game.m_seen_looked = server_tick;

		// the ones known before keep what is known of them.
		const auto before   = m_game.m_seen_objects;
		const auto known    = before.begin( ) + static_cast< std::ptrdiff_t >( m_game.m_seen_count );
		m_game.m_seen_count = 0;

		server_entity_t found{ };

		for( std::int32_t index = 1; index < max_entity_index && m_game.m_seen_count < m_game.m_seen_objects.size( ); ++index ) {
			if( !m_sources.m_entity( m_sources.m_context, index, found ) || !falls_by_itself( found.m_class ) )
				continue;

			const auto    was = std::find_if( before.begin( ), known,
			                                  [ index ]( const seen_object_t& one ) { return one.m_index == index; } );
			seen_object_t seen{ };

			if( was != known )
				seen = *was;
			else {
				seen.m_index    = index;
				seen.m_position = found.m_position;
				seen.m_rest     = found.m_position;
				seen.m_since    = server_tick;
			}

			m_game.m_seen_objects[ m_game.m_seen_count++ ] = seen;
		}
	}

	bool Replay::starts_falling( seen_object_t& seen, std::int32_t server_tick, std::int32_t ran,
	                             server_entity_t& found, float& down ) {
		if( !m_sources.m_entity( m_sources.m_context, seen.m_index, found ) || !falls_by_itself( found.m_class ) )
			return false;

		// how far did it come down since the last time?
		down            = ( seen.m_position.m_z - found.m_position.m_z ) / static_cast< float >( ran );
		seen.m_position = found.m_position;
		seen.m_touched  = seen.m_touched || holds( 0, seen.m_index ) || holds( 1, seen.m_index );

		// one that lay still is nobody's any more.
		const bool lay = server_tick - seen.m_since >= fall_look_ticks;

		if( lay )
			seen.m_touched = false;

		// and did it leave its place?
		if( apart( seen.m_rest, found.m_position ) >= fall_rest ) {
			if( lay )
				seen.m_left = server_tick;

			seen.m_rest  = found.m_position;
			seen.m_since = server_tick;
		}

		if( down < fall_slowest || seen.m_touched )
			return false;

		return std::none_of( m_demo.m_falls.begin( ), m_demo.m_falls.end( ),
		                     [ & ]( const partner_fall_t& one ) { return one.m_ours == seen.m_index; } );
	}

	namespace {
		// the run's fall one of ours is on, falling at down units a tick from a place, and the tick of it there;
		// null for none. a dropper can let several fall: the run's nearest in time to now.
		partner_fall_t* way_from( std::vector< partner_fall_t >& falls, const vector_t& place, float down,
		                          std::int32_t now, std::int32_t& from ) noexcept {
			partner_fall_t* way = nullptr;
			std::int32_t    below{ ( std::numeric_limits< std::int32_t >::max )( ) };

			for( partner_fall_t& one : falls ) {
				if( one.m_ours >= 0 )
					continue;

				const demos::demo_moment_t& first = one.m_path.front( );
				const std::int32_t          tick  = fall_tick( one, place, down );

				if( tick >= 0 ) {
					if( !way || std::abs( tick - now ) < std::abs( from - now ) ) {
						way  = &one;
						from = tick;
					}

					continue;
				}

				// ours isn't on it, but could still come onto it further down.
				const bool ends_lower = one.m_path.back( ).m_position.m_z < place.m_z;

				if( one.m_lay || !ends_lower )
					continue;

				if( across( place, first.m_position ) <= fall_reach )
					below = std::min( below, std::abs( first.m_tick - now ) );
			}

			// one nearer in time was first seen further down, or fell slower at first: ours is on it further down.
			if( way && std::abs( from - now ) > fall_look_ticks && below < std::abs( from - now ) )
				return nullptr;

			return way;
		}
	}

	void Replay::take_way( const seen_object_t& seen, const server_entity_t& found, float down,
	                       std::int32_t server_tick, std::int32_t ran ) {
		const std::int32_t    now = run_tick( server_tick );
		std::int32_t          from{ };
		partner_fall_t* const way = way_from( m_demo.m_falls, found.m_position, down, now, from );

		// before the run's start it is the map's own clock, the same as in the run.
		if( !way || ( server_tick < m_start_tick && std::abs( from - now ) > fall_look_ticks ) )
			return;

		// one that lay is as far along as the time since it left its place says, when its height agrees.
		const std::int32_t since_left = way->m_path.front( ).m_tick + server_tick - seen.m_left;

		if( way->m_lay && seen.m_left >= 0 && std::abs( since_left - from ) <= fall_spread )
			from = since_left;

		if( std::abs( now - from ) <= fall_look_ticks )
			from = now;

		// can it go there?
		path_t path{ };
		way->m_ours   = seen.m_index;
		way->m_at     = from;
		way->m_easing = 0;

		if( !falling( *way, path ) ) {
			way->m_ours = -1;
			return;
		}

		// moved below, on to the tick the game is at.
		way->m_at     = from - ran;
		way->m_off    = { found.m_position.m_x - path.m_position.m_x, found.m_position.m_y - path.m_position.m_y,
		                  found.m_position.m_z - path.m_position.m_z };
		way->m_easing = fall_look_ticks;
		know_next( *way );
		drop_given( m_demo, way->m_entity, way->m_ours, m_recovery.m_next );

		console_detail( "[p2sr] %s: ours of %s (%d) falls at run tick %d as the run's %d did at %d: it goes the "
		                "same way, to %d\n",
		                m_name, found.m_class, way->m_ours, now, way->m_entity, from, way->m_path.back( ).m_tick );
	}

	bool Replay::falling( const partner_fall_t& fall, path_t& path ) const {
		server_entity_t found{ };

		if( fall.m_at > fall.m_path.back( ).m_tick ||
		    !path_at( fall.m_path, std::max( fall.m_at, fall.m_path.front( ).m_tick ), path ) )
			return false;

		// what it is still off that place eases away.
		const float part = static_cast< float >( fall.m_easing ) / static_cast< float >( fall_look_ticks );
		path.m_position  = { path.m_position.m_x + fall.m_off.m_x * part, path.m_position.m_y + fall.m_off.m_y * part,
		                     path.m_position.m_z + fall.m_off.m_z * part };

		if( !m_sources.m_entity( m_sources.m_context, fall.m_ours, found ) || !falls_by_itself( found.m_class ) )
			return false;

		// in somebody's hands, the game has it.
		if( holds( 0, fall.m_ours ) || holds( 1, fall.m_ours ) )
			return false;

		return !in_way( m_watched, path.m_position );
	}
}
