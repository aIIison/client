#include "replay.h"

#include "console.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>

// what the partner's clock keeps from tick to tick: how far beside its path the body is, why it stands or was
// let go, and all of it in a savestate.
namespace p2sr::recorded_partner {
	// -- beside its path --

	void Replay::set_aside( const vector_t& off, bool moves ) {
		const std::int32_t tick = whole_tick( );

		if( tick < 0 )
			return;

		aside_at_t& kept = m_asides[ static_cast< std::size_t >( tick ) % track_history ];
		kept.m_tick      = tick;
		kept.m_off       = off;
		kept.m_move      = moves ? offset_by( off, m_aside.m_off, -1.0f ) : vector_t{ };

		m_aside.m_off = off;
	}

	aside_at_t Replay::aside_at( std::int32_t tick ) const noexcept {
		const aside_at_t& kept = m_asides[ static_cast< std::size_t >( std::max( tick, 0 ) ) % track_history ];

		if( kept.m_tick == tick )
			return kept;

		// none kept: on its path.
		aside_at_t on_path{ };
		on_path.m_tick = tick;

		return on_path;
	}

	void Replay::clear_aside( ) {
		aside_at_t unset{ };
		unset.m_tick = none;

		m_aside = { };
		std::fill( std::begin( m_asides ), std::end( m_asides ), unset );
	}

	// -- standing, and let go --

	void Replay::set_stand( body_reason_t reason, std::int32_t server_tick ) {
		if( reason == m_stand )
			return;

		const std::int32_t tick = whole_tick( );

		if( reason != body_reason_t::none )
			console_detail( "[p2sr] %s: its body stands at track tick %d (server tick %d): %s\n", m_name, tick,
			                server_tick, body_reason_name( reason ) );
		else
			console_detail( "[p2sr] %s: its body goes on from track tick %d after %d ticks (%s)\n", m_name, tick,
			                m_stood, body_reason_name( m_stand ) );

		// a new stand counts from here.
		if( m_stand == body_reason_t::none )
			m_stood = 0;

		m_stand = reason;

		if( stand_tie( ) < 0 )
			return;

		// say which tie it is.
		const tie_t& tie = m_demo.m_ties[ static_cast< std::size_t >( stand_tie( ) ) ];
		console_detail( "[p2sr] %s: a %s tie on its %s holds it, for the runner's touch at run tick %d\n", m_name,
		                tie_kind_name( tie.m_kind ), thing_kind_name( tie.m_touch.m_kind ), tie.m_touch.m_first );
	}

	void Replay::let_go( body_reason_t reason, std::int32_t server_tick ) {
		if( m_fell != body_reason_t::none )
			return;

		console_detail( "[p2sr] %s: its body is released at track tick %d (server tick %d): %s\n", m_name,
		                whole_tick( ), server_tick, body_reason_name( reason ) );

		m_fell                    = reason;
		m_placed_known            = false;
		m_played.m_crouch_left    = -1;
		m_recovery.m_fall         = { };
		m_recovery.m_fall.m_tick  = whole_tick( );
		m_recovery.m_fall.m_since = server_tick;
		m_recovery.m_alone_since  = none;

		hold_view( );
		set_stand( reason, server_tick );
	}

	void Replay::hold_view( ) {
		const std::int32_t lag = std::max( m_demo.m_lag, 0 );
		vector_t           view{ };

		if( view_at( m_demo.m_commands, m_demo.m_moments, lag, track( ), view ) ) {
			m_view.m_idle_run = idle_view( view );
			m_view.m_idle_now = m_view.m_idle_run;
		}

		m_view.m_idling      = true;
		m_view.m_idle_easing = 0;
	}

	// -- savestates --

	void Replay::save_clock( clock_save_t& save ) const {
		// the clock.
		save.m_kept       = m_start_tick >= 0;
		save.m_start_tick = m_start_tick;
		save.m_track_tick = m_track_tick;
		save.m_into       = m_into;
		save.m_rate       = m_rate;
		save.m_waited     = m_waited;
		save.m_ended      = m_ended;

		// where its body is.
		save.m_fell   = m_fell;
		save.m_off    = m_aside.m_off;
		save.m_damage = m_damage;

		// what holds it.
		save.m_links = m_states;
		save.m_holds.clear( );

		for( const test_hold_t& hold : m_holds )
			save.m_holds.push_back( hold.m_state );

		save.m_ties = m_tie_states;
		save_done( save );
	}

	bool Replay::resume( const clock_save_t& save ) {
		if( !save.m_kept || !take_controls( ) )
			return false;

		m_start_tick = save.m_start_tick;
		load_clock( save );

		return true;
	}

	void Replay::load_clock( const clock_save_t& save ) {
		// the game may have it back as unseen as it was then.
		m_way.m_hidden = m_way.m_hidden || save.m_unseen;
		leave_way( );

		if( !save.m_kept || m_start_tick < 0 )
			return;

		// is it of the demo in play?
		const bool same_demo = save.m_links.size( ) == m_states.size( ) && save.m_holds.size( ) == m_holds.size( ) &&
		                       save.m_ties.size( ) == m_tie_states.size( );

		if( !same_demo )
			return;

		// the clock.
		m_start_tick = save.m_start_tick;
		m_track_tick = save.m_track_tick;
		m_into       = save.m_into;
		m_rate       = save.m_rate;
		m_waited     = save.m_waited;
		m_ended      = save.m_ended;
		m_fell       = save.m_fell;
		m_damage     = save.m_damage;

		// what holds it.
		m_states = save.m_links;

		for( std::size_t index = 0; index < m_holds.size( ); ++index )
			m_holds[ index ].m_state = save.m_holds[ index ];

		m_tie_states = save.m_ties;

		// the cubes are where the savestate has them.
		for( partner_fall_t& fall : m_demo.m_falls )
			fall.m_ours = -1;

		m_game.m_seen_count  = 0;
		m_game.m_seen_looked = -1;

		// nothing was played on this clock yet.
		std::fill( std::begin( m_ring_ticks ), std::end( m_ring_ticks ), -1 );
		clear_aside( );
		set_aside( save.m_off, false );

		// what is heard on the same tick again isn't the last one doubled.
		m_heard_tick            = -1;
		m_game.m_bridges_looked = -1;

		// no command was given on it, and no shot waits.
		m_last_tick              = -1;
		m_played.m_newest_server = -1;
		forget_commands( );

		// what it waited for is asked again.
		m_blocked_link = -1;
		m_asked        = -1.0;
		m_stand        = body_reason_t::none;
		m_stood        = 0;
		m_floored      = false;

		// our game's entities are looked up again.
		m_runner_before_known = false;
		m_game.m_looked_up    = false;
		m_game.m_keep_rest    = true;

		if( m_fell != body_reason_t::none )
			hold_view( );

		load_done( save );
		console_detail( "[p2sr] %s: the savestate's clock: track tick %.1f at server tick %d\n", m_name, track( ),
		                m_track_tick );
	}
}
