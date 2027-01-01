#include "replay.h"

#include "console.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>

// the way of a partner off its run back to a tick of it (docs/recorded_partner.md, "Recoveries"): its phases, and the
// fade. on foot it is way_walk.cpp's.
namespace p2sr::recorded_partner {
	bool ducks_at( const replay_demo_t& demo, std::int32_t tick ) noexcept {
		const demos::runner_state_t* runner = demos::runner_at( demo.m_runner_states, tick );

		return runner && runner->m_ducked;
	}

	// -- seen or not --

	void Replay::show( bool shown ) {
		if( shown != m_way.m_hidden )
			return;

		m_way.m_hidden = !shown;

		if( m_sources.m_fade ) {
			m_sources.m_fade( m_sources.m_context, m_slot, shown );
			return;
		}

		if( !m_no_fade )
			console_detail( "[p2sr] %s: no fade in this client: it teleports\n", m_name );

		m_no_fade = true;
	}

	// wherever that leaves it, it is seen.
	void Replay::leave_way( ) {
		show( true );
		m_way = { };
	}

	void Replay::start_phase( way_phase_t phase, std::int32_t server_tick ) noexcept {
		m_way.m_phase = phase;
		m_way.m_since = server_tick;
	}

	// what it holds stays here. it is held from now on, whatever it is in, until it walks or is gone.
	bool Replay::begin_way( std::int32_t server_tick, const vector_t& at ) {
		leave_object( );
		m_recovery.m_alone_since = none;
		m_played.m_crouch_left   = -1;
		set_stand( body_reason_t::back, server_tick );
		m_way.m_at    = at;
		m_way.m_began = server_tick;
		look_for_way( server_tick );

		return stay( );
	}

	// -- each tick of it --

	bool Replay::come_back( std::int32_t server_tick, const player_state_t& player ) {
		m_way.m_small = player.m_ducked;

		// it plays in Exact since: its fall stays one.
		if( !recovers( ) ) {
			leave_way( );
			return true;
		}

		if( m_way.m_use >= 0 && made_it( ) && !turn_back( server_tick ) )
			return false;

		const std::int32_t took = server_tick - m_way.m_since;

		switch( m_way.m_phase ) {
		case way_phase_t::none:
			return true;

		case way_phase_t::looks:
			look_on( server_tick );
			break;

		case way_phase_t::walks:
			walk( server_tick );
			break;

		case way_phase_t::fades_out:
			if( took >= fade_ticks )
				return arrive( server_tick );

			break;

		case way_phase_t::unseen:
			if( took >= unseen_ticks && !look_round( server_tick ) )
				return false;

			break;

		case way_phase_t::waits:
			make_room( server_tick );
			break;

		case way_phase_t::fades_in:
			if( took >= fade_ticks )
				be_there( server_tick );
			break;

		case way_phase_t::rests:
			if( !go_for_player( server_tick, m_way.m_at ) )
				return false;

			if( m_way.m_phase != way_phase_t::rests )
				break;

			// a lift or a bridge it rests on may leave: then it rests elsewhere.
			if( rest_over( server_tick ) )
				end_rest( server_tick );
			else if( !floor_there( m_demo, m_way.m_target, body_world( ) ) )
				change_place( server_tick );
			break;
		}

		return m_way.m_phase == way_phase_t::none || stay( );
	}

	// put at its target, looking where the run looked there.
	bool Replay::arrive( std::int32_t server_tick ) {
		const vector_t still{ };
		m_way.m_at = place_at( m_demo, m_way.m_target );

		if( m_way.m_turned ) {
			m_way.m_at        = m_way.m_left;
			m_view.m_idle_now = m_way.m_left_view;
		}
		else if( view_at( m_demo.m_commands, m_demo.m_moments, std::max( m_demo.m_lag, 0 ), m_way.m_target,
		                  m_view.m_idle_run ) )
			m_view.m_idle_now = m_view.m_idle_run;

		start_phase( way_phase_t::unseen, server_tick );
		++m_jumps;
		console_detail( "[p2sr] %s: is put at track tick %d, unseen (server tick %d)\n", m_name, m_way.m_target,
		                server_tick );

		return m_sources.m_teleport( m_sources.m_context, m_slot, &m_way.m_at, nullptr, &still );
	}

	// the run's tick it can go on from now: its pair may have gone on the way, or a lift left.
	std::int32_t Replay::target_now( ) {
		if( m_way.m_use >= 0 )
			return player_target( m_way.m_use );

		if( m_way.m_ahead )
			return ahead_target( );

		return m_way.m_turned ? m_way.m_target : try_target( );
	}

	// can it still go on from here?
	bool Replay::look_round( std::int32_t server_tick ) {
		const std::int32_t target = target_now( );

		if( target >= 0 && target < m_way.m_target && m_way.m_moves < most_moves ) {
			++m_way.m_moves;
			m_way.m_target = target;
			leave_object( );

			return arrive( server_tick );
		}

		start_phase( way_phase_t::waits, server_tick );
		make_room( server_tick );

		return true;
	}

	// seen again once the runner isn't in its place, or beside them when they stay.
	void Replay::make_room( std::int32_t server_tick ) {
		const vector_t beside  = robots_collide( ) ? clear_of( m_way.m_at, ducks_at( m_demo, m_way.m_target ), m_watched )
		                                           : m_way.m_at;
		const bool     is_free = apart( beside, m_way.m_at ) == 0.0f;

		if( !is_free && server_tick - m_way.m_since < room_ticks )
			return;

		// not into a wall.
		if( !is_free && step_free( m_demo, m_way.m_target, m_way.m_at, beside, body_world( ) ) )
			m_way.m_at = beside;

		show( true );
		start_phase( way_phase_t::fades_in, server_tick );
	}

	void Replay::be_there( std::int32_t server_tick ) {
		if( m_way.m_turned ) {
			go_on( server_tick );
			return;
		}

		if( !m_way.m_to_rest ) {
			play_on( server_tick );
			return;
		}

		const body_reason_t before = m_way.m_redo >= 0 ? m_way.m_missing : m_recovery.m_fall.m_missing;
		m_way.m_missing            = still_missing( );

		// what it fell or stood for changed on its way: it tries at once, but not twice in a row without a rest.
		if( m_way.m_missing != before && !m_recovery.m_unrested ) {
			m_recovery.m_unrested = true;
			end_rest( server_tick );
			return;
		}

		start_phase( way_phase_t::rests, server_tick );
		m_recovery.m_unrested = false;
		m_way.m_up            = true;
		m_way.m_ducks         = ducks_at( m_demo, m_way.m_target );

		for( std::int32_t slot = 0; slot < 2; ++slot )
			m_way.m_portals[ slot ] = live_pair( slot );

		console_detail( "[p2sr] %s: rests at track tick %d (server tick %d), it can't go on: %s\n", m_name,
		                m_way.m_target, server_tick, body_reason_name( m_way.m_missing ) );
	}

	// it tries once more, from where it can go on now.
	void Replay::end_rest( std::int32_t server_tick ) {
		++m_way_counts.m_tries;
		m_way.m_to_rest = false;

		if( !change_place( server_tick ) )
			play_on( server_tick );
	}

	// what changed may have made another tick the one to go on from: it goes over to that. false when none did.
	bool Replay::change_place( std::int32_t server_tick ) {
		const std::int32_t target = try_target( );

		if( target == m_way.m_target )
			return false;

		console_detail( "[p2sr] %s: goes on from its rest at track tick %d to %d (server tick %d)\n", m_name,
		                m_way.m_target, target, server_tick );

		m_way.m_target = target;
		m_way.m_moves  = 0;
		m_way.m_began  = server_tick;
		leave_object( );
		look_for_way( server_tick );

		return true;
	}

	// only now does its clock go back, and from beside its run's place it walks there.
	void Replay::play_on( std::int32_t server_tick ) {
		const vector_t off        = offset_by( m_way.m_at, place_at( m_demo, m_way.m_target ), -1.0f );
		const bool     for_player = m_way.m_use >= 0;
		next_try_t&    next       = m_recovery.m_next;

		// their next try is a new one too.
		if( for_player ) {
			const use_t& use = m_demo.m_uses[ static_cast< std::size_t >( m_way.m_use ) ];

			m_recovery.m_left_tick = std::max( m_recovery.m_left_tick, m_way.m_left_tick );
			m_recovery.m_left_use  = std::max( m_recovery.m_left_use, use.m_touch.m_first );
			++next.m_tries;
			next.m_touching = false;
			next.m_touched  = false;
		}
		else if( m_way.m_ahead )
			leave_out( m_way.m_target, server_tick );
		else
			++tries_at( m_recovery, m_way.m_redo >= 0 ? m_way.m_redo_goal : fell_at( ) );

		m_recovery.m_target = m_way.m_target;
		leave_way( );
		start_again( server_tick, for_player );
		set_aside( off, false );

		// what it holds comes with it at once.
		m_jumped = true;
	}

	bool Replay::stay( ) {
		// on foot it keeps off the runner itself.
		if( m_way.m_phase == way_phase_t::walks )
			return m_sources.m_place( m_sources.m_context, m_slot, m_way.m_at, m_way.m_velocity );

		const vector_t still{ };
		vector_t       to = m_way.m_at;

		// the runner may touch it, as when it stands on its track.
		if( m_gives_way && robots_collide( ) )
			to = beside( to, ( way_buttons( ) & sdk::IN_DUCK ) != 0, m_watched );

		return m_sources.m_place( m_sources.m_context, m_slot, to, still );
	}

	// the crouch it has on its way: small where it fell, else the run's where it is, or what its way on foot needs.
	std::uint32_t Replay::way_buttons( ) const noexcept {
		const bool leaves = m_way.m_phase == way_phase_t::none || m_way.m_phase == way_phase_t::fades_out ||
		                    m_way.m_phase == way_phase_t::looks;

		if( m_way.m_phase == way_phase_t::walks || ( leaves && m_way.m_up ) )
			return m_way.m_ducks ? sdk::IN_DUCK : 0u;

		if( leaves && m_fell != body_reason_t::none )
			return sdk::IN_DUCK;

		const std::int32_t           at    = leaves ? whole_tick( ) : m_way.m_target;
		const demos::demo_usercmd_t* there = demos::usercmd_at( m_demo.m_commands, at );

		return there ? there->m_command.m_buttons & sdk::IN_DUCK : 0u;
	}
}
