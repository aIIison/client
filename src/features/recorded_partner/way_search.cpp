#include "way_search.h"

#include "player_size.h"
#include "run_path.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

// a way on foot, piece by piece, in our game as it is (docs/recorded_partner.md, "On foot").
namespace p2sr::recorded_partner {
	// -- one piece --

	namespace {
		// both robots, what each holds, and the most that may dissolve on one piece.
		constexpr std::size_t most_passed{ 12 };

		// what a box meets but the robots and what they hold, which are never in a way, nor is what dissolves: that is
		// known only once it is met. false without an answer.
		bool sweep_past( const body_world_t& world, const vector_t& from, const vector_t& to, const vector_t& mins,
		                 const vector_t& maxs, sweep_t& hit ) noexcept {
			constexpr std::size_t known{ 4 };
			std::int32_t          past[ most_passed ]{ 3 - world.m_runner_entity, world.m_runner_entity, world.m_held_entity,
			                                           world.m_runner_held };

			for( std::size_t count = known; count < most_passed; ++count ) {
				if( !world.m_sweep_past || !world.m_sweep_past( world.m_context, from, to, mins, maxs, past, count, hit ) )
					return false;

				const bool met = ( hit.m_hit || hit.m_start_solid ) && hit.m_entity > 0;

				if( !met || !world.m_dissolves || !world.m_dissolves( world.m_context, hit.m_entity ) )
					return true;

				past[ count ] = hit.m_entity;
			}

			return false;
		}

		// nothing is in a player's way from one place to another, from a step over its feet to a height.
		bool box_free( const body_world_t& world, const vector_t& from, const vector_t& to, float top ) noexcept {
			const vector_t mins{ -hull_half, -hull_half, floor_over };
			const vector_t maxs{ hull_half, hull_half, top };
			sweep_t        hit{ };

			return sweep_past( world, from, to, mins, maxs, hit ) && !hit.m_hit && !hit.m_start_solid;
		}

		// a player's box on its way from one place to another meets one of the map's.
		bool crosses( const vector_t& from, const vector_t& to, const way_box_t& box ) noexcept {
			const float start[ 3 ]{ from.m_x, from.m_y, from.m_z };
			const float end[ 3 ]{ to.m_x, to.m_y, to.m_z };
			const float low[ 3 ]{ box.m_mins.m_x - hull_half, box.m_mins.m_y - hull_half,
			                      box.m_mins.m_z - player_height };
			const float high[ 3 ]{ box.m_maxs.m_x + hull_half, box.m_maxs.m_y + hull_half, box.m_maxs.m_z };
			float       in  = 0.0f;
			float       out = 1.0f;

			for( std::size_t axis = 0; axis < 3; ++axis ) {
				const float move = end[ axis ] - start[ axis ];

				if( std::fabs( move ) < 1e-4f ) {
					if( start[ axis ] < low[ axis ] || start[ axis ] > high[ axis ] )
						return false;

					continue;
				}

				const float one = ( low[ axis ] - start[ axis ] ) / move;
				const float two = ( high[ axis ] - start[ axis ] ) / move;
				in              = std::max( in, std::min( one, two ) );
				out             = std::min( out, std::max( one, two ) );
			}

			return in <= out;
		}

		// a linked portal is that near a player's feet or middle, where a sweep means nothing.
		bool portal_at( const body_world_t& world, const vector_t& at ) noexcept {
			return world.m_portal_near( world.m_context, at, portal_zone ) ||
			       world.m_portal_near( world.m_context, raised( at, middle_height ), portal_zone );
		}

		// the floor along a piece: its height at the start and at the end of each part.
		struct piece_floor_t {
			float m_heights[ static_cast< std::size_t >( piece_most / floor_every ) + 1 ];
			int   m_parts;
			bool  m_even;  // the straight line between its ends
		};

		vector_t part_end( const vector_t& from, const vector_t& to, const piece_floor_t& floor, int part ) noexcept {
			return between( from, to, static_cast< float >( part ) / static_cast< float >( floor.m_parts ) );
		}

		// the world's floor all along a piece, nowhere more than a step over another part of it, and no portal.
		bool find_floor( const body_world_t& world, const vector_t& from, const vector_t& to,
		                 piece_floor_t& floor ) noexcept {
			floor.m_parts        = std::max( static_cast< int >( std::ceil( across( from, to ) / floor_every ) ), 1 );
			floor.m_heights[ 0 ] = from.m_z;
			floor.m_even         = true;
			float low            = std::min( from.m_z, to.m_z );
			float high           = std::max( from.m_z, to.m_z );

			for( int part = 1; part <= floor.m_parts; ++part ) {
				const vector_t at     = part_end( from, to, floor, part );
				float&         height = floor.m_heights[ part ];

				if( !world_floor( world, at, piece_rise, height ) || portal_at( world, at ) )
					return false;

				floor.m_even = floor.m_even && std::fabs( height - at.m_z ) <= even_most;
				low          = std::min( low, height );
				high         = std::max( high, height );
			}

			return high - low <= piece_rise && !portal_at( world, from );
		}

		// a player as tall as that gets along it on its floor: past a step it is over the higher side with its head, and
		// over the lower one with its feet.
		bool fits( const body_world_t& world, const vector_t& from, const vector_t& to, const piece_floor_t& floor,
		           float tall ) noexcept {
			if( floor.m_even )
				return box_free( world, from, to, tall );

			for( int part = 1; part <= floor.m_parts; ++part ) {
				const float before = floor.m_heights[ part - 1 ];
				const float after  = floor.m_heights[ part ];
				vector_t    start  = part_end( from, to, floor, part - 1 );
				vector_t    end    = part_end( from, to, floor, part );
				start.m_z          = std::min( before, after );
				end.m_z            = start.m_z;

				if( !box_free( world, start, end, tall + std::fabs( after - before ) ) )
					return false;
			}

			return true;
		}
	}

	bool world_floor( const body_world_t& world, const vector_t& at, float depth, float& height ) noexcept {
		const vector_t from = raised( at, piece_rise );
		const vector_t to   = raised( at, -depth );
		const vector_t mins{ -hull_half, -hull_half, 0.0f };
		const vector_t maxs{ hull_half, hull_half, 1.0f };
		sweep_t        hit{ };

		if( !sweep_past( world, from, to, mins, maxs, hit ) )
			return false;

		if( !hit.m_hit || hit.m_start_solid || hit.m_entity != 0 )
			return false;

		height = from.m_z + ( to.m_z - from.m_z ) * hit.m_fraction;

		return true;
	}

	piece_t way_piece( const way_ground_t& ground, const body_world_t& world, const vector_t& from,
	                   const vector_t& to ) noexcept {
		const bool too_far = std::fabs( to.m_z - from.m_z ) > piece_rise || apart( from, to ) > piece_most;

		if( too_far )
			return piece_t::blocked;

		for( const way_box_t& box : ground.m_boxes ) {
			if( crosses( from, to, box ) )
				return piece_t::blocked;
		}

		piece_floor_t floor{ };

		if( !find_floor( world, from, to, floor ) )
			return piece_t::blocked;

		if( fits( world, from, to, floor, player_height ) )
			return piece_t::free;

		return fits( world, from, to, floor, ducked_height ) ? piece_t::ducked : piece_t::blocked;
	}

	// -- the search --

	namespace {
		// each corner ends a step short of the others, so it costs one more.
		constexpr float longest_walk{ static_cast< float >( walk_most ) * walk_step };

		// the shortest first.
		bool longer( const way_try_t& one, const way_try_t& other ) noexcept {
			return one.m_length > other.m_length;
		}

		std::int32_t start_of( const way_ground_t& ground ) noexcept {
			return static_cast< std::int32_t >( ground.m_places.size( ) );
		}

		std::int32_t goal_of( const way_ground_t& ground ) noexcept {
			return start_of( ground ) + 1;
		}

		way_node_t& node_of( way_search_t& search, std::int32_t index ) noexcept {
			return search.m_nodes[ static_cast< std::size_t >( index ) ];
		}

		// a piece to try, unless the way over it is too long; one there is no room for is left out.
		void add_try( const way_ground_t& ground, std::int32_t from, std::int32_t to, const vector_t& at,
		              way_search_t& search ) noexcept {
			const way_node_t& start  = node_of( search, from );
			const vector_t&   goal   = node_of( search, goal_of( ground ) ).m_at;
			const float       length = start.m_walked + across( start.m_at, at ) + walk_step + across( at, goal );

			if( length > longest_walk || search.m_tries.size( ) == search.m_tries.capacity( ) )
				return;

			search.m_tries.push_back( { length, from, to } );
			std::push_heap( search.m_tries.begin( ), search.m_tries.end( ), &longer );
		}

		// the pieces that lead on from a place it got to.
		void add_tries( const way_ground_t& ground, std::int32_t from, way_search_t& search ) noexcept {
			const vector_t     at   = node_of( search, from ).m_at;
			const std::int32_t goal = goal_of( ground );

			for( std::size_t index = 0; index < ground.m_places.size( ); ++index ) {
				const way_place_t& place = ground.m_places[ index ];
				const bool         used  = place.m_tick <= search.m_until;

				if( used && !search.m_nodes[ index ].m_reached && in_reach( at, place ) )
					add_try( ground, from, static_cast< std::int32_t >( index ), place.m_at, search );
			}

			if( apart( at, node_of( search, goal ).m_at ) <= piece_most )
				add_try( ground, from, goal, node_of( search, goal ).m_at, search );
		}

		// the place put down on our game's floor, once a search.
		bool on_our_floor( const way_ground_t& ground, const body_world_t& world, std::int32_t index,
		                   way_search_t& search ) noexcept {
			way_node_t& node = node_of( search, index );

			if( node.m_looked )
				return node.m_floor;

			const way_place_t& place = ground.m_places[ static_cast< std::size_t >( index ) ];
			node.m_looked            = true;
			node.m_at                = place.m_at;
			node.m_floor             = world_floor( world, place.m_at, place.m_at.m_z - place.m_floor + floor_error,
			                                        node.m_at.m_z );

			return node.m_floor;
		}

		// the corners from the start to the goal.
		void trace_back( const way_ground_t& ground, way_search_t& search ) noexcept {
			search.m_corners.clear( );

			for( std::int32_t index = goal_of( ground ); index >= 0; index = node_of( search, index ).m_from )
				search.m_corners.push_back( { node_of( search, index ).m_at, node_of( search, index ).m_ducked } );

			std::reverse( search.m_corners.begin( ), search.m_corners.end( ) );
		}

		// the piece is free: it got to its end.
		bool try_piece( const way_ground_t& ground, const body_world_t& world, const way_try_t& next,
		                way_search_t& search ) noexcept {
			const way_node_t from = node_of( search, next.m_from );

			if( !on_our_floor( ground, world, next.m_to, search ) )
				return false;

			way_node_t&   to     = node_of( search, next.m_to );
			const float   walked = from.m_walked + apart( from.m_at, to.m_at ) + walk_step;
			const piece_t piece  = walked <= longest_walk ? way_piece( ground, world, from.m_at, to.m_at )
			                                              : piece_t::blocked;

			if( piece == piece_t::blocked )
				return false;

			to.m_reached = true;
			to.m_from    = next.m_from;
			to.m_walked  = walked;
			to.m_ducked  = piece == piece_t::ducked;

			return true;
		}
	}

	void reserve_search( const way_ground_t& ground, way_search_t& search ) {
		if( ground.m_places.empty( ) )
			return;

		// each place is tried from each other in reach at most, and from the start; the goal from all of them.
		const std::size_t nodes = ground.m_places.size( ) + 2;
		search.m_nodes.resize( nodes );
		search.m_corners.reserve( nodes );
		search.m_tries.reserve( ground.m_pairs + 2 * nodes );
	}

	bool begin_search( const way_ground_t& ground, const vector_t& from, const vector_t& to, std::int32_t until,
	                   way_search_t& search ) noexcept {
		// where it is is a way too: the one back from there.
		search.m_tries.clear( );
		search.m_corners.clear( );
		search.m_until  = until;
		search.m_ticks  = 0;
		search.m_pieces = 0;
		search.m_spent  = 0.0;
		search.m_worst  = 0.0;

		if( ground.m_places.empty( ) || search.m_nodes.size( ) != ground.m_places.size( ) + 2 )
			return false;

		way_node_t unseen{ };
		unseen.m_from = -1;
		std::fill( search.m_nodes.begin( ), search.m_nodes.end( ), unseen );

		way_node_t& start = node_of( search, start_of( ground ) );
		start.m_at        = from;
		start.m_reached   = true;

		way_node_t& goal = node_of( search, goal_of( ground ) );
		goal.m_at        = to;
		goal.m_looked    = true;
		goal.m_floor     = true;

		add_tries( ground, start_of( ground ), search );

		return !search.m_tries.empty( );
	}

	search_t search_on( const way_ground_t& ground, const body_world_t& world, way_search_t& search ) noexcept {
		float height{ };

		// it stands on the world's floor itself?
		if( search.m_ticks == 0 &&
		    !world_floor( world, node_of( search, start_of( ground ) ).m_at, piece_rise, height ) )
			return search_t::none;

		++search.m_ticks;

		for( std::int32_t tried = 0; tried < pieces_a_tick; ) {
			if( search.m_tries.empty( ) )
				return search_t::none;

			std::pop_heap( search.m_tries.begin( ), search.m_tries.end( ), &longer );
			const way_try_t next = search.m_tries.back( );
			search.m_tries.pop_back( );

			// got to by a shorter way already.
			if( node_of( search, next.m_to ).m_reached )
				continue;

			++tried;
			++search.m_pieces;

			if( !try_piece( ground, world, next, search ) )
				continue;

			if( next.m_to == goal_of( ground ) ) {
				trace_back( ground, search );
				return search_t::found;
			}

			add_tries( ground, next.m_to, search );
		}

		return search.m_ticks >= search_most ? search_t::none : search_t::looks;
	}

	std::int32_t walk_ticks( const way_search_t& search ) noexcept {
		float walked = 0.0f;

		for( std::size_t index = 1; index < search.m_corners.size( ); ++index )
			walked += apart( search.m_corners[ index - 1 ].m_at, search.m_corners[ index ].m_at ) + walk_step;

		return static_cast< std::int32_t >( std::ceil( walked / walk_step ) );
	}
}
