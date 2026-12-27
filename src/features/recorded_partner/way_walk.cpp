#include "replay.h"

#include "console.h"
#include "live_read.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>

// the way of a partner off its run back to a tick of it on foot (docs/recorded_partner.md, "On foot"). whatever is
// wrong with it, the fade takes over from where it is (way_back.cpp).
namespace p2sr::recorded_partner {
	namespace {
		using corners_t = std::vector< way_corner_t >;

		// the corner a way ends at.
		std::size_t last_corner( const corners_t& corners, bool returns ) noexcept {
			return returns ? 0 : corners.size( ) - 1;
		}

		std::size_t corner_after( std::size_t corner, bool returns ) noexcept {
			return returns ? corner - 1 : corner + 1;
		}

		// the piece that leads to a corner is one for a crouched robot: on the way back it is the next corner's.
		bool low_piece( const corners_t& corners, std::size_t corner, bool returns ) noexcept {
			const std::size_t of = returns ? corner + 1 : corner;

			return of < corners.size( ) && corners[ of ].m_ducked;
		}

		// it has to be small on this piece, or so soon that it begins now; ends_low: at the way's end.
		bool low_ahead( const corners_t& corners, const way_back_t& way, bool ends_low ) noexcept {
			const std::size_t last = last_corner( corners, way.m_returns );
			vector_t          at   = way.m_at;
			float             left = static_cast< float >( duck_ahead ) * walk_step;

			for( std::size_t corner = way.m_corner;; corner = corner_after( corner, way.m_returns ) ) {
				if( low_piece( corners, corner, way.m_returns ) )
					return true;

				left -= apart( at, corners[ corner ].m_at );
				at = corners[ corner ].m_at;

				if( left <= 0.0f )
					return false;

				if( corner == last )
					return ends_low;
			}
		}

		// where its next step takes it toward a corner: on the floor there, so over a kerb and not through it.
		vector_t next_step( const body_world_t& world, const vector_t& at, const vector_t& corner ) noexcept {
			const float left = across( at, corner );

			if( left <= walk_step )
				return corner;

			vector_t to = between( at, corner, walk_step / left );
			to.m_z      = at.m_z;
			float height{ };

			if( world_floor( world, to, piece_rise, height ) )
				to.m_z = height;

			return to;
		}

		// what the runner holds is in its next step, and it doesn't stand in that already.
		bool held_in_front( const body_world_t& world, const vector_t& at, const vector_t& to, bool ducks ) noexcept {
			if( world.m_runner_held <= 0 )
				return false;

			const vector_t mins{ -hull_half, -hull_half, floor_over };
			const vector_t maxs{ hull_half, hull_half, ducks ? ducked_height : player_height };
			sweep_t        hit{ };

			return world.m_sweep( world.m_context, at, to, mins, maxs, &world.m_runner_held, 1, -1, hit ) && hit.m_hit &&
			       !hit.m_start_solid;
		}
	}

	// -- looking for one --

	// on foot when the run has ground to look on, else by the fade at once.
	void Replay::look_for_way( std::int32_t server_tick ) {
		const vector_t     goal  = m_way.m_turned ? m_way.m_left : place_at( m_demo, m_way.m_target );
		const std::int32_t until = std::max( { whole_tick( ), m_way.m_target, m_recovery.m_redo_until } );

		m_way.m_returns     = false;
		m_way.m_corner      = 0;
		m_way.m_velocity    = { };
		m_way.m_waits_since = none;

		if( m_way.m_hidden || !begin_search( m_demo.m_ways, m_way.m_at, goal, until, m_search ) ) {
			fade_away( server_tick );
			return;
		}

		start_phase( way_phase_t::looks, server_tick );
	}

	// our game as its feet need it: what it still has in its hands goes with it, what it put down is in its way. what the
	// runner holds makes way as they do.
	body_world_t Replay::foot_world( ) {
		body_world_t       world = body_world( );
		const std::int32_t index = handle_of( m_slot + 1, touch_field( thing_kind_t::object ) );
		world.m_held_entity      = index == m_recovery.m_let_go ? none : index;
		world.m_runner_held      = handle_of( 2 - m_slot, touch_field( thing_kind_t::object ) );
		world.m_dissolves        = member_callback< &Replay::dissolves >;
		world.m_sweep_past       = member_callback< &Replay::sweep_past >;

		return world;
	}

	// what is left of a cube drifts on for a second or two after it dissolved, and no player touches it.
	bool Replay::dissolves( std::int32_t entity ) {
		constexpr std::int64_t dissolving{ 16 };
		std::int64_t           group{ };

		return read_field( m_sources, entity, "m_CollisionGroup", group ) && group == dissolving;
	}

	void Replay::look_on( std::int32_t server_tick ) {
		const body_world_t world = foot_world( );
		const bool         timed = console_details( );
		const auto         began = timed ? std::chrono::steady_clock::now( ) : std::chrono::steady_clock::time_point{ };
		const search_t     found = search_on( m_demo.m_ways, world, m_search );

		if( timed ) {
			const std::chrono::duration< double, std::milli > took = std::chrono::steady_clock::now( ) - began;
			m_search.m_spent += took.count( );
			m_search.m_worst = std::max( m_search.m_worst, took.count( ) );
		}

		turn_on_foot( false );

		if( found == search_t::looks )
			return;

		const std::int32_t ticks = found == search_t::found ? walk_ticks( m_search ) : 0;
		const bool         late  = server_tick - m_way.m_began + ticks > trip_most;

		console_detail( "[p2sr] %s: %s to track tick %d: %d ticks on foot, after %d pieces tried in %d ticks (%.2f ms, at "
		                "most %.2f in one; server tick %d)\n",
		                m_name, ticks > 0 ? "walks back" : "finds no way on foot", m_way.m_target, ticks,
		                m_search.m_pieces, m_search.m_ticks, m_search.m_spent, m_search.m_worst, server_tick );

		if( ticks <= 0 || late ) {
			fade_away( server_tick );
			return;
		}

		++m_way_counts.m_walks;
		m_way.m_ducks  = ( way_buttons( ) & sdk::IN_DUCK ) != 0;
		m_way.m_up     = true;
		m_way.m_corner = 1;
		start_phase( way_phase_t::walks, server_tick );
	}

	// -- the fade instead --

	void Replay::fade_away( std::int32_t server_tick ) {
		++m_way_counts.m_fades;
		start_phase( way_phase_t::fades_out, server_tick );
		show( false );
	}

	void Replay::give_up_walk( std::int32_t server_tick, const char* why ) {
		console_detail( "[p2sr] %s: fades on its way on foot, at %.0f %.0f %.0f (server tick %d): %s\n", m_name,
		                static_cast< double >( m_way.m_at.m_x ), static_cast< double >( m_way.m_at.m_y ),
		                static_cast< double >( m_way.m_at.m_z ), server_tick, why );
		fade_away( server_tick );
	}

	// -- each tick of it --

	// the runner stands in its next step, and it isn't on its way out of them.
	bool Replay::runner_in_front( const vector_t& to ) const {
		if( !robots_collide( ) || apart( clear_of( to, m_way.m_ducks, m_watched ), to ) == 0.0f )
			return false;

		return across( to, m_watched.m_position ) <= across( m_way.m_at, m_watched.m_position );
	}

	// where its way leads; there: as the run looked where it ends.
	void Replay::turn_on_foot( bool there ) {
		vector_t wanted = m_view.m_idle_now;

		if( there && m_way.m_turned )
			wanted = m_way.m_left_view;
		else if( there )
			view_at( m_demo.m_commands, m_demo.m_moments, std::max( m_demo.m_lag, 0 ), m_way.m_target, wanted );
		else {
			// a corner further than the next: the way is a little ragged.
			const corners_t&  corners = m_search.m_corners;
			const bool        walks   = m_way.m_phase == way_phase_t::walks;
			const std::size_t last    = walks ? last_corner( corners, m_way.m_returns ) : 0;
			const std::size_t next    = m_way.m_corner == last ? last : corner_after( m_way.m_corner, m_way.m_returns );
			const vector_t    ahead   = walks ? corners[ next ].m_at : place_at( m_demo, m_way.m_target );

			if( across( m_way.m_at, ahead ) > hull_half )
				wanted = { 0.0f, facing( m_way.m_at, ahead ).m_y, 0.0f };
		}

		m_view.m_idle_now = turned_toward( m_view.m_idle_now, wanted, walk_turn );
		m_view.m_idle_run = wanted;
	}

	void Replay::walk( std::int32_t server_tick ) {
		const corners_t&  corners = m_search.m_corners;
		const std::size_t last    = last_corner( corners, m_way.m_returns );

		// it stands on a corner: on to the next.
		while( m_way.m_corner != last && apart( m_way.m_at, corners[ m_way.m_corner ].m_at ) <= 0.0f )
			m_way.m_corner = corner_after( m_way.m_corner, m_way.m_returns );

		const way_corner_t& next = corners[ m_way.m_corner ];
		m_way.m_velocity         = { };

		if( server_tick - m_way.m_began >= trip_most ) {
			give_up_walk( server_tick, "it takes too long" );
			return;
		}

		if( apart( m_way.m_at, next.m_at ) <= 0.0f ) {
			end_walk( server_tick );
			return;
		}

		// is the rest of the piece as it was?
		const body_world_t world = foot_world( );
		const piece_t      piece = way_piece( m_demo.m_ways, world, m_way.m_at, next.m_at );
		const bool         low   = low_piece( corners, m_way.m_corner, m_way.m_returns );

		if( piece == piece_t::blocked || ( piece == piece_t::ducked && !low ) ) {
			give_up_walk( server_tick, "something is in its way" );
			return;
		}

		m_way.m_ducks = low_ahead( corners, m_way, ducks_at( m_demo, m_way.m_target ) );
		turn_on_foot( false );

		// it is small before it goes where only that fits.
		if( piece == piece_t::ducked && !m_way.m_small )
			return;

		// the runner is let by, with what they carry.
		const vector_t to = next_step( world, m_way.m_at, next.m_at );

		if( runner_in_front( to ) || held_in_front( world, m_way.m_at, to, m_way.m_ducks ) ) {
			m_way.m_waits_since = m_way.m_waits_since < 0 ? server_tick : m_way.m_waits_since;

			if( server_tick - m_way.m_waits_since >= room_ticks )
				give_up_walk( server_tick, "the runner stays in it" );

			return;
		}

		m_way.m_waits_since  = none;
		m_way.m_velocity     = offset_by( { }, offset_by( to, m_way.m_at, -1.0f ), ticks_per_second );
		m_way.m_velocity.m_z = 0.0f;
		m_way.m_at           = to;
	}

	// the runner made it without it: back over the ground it came by, or by a new way when it is on its second.
	void Replay::walk_back( std::int32_t server_tick ) {
		corners_t& corners = m_search.m_corners;
		const bool walks   = m_way.m_phase == way_phase_t::walks;
		m_way.m_returns    = true;

		// it hasn't gone a step.
		if( !walks && apart( m_way.m_at, m_way.m_left ) == 0.0f ) {
			corners.clear( );
			corners.push_back( { m_way.m_at, false } );
			m_way.m_corner = 0;
			m_way.m_ducks  = ( way_buttons( ) & sdk::IN_DUCK ) != 0;
			m_way.m_up     = true;
			start_phase( way_phase_t::walks, server_tick );
			return;
		}

		if( !walks || apart( corners.front( ).m_at, m_way.m_left ) > 0.0f ) {
			look_for_way( server_tick );
			return;
		}

		if( m_way.m_corner > 0 )
			--m_way.m_corner;
	}

	// there: it looks as the run did first, then asks whether it can still go on from here.
	void Replay::end_walk( std::int32_t server_tick ) {
		turn_on_foot( true );

		if( view_apart( m_view.m_idle_now, m_view.m_idle_run ) > 0.1f )
			return;

		const std::int32_t target = target_now( );

		if( target < 0 || target >= m_way.m_target ) {
			console_detail( "[p2sr] %s: is at track tick %d on foot (server tick %d)\n", m_name, m_way.m_target,
			                server_tick );
			be_there( server_tick );
			return;
		}

		// not from here any more: on to the earlier tick, on foot twice at most.
		const bool walks = m_way.m_moves < most_moves;
		m_way.m_target   = target;
		leave_object( );

		if( !walks ) {
			fade_away( server_tick );
			return;
		}

		++m_way.m_moves;
		look_for_way( server_tick );
	}
}
