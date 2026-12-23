#include "run/route_line.h"

#include "callback.h"
#include "player_size.h"
#include "vector_maths.h"

#include <algorithm>
#include <cmath>
#include <new>

// the route line: the run's way thinned to a few corners, the player's place on it, and the ribbons ahead of them.
namespace p2sr::route_line {
	// ---- the run's way ---------------------------------------------------------

	namespace {
		// slower than this, in units a second, the run stands still: its line doesn't get shorter while it waits.
		constexpr float standing_speed{ 15.0f };

		// how far apart the path's points are at least, in units: about two ticks of walking.
		constexpr float path_spacing{ 4.0f };

		// how often the path's bends are rounded: a step up or a landing becomes a curve about 60 units long.
		constexpr int smooth_rounds{ 25 };

		// how far, in units, a point may lie off the line that leaves it out.
		constexpr float finest_line{ 0.5f };
		constexpr float coarsest_line{ 24.0f };

		// the most of the path's points one piece spans, about 64 units of walking: a fade near the player stays short
		// on a straight way too.
		constexpr std::size_t longest_piece{ 16 };

		// the line starts this many ticks behind the player.
		constexpr float ticks_behind{ 12.0f };

		// the most corners within the line: it has one piece more than corners, and each of its two fades cuts one.
		constexpr std::size_t max_corners{ max_shapes - 3 };

		// a step far longer than the run's way so far makes it: a portal trip.
		bool portal_trip( const ghost::sample_t& before, const ghost::sample_t& from,
		                  const ghost::sample_t& to ) noexcept {
			const auto  ticks    = static_cast< float >( to.m_tick - from.m_tick );
			const float too_long = 40.0f + 24.0f * ticks;
			if( apart( from.m_position, to.m_position ) < too_long )
				return false;

			// where it would be had it gone on as before.
			const auto     ticks_before = static_cast< float >( std::max( from.m_tick - before.m_tick, 1 ) );
			const vector_t expected     = between( before.m_position, from.m_position, 1.0f + ticks / ticks_before );

			return apart( expected, to.m_position ) >= too_long;
		}

		// the path with its points spacing units apart. false when the run is too long for that.
		bool fill_path( const ghost::sample_t* samples, std::size_t count, float spacing, route_t& route ) {
			route.m_path.clear( );
			route.m_portal_exits.clear( );

			std::int32_t ticks{ };
			bool         came_out{ };

			for( std::size_t index = 0; index < count; ++index ) {
				const ghost::sample_t& sample = samples[ index ];

				// what the run did since the sample before.
				if( index > 0 ) {
					const ghost::sample_t& last    = samples[ index - 1 ];
					const std::int32_t     elapsed = sample.m_tick - last.m_tick;
					const float            slow = standing_speed / ticks_per_second * static_cast< float >( elapsed );

					if( apart( last.m_position, sample.m_position ) > slow )
						ticks += elapsed;

					came_out = came_out || portal_trip( samples[ index > 1 ? index - 2 : 0 ], last, sample );
				}

				// far enough from the last point?
				if( !route.m_path.empty( ) ) {
					const timer::path_point_t& last = route.m_path.back( );
					if( !( apart( last.m_position, sample.m_position ) >= spacing ) )
						continue;

					// a slow drift is a way too.
					ticks = std::max( ticks, last.m_ticks + 1 );
				}

				if( route.m_path.size( ) == timer::max_path_points )
					return false;

				if( came_out )
					route.m_portal_exits.push_back( route.m_path.size( ) );

				route.m_path.push_back( { ticks, sample.m_position } );
				came_out = false;
			}

			return true;
		}

		// moves a point halfway to the middle of its two neighbours.
		void ease_point( route_t& route, std::size_t index ) noexcept {
			const vector_t middle = between( route.m_path[ index - 1 ].m_position, route.m_path[ index + 1 ].m_position,
			                                 0.5f );
			vector_t&      place  = route.m_path[ index ].m_position;

			place = between( place, middle, 0.5f );
		}

		// rounds the bends of the path from first up to end; its two ends stay.
		void round_bends( route_t& route, std::size_t first, std::size_t end ) noexcept {
			for( int round = 0; round < smooth_rounds; ++round ) {
				// there and back, so that no bend is drawn one way.
				for( std::size_t index = first + 1; index + 1 < end; ++index )
					ease_point( route, index );

				for( std::size_t index = end - 1; index > first + 1; --index )
					ease_point( route, index - 1 );
			}
		}

		// how far a place is from the line between two others.
		float off_line( const vector_t& at, const vector_t& from, const vector_t& to ) noexcept {
			const vector_t way{ to.m_x - from.m_x, to.m_y - from.m_y, to.m_z - from.m_z };
			const float    length = way.m_x * way.m_x + way.m_y * way.m_y + way.m_z * way.m_z;
			if( length <= 0.0f )
				return apart( at, from );

			// the nearest place on the line.
			const float along = ( at.m_x - from.m_x ) * way.m_x + ( at.m_y - from.m_y ) * way.m_y +
			                    ( at.m_z - from.m_z ) * way.m_z;
			const float share = std::clamp( along / length, 0.0f, 1.0f );

			return apart( at, between( from, to, share ) );
		}

		// whether the points between two of the path lie on the line from one to the other.
		bool straight( const route_t& route, std::size_t from, std::size_t to, float tolerance ) noexcept {
			for( std::size_t index = from + 1; index < to; ++index ) {
				const float off = off_line( route.m_path[ index ].m_position, route.m_path[ from ].m_position,
				                            route.m_path[ to ].m_position );
				if( off > tolerance )
					return false;
			}

			return true;
		}

		void add_corner( route_t& route, std::size_t index, bool after_portal ) {
			const timer::path_point_t& point = route.m_path[ index ];

			corner_t corner{ };
			corner.m_tick         = static_cast< float >( point.m_ticks );
			corner.m_position     = point.m_position;
			corner.m_after_portal = after_portal;

			route.m_corners.push_back( corner );
		}

		// the corners of the path from first up to end, which no portal trip breaks.
		void add_stretch( route_t& route, std::size_t first, std::size_t end, float tolerance ) {
			add_corner( route, first, first > 0 );

			while( first + 1 < end ) {
				// as far as it goes straight on.
				std::size_t last = first + 1;

				while( last + 1 < end && last - first < longest_piece && straight( route, first, last + 1, tolerance ) )
					++last;

				add_corner( route, last, false );
				first = last;
			}
		}

		// where the stretch after a number of portal trips ends: at the next trip, or with the path.
		std::size_t stretch_end( const route_t& route, std::size_t trips ) noexcept {
			return trips < route.m_portal_exits.size( ) ? route.m_portal_exits[ trips ] : route.m_path.size( );
		}

		void smooth_path( route_t& route ) noexcept {
			std::size_t first = 0;

			for( std::size_t trips = 0; trips <= route.m_portal_exits.size( ); ++trips ) {
				const std::size_t end = stretch_end( route, trips );
				round_bends( route, first, end );
				first = end;
			}
		}

		void find_corners( route_t& route, float tolerance ) {
			route.m_corners.clear( );
			std::size_t first = 0;

			for( std::size_t trips = 0; trips <= route.m_portal_exits.size( ); ++trips ) {
				const std::size_t end = stretch_end( route, trips );
				add_stretch( route, first, end, tolerance );
				first = end;
			}
		}

		// whether any part of the way, as long as the line is, has more corners than there are shapes for.
		bool too_many_corners( const route_t& route ) noexcept {
			for( std::size_t index = max_corners; index < route.m_corners.size( ); ++index ) {
				const float length = route.m_corners[ index ].m_tick - route.m_corners[ index - max_corners ].m_tick;
				if( length < ticks_behind + ticks_ahead )
					return true;
			}

			return false;
		}
	}

	void route_t::reserve( ) {
		m_path.reserve( timer::max_path_points );
		m_portal_exits.reserve( timer::max_path_points );
		m_corners.reserve( timer::max_path_points );
	}

	void build_route( const ghost::sample_t* samples, std::size_t count, route_t& route ) {
		// a long run's points lie further apart.
		float spacing = path_spacing;

		while( !fill_path( samples, count, spacing, route ) )
			spacing *= 2.0f;

		if( route.m_path.empty( ) ) {
			route.m_corners.clear( );
			return;
		}

		smooth_path( route );

		// as fine as the shapes allow.
		float tolerance = finest_line;
		find_corners( route, tolerance );

		while( too_many_corners( route ) && tolerance < coarsest_line ) {
			tolerance *= 1.5f;
			find_corners( route, tolerance );
		}
	}

	// ---- following the player ---------------------------------------------------

	bool Follower::follow( const route_t& route, const vector_t& player, float seconds ) noexcept {
		// how long the line takes to catch up with most of a step, and the ticks it no longer glides over.
		constexpr float glide_seconds{ 0.1f };
		constexpr float far_ticks{ 1.5f * ticks_per_second };

		if( route.m_path.empty( ) )
			return false;

		// where on the way is the player? off it, the line stays where they left it.
		const std::size_t match = match_path( route.m_path.data( ), route.m_path.size( ), player, m_match );
		if( match < route.m_path.size( ) )
			m_match = match;

		const auto target = static_cast< float >( route.m_path[ m_match ].m_ticks );

		// somewhere else at once: it fades out here first, then comes back there.
		if( m_away <= 0.0f && std::fabs( target - m_tick ) > far_ticks ) {
			m_away = overlay::fade_seconds;
			return false;
		}

		if( m_away > 0.0f ) {
			m_away -= seconds;
			m_tick = target;

			return m_away <= 0.0f;
		}

		// it glides after them, so a tick's step never shows.
		m_tick += ( target - m_tick ) * ( 1.0f - std::exp( -seconds / glide_seconds ) );
		return true;
	}

	// ---- the line ------------------------------------------------------------------

	namespace {
		// how many ticks after its start the line is whole.
		constexpr float rise_ticks{ 24.0f };

		// how it looks, in units: a thin ribbon a little over the floor.
		constexpr float line_width{ 3.5f };
		constexpr float line_height{ 5.0f };
		constexpr float line_strength{ 0.8f };

		// this near the player's eyes, in units, it is gone, and whole from there on: a fall leads through them.
		constexpr float gone_distance{ 24.0f };
		constexpr float whole_distance{ 72.0f };

		// a piece of the line between two corners, the ticks of the run the whole line covers, and who looks at it.
		struct piece_t {
			const corner_t& m_from;
			const corner_t& m_to;
			float           m_start;
			float           m_end;
			vector_t        m_eyes;
		};

		vector_t place_at( const piece_t& piece, float tick ) noexcept {
			const float share = ( tick - piece.m_from.m_tick ) / ( piece.m_to.m_tick - piece.m_from.m_tick );
			vector_t    place = between( piece.m_from.m_position, piece.m_to.m_position, share );
			place.m_z += line_height;

			return place;
		}

		// how much of its colour the line has at a tick: it fades in at its start, out at its end and at the eyes.
		float strength_at( const piece_t& piece, float tick ) noexcept {
			const float rise     = std::clamp( ( tick - piece.m_start ) / rise_ticks, 0.0f, 1.0f );
			const float fall     = std::clamp( ( piece.m_end - tick ) / fade_ticks, 0.0f, 1.0f );
			const float distance = apart( piece.m_eyes, place_at( piece, tick ) );

			return line_strength * rise * fall * overlay::smooth( gone_distance, whole_distance, distance );
		}

		// where a ribbon from this tick ends: a ribbon's colour changes evenly, so a fade begins and ends at one.
		float ribbon_end( const piece_t& piece, float tick ) noexcept {
			float end = std::min( piece.m_to.m_tick, piece.m_end );

			for( const float fade : { piece.m_start + rise_ticks, piece.m_end - fade_ticks } ) {
				if( fade > tick )
					end = std::min( end, fade );
			}

			return end;
		}

		// the ribbons of one piece, up to room of them; returns how many.
		std::size_t draw_piece( WorldDraw& draw, const piece_t& piece, std::uint32_t colour,
		                        std::size_t room ) noexcept {
			const float last  = std::min( piece.m_to.m_tick, piece.m_end );
			float       from  = std::max( piece.m_from.m_tick, piece.m_start );
			std::size_t drawn = 0;

			while( from < last && drawn < room ) {
				const float to = ribbon_end( piece, from );
				draw.add_ribbon( draw_layer_t::route, place_at( piece, from ), place_at( piece, to ), line_width,
				                 line_width, scale_alpha( colour, strength_at( piece, from ) ),
				                 scale_alpha( colour, strength_at( piece, to ) ) );
				from = to;
				++drawn;
			}

			return drawn;
		}

		bool before( float tick, const corner_t& corner ) noexcept {
			return tick < corner.m_tick;
		}
	}

	std::size_t draw_route( WorldDraw& draw, const route_t& route, float tick, const vector_t& eyes,
	                        std::uint32_t colour ) noexcept {
		const std::vector< corner_t >& corners = route.m_corners;
		if( corners.empty( ) )
			return 0;

		const float start = tick - ticks_behind;
		const float end   = tick + ticks_ahead;

		// the first corner the line leads to.
		const auto  found = std::upper_bound( corners.begin( ) + 1, corners.end( ), start, before );
		std::size_t next  = static_cast< std::size_t >( found - corners.begin( ) );
		std::size_t drawn = 0;

		for( ; next < corners.size( ) && drawn < max_shapes; ++next ) {
			const piece_t piece{ corners[ next - 1 ], corners[ next ], start, end, eyes };
			if( piece.m_from.m_tick >= end )
				break;

			// the run went through a portal: no line between its two sides.
			if( !piece.m_to.m_after_portal )
				drawn += draw_piece( draw, piece, colour, max_shapes - drawn );
		}

		return drawn;
	}

	// ---- the feature --------------------------------------------------------------

	RouteLine::~RouteLine( ) {
		remove( );
	}

	bool RouteLine::install( Events& events, const ghost::Ghost& ghost, WorldDraw* draw ) {
		if( m_events )
			return false;

		// all of it up front: a new run never allocates.
		try {
			m_route.reserve( );
		} catch( const std::bad_alloc& ) {
			m_route = { };
			return false;
		}

		m_events = &events;
		m_ghost  = &ghost;
		m_draw   = draw;

		// a new attempt, and every frame.
		const bool added = events.add_listener< cm_timer_start_event_t >( member_callback< &RouteLine::on_start >,
		                                                                  this ) &&
		                   events.add_listener< restart_event_t >( member_callback< &RouteLine::on_restart >, this ) &&
		                   events.add_listener< frame_event_t >( member_callback< &RouteLine::on_frame >, this );
		if( !added ) {
			remove( );
			return false;
		}

		return true;
	}

	void RouteLine::remove( ) {
		if( !m_events )
			return;

		hide( );
		m_events->remove_listeners( this );
		m_events = nullptr;
	}

	void RouteLine::on_start( const cm_timer_start_event_t& ) {
		m_follower.start_over( );
	}

	void RouteLine::on_restart( const restart_event_t& ) {
		m_follower.start_over( );
	}

	void RouteLine::on_frame( const frame_event_t& event ) {
		// switched off: this branch is the whole cost, after one frame that takes a showing line away.
		if( !m_enabled.load( std::memory_order_relaxed ) ) {
			if( m_shapes > 0 )
				hide( );

			return;
		}

		// is there a run, and a player to lead along it?
		const game_state_t& state  = *event.m_state;
		const bool          player = state.m_challenge_mode && state.m_player.m_known;
		if( !m_draw || !m_ghost->ghost_ready( ) || !player ) {
			hide( );
			return;
		}

		// another run: its way, from its start.
		if( m_run != m_ghost->run_revision( ) ) {
			m_run = m_ghost->run_revision( );
			build_route( m_ghost->samples( ).data( ), m_ghost->samples( ).size( ), m_route );
			m_follower.start_over( );
		}

		// where the player is on it.
		const bool there = m_follower.follow( m_route, state.m_player.m_position, event.m_frame_time );
		hide( );

		if( !there )
			return;

		// from their eyes.
		vector_t eyes = state.m_player.m_position;
		eyes.m_z += state.m_player.m_ducked ? ducked_eye_height : eye_height;

		m_shapes = draw_route( *m_draw, m_route, m_follower.tick( ), eyes, ghost::race_colour( m_ghost->race( ) ) );
	}

	// the line goes: drawn again in the same frame it moved, else it fades out.
	void RouteLine::hide( ) noexcept {
		if( m_shapes > 0 )
			m_draw->clear( draw_layer_t::route );

		m_shapes = 0;
	}
}
