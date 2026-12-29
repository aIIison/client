#include "run/route_line.h"

#include "bridge/engine_bridge.h"
#include "callback.h"
#include "client.h"
#include "client/game_part.h"
#include "game_state.h"
#include "report.h"
#include "run/ghost.h"
#include "text.h"
#include "vector_maths.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

// the route line: the player's place on the compared run's way (route.cpp), and the ribbons ahead of them.
namespace p2sr::route_line {
	// -- following the player --

	void Follower::leave( ) noexcept {
		m_away = overlay::fade_seconds;
	}

	void Follower::find( const route_t& route, const vector_t& player ) noexcept {
		// off the way, the line stays where they left it.
		const std::size_t match = match_path( route.m_path.data( ), route.m_path.size( ), player, m_match );
		if( match < route.m_path.size( ) )
			m_match = match;

		// the first point, when they were never on it.
		m_match  = std::min( m_match, route.m_path.size( ) - 1 );
		m_target = static_cast< float >( route.m_line_ticks[ m_match ] );
	}

	bool Follower::glide( float seconds ) noexcept {
		// how long the line takes to catch up with most of a step, and the ticks it no longer glides over.
		constexpr float glide_seconds{ 0.1f };
		constexpr float far_ticks{ 1.5f * ticks_per_second };

		// somewhere else at once: it fades out here first, then comes back there.
		if( m_away <= 0.0f && std::fabs( m_target - m_tick ) > far_ticks ) {
			leave( );
			return false;
		}

		if( m_away > 0.0f ) {
			m_away -= seconds;
			m_tick = m_target;

			return m_away <= 0.0f;
		}

		// it glides after them, so a tick's step never shows.
		m_tick += ( m_target - m_tick ) * ( 1.0f - std::exp( -seconds / glide_seconds ) );
		return true;
	}

	// -- the line --

	namespace {
		// how many ticks after its start the line is whole.
		constexpr float rise_ticks{ 24.0f };

		// how it looks, in units: a thin ribbon a little over the floor.
		constexpr float line_width{ 3.5f };
		constexpr float line_height{ 5.0f };
		constexpr float line_strength{ 0.8f };

		// a piece of the line between two corners, and the ticks the whole line covers.
		struct piece_t {
			const corner_t& m_from;
			const corner_t& m_to;
			float           m_start;
			float           m_end;
		};

		vector_t place_at( const piece_t& piece, float tick ) noexcept {
			const float share = ( tick - piece.m_from.m_tick ) / ( piece.m_to.m_tick - piece.m_from.m_tick );
			vector_t    place = between( piece.m_from.m_position, piece.m_to.m_position, share );
			place.m_z += line_height;

			return place;
		}

		// how much of its colour the line has at a tick: it fades in at its start and out at its end.
		float strength_at( const piece_t& piece, float tick ) noexcept {
			const float rise = std::clamp( ( tick - piece.m_start ) / rise_ticks, 0.0f, 1.0f );
			const float fall = std::clamp( ( piece.m_end - tick ) / fade_ticks, 0.0f, 1.0f );

			return line_strength * rise * fall;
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
		std::size_t draw_piece( WorldDraw& draw, const piece_t& piece, std::uint32_t colour, std::uint8_t slot,
		                        std::size_t room ) noexcept {
			const float last  = std::min( piece.m_to.m_tick, piece.m_end );
			float       from  = std::max( piece.m_from.m_tick, piece.m_start );
			std::size_t drawn = 0;

			while( from < last && drawn < room ) {
				const float to = ribbon_end( piece, from );
				draw.add_ribbon( draw_layer_t::route, place_at( piece, from ), place_at( piece, to ), line_width,
				                 line_width, scale_alpha( colour, strength_at( piece, from ) ),
				                 scale_alpha( colour, strength_at( piece, to ) ), slot );
				from = to;
				++drawn;
			}

			return drawn;
		}

		bool before( float tick, const corner_t& corner ) noexcept {
			return tick < corner.m_tick;
		}
	}

	std::size_t draw_route( WorldDraw& draw, const route_t& route, float tick, std::uint32_t colour,
	                        std::uint8_t slot ) noexcept {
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
			const piece_t piece{ corners[ next - 1 ], corners[ next ], start, end };
			if( piece.m_from.m_tick >= end )
				break;

			// the run went through a portal: no line between its two sides.
			if( !piece.m_to.m_after_portal )
				drawn += draw_piece( draw, piece, colour, slot, max_shapes - drawn );
		}

		return drawn;
	}

	// -- the feature --

	RouteLine::RouteLine( )
	    : Feature{ "route_line", "draw a line in the world where the run your splits compare against goes next" } {
		row( "Practice", "Route line",
		     "In challenge mode, a soft line shows where the run you compare against goes next." );
		off_by_default( );
		practice_only( );

		needs< ghost::Ghost >( );  // it has the run
	}

	RouteLine::~RouteLine( ) {
		remove( );
	}

	void RouteLine::install( ) {
		WorldDraw* const draw = client( ).game( ).m_screen_lines ? &game( ).world_draw( ) : nullptr;

		if( !install( events( ), get< ghost::Ghost >( ), draw ) )
			fail( "there is no room for its listeners" );
	}

	// while its row is on, the ghost keeps its run in Run mode too: a PB set there leads through practice.
	void RouteLine::follow( ) {
		get< ghost::Ghost >( ).set_needed( value( ) != 0 );
	}

	const char* RouteLine::waits_for( ) const {
		const game_state_t& state = client( ).game_state( );

		return state.m_map[ 0 ] && !state.m_challenge_mode ? "The route line needs challenge mode" : nullptr;
	}

	std::string RouteLine::status( ) const {
		char text[ 240 ];
		copy_text( text, value( ) != 0 ? "0 shapes: off in Run mode" : "0 shapes: off" );

		if( on( ) )
			status( text, sizeof( text ) );

		return std::string{ "route line: " } + text;
	}

	bool RouteLine::install( Events& events, const ghost::Ghost& ghost, WorldDraw* draw ) {
		if( m_events )
			return false;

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

	void RouteLine::report( Report& report ) const {
		const char* word = state_word( );

		if( on( ) )
			word = m_shapes > 0 ? "drawn" : "hidden";

		// it leads along the ghost's run.
		report.state( "route_line", word );

		if( on( ) )
			report.value( "why_hidden", m_hidden );
	}

	// -- the player's place on the route --

	place_t RouteLine::save_place( ) const noexcept {
		// no run has the revision 0.
		return m_place_lost ? place_t{ } : place_t{ m_run, m_follower.match( ) };
	}

	void RouteLine::restore_place( const place_t& place ) noexcept {
		// the player is looked for again, around the place they had on this run.
		m_found_tick = no_tick;
		m_place_lost = m_place_lost || place.m_run != m_run;
		m_follower.start_at( place.m_match );
	}

	void RouteLine::follow( const route_t& route, const game_state_t& state ) noexcept {
		// another run: the old line fades out before its line comes.
		if( m_run != m_ghost->run_revision( ) ) {
			m_run        = m_ghost->run_revision( );
			m_place_lost = true;
			m_follower.leave( );
		}

		if( m_place_lost ) {
			m_follower.start_at( point_at( route, m_ghost->attempt_ticks( state ) ) );
			m_found_tick = no_tick;
			m_place_lost = false;
		}

		// the player moves once a tick.
		if( m_found_tick == state.m_tick )
			return;

		m_found_tick = state.m_tick;
		m_follower.find( route, state.m_player.m_position );
	}

	void RouteLine::on_start( const cm_timer_start_event_t& ) {
		m_follower.start_at( 0 );
	}

	void RouteLine::on_restart( const restart_event_t& ) {
		m_follower.start_at( 0 );
	}

	// -- each frame --

	bool RouteLine::wanted( const game_state_t& state ) noexcept {
		if( !m_draw )
			m_hidden = "no UI to draw it";
		else if( state.m_demo_playback )
			m_hidden = "a demo plays";
		else if( !state.m_challenge_mode )
			m_hidden = "not in challenge mode";
		else if( !state.m_player.m_known )
			m_hidden = "no player yet";
		else
			m_hidden = nullptr;

		return m_hidden == nullptr;
	}

	void RouteLine::on_frame( const frame_event_t& event ) {
		// switched off: this branch is the whole cost, after one frame that takes a showing line away.
		if( !on( ) ) {
			if( m_shapes > 0 )
				hide( );

			m_place_lost = true;
			return;
		}

		// is there a player to lead, and a run?
		const game_state_t& state = *event.m_state;
		const route_t*      route = m_ghost->route( );
		if( !wanted( state ) || !route ) {
			hide( );
			m_place_lost = true;
			return;
		}

		// the line glides after them.
		follow( *route, state );
		const bool there = m_follower.glide( event.m_frame_time );
		hide( );

		if( !there )
			return;

		// split screen: only in the view of the robot the player controls.
		const std::uint8_t own_slot = m_ghost->robot( ) == robot_t::orange ? 1 : 0;
		const std::uint8_t slot     = state.m_splitscreen ? own_slot : WorldDraw::every_slot;

		m_shapes = draw_route( *m_draw, *route, m_follower.tick( ), ghost::race_colour( m_ghost->race( ) ), slot );
	}

	// the line goes: drawn again in the same frame it moved, else it fades out.
	void RouteLine::hide( ) noexcept {
		if( m_shapes > 0 )
			m_draw->clear( draw_layer_t::route );

		m_shapes = 0;
	}

	void RouteLine::status( char* buffer, std::size_t size ) const noexcept {
		if( m_hidden )
			std::snprintf( buffer, size, "0 shapes: %s", m_hidden );
		else if( !m_ghost->route( ) ) {
			char missing[ 200 ];
			m_ghost->why_missing( missing, sizeof( missing ) );
			std::snprintf( buffer, size, "0 shapes: %s", missing );
		}
		else
			std::snprintf( buffer, size, "%u shapes, from tick %.0f of the run", static_cast< unsigned >( m_shapes ),
			               static_cast< double >( m_follower.tick( ) ) );
	}
}
