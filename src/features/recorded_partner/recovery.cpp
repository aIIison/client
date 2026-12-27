#include "replay.h"

#include "console.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>

// going back in the run while our game goes on (docs/recorded_partner.md, "Recoveries"): the track moves to an
// earlier tick, and what the run did from there on is still to come again.
namespace p2sr::recorded_partner {
	namespace {
		// a savestate's outcomes are those of this run.
		bool same_outcomes( const std::vector< partner_outcome_t >& saved,
		                    const std::vector< partner_outcome_t >& played ) noexcept {
			return std::equal( saved.begin( ), saved.end( ), played.begin( ), played.end( ),
			                   []( const partner_outcome_t& one, const partner_outcome_t& other ) {
				                   return one.m_tick == other.m_tick && one.m_kind == other.m_kind;
			                   } );
		}
	}

	// -- asked for, and done on the next server tick --

	bool Replay::go_back( std::int32_t tick ) {
		if( !recovers( ) || !m_source_set || m_track_tick < 0 )
			return false;

		if( tick < m_demo.m_run_start || tick > whole_tick( ) )
			return false;

		leave_way( );
		m_recovery.m_target = tick;

		return true;
	}

	bool Replay::let_fall( std::int32_t server_tick ) {
		const bool plays = m_source_set && m_exact && m_track_tick >= 0 && !m_ended;

		if( !plays || m_fell != body_reason_t::none )
			return false;

		// straight down: what the run's speed is worth is a hit or a miss by chance.
		if( !m_sources.m_place( m_sources.m_context, m_slot, m_player_at, { } ) )
			return false;

		let_go( body_reason_t::floor, server_tick );

		return true;
	}

	bool Replay::put_back( std::int32_t tick ) {
		if( !m_source_set || m_track_tick < 0 || tick < m_demo.m_run_start || tick > m_last_command )
			return false;

		m_recovery.m_target  = tick;
		m_recovery.m_by_test = true;

		return true;
	}

	void Replay::start_again( std::int32_t server_tick, bool for_player ) {
		const std::int32_t target = m_recovery.m_target;
		const bool         goes   = recovers( ) || m_recovery.m_by_test;
		m_recovery.m_target       = -1;
		m_recovery.m_by_test      = false;

		// it plays in Exact since it was asked.
		if( !goes )
			return;

		console_detail( "[p2sr] %s: goes %s from track tick %d to %d (server tick %d)\n", m_name,
		                target > whole_tick( ) ? "on" : "back", whole_tick( ), target, server_tick );

		// up to where it plays a second time: the newest command it was given is played already.
		m_recovery.m_redo_until = std::max( { m_recovery.m_redo_until, whole_tick( ), m_played.m_given_tick } );
		m_recovery.m_said_until = std::max( m_recovery.m_said_until, m_played.m_signal_tick );

		// it stands there, on its track.
		forget_commands( );
		move_track( target, server_tick );
		clear_aside( );
		m_ended              = false;
		m_recovery.m_off_end = false;

		m_fell               = body_reason_t::none;
		m_asked              = -1.0;
		m_floored            = false;
		m_floorless          = 0;
		m_stand_tie          = -1;
		m_placed_known       = false;
		m_view.m_idling      = false;
		m_view.m_idle_easing = 0;

		// a button the run holds there was pressed before it.
		const demos::demo_usercmd_t* there = demos::usercmd_at( m_demo.m_commands, target );
		done_buttons_t&              done  = m_recovery.m_done;
		done.m_buttons                     = there ? there->m_command.m_buttons & fire_buttons : 0u;
		done.m_decided                     = target;
		std::fill( std::begin( done.m_kept ), std::end( done.m_kept ), done.m_buttons );

		// and what it did from there on is still to come.
		reopen_outcomes( target );
		forget_gone( );
		reopen_objects( target );
		ask_again( target );
		ask_ties_again( target, for_player );

		// what it put down as it left it takes at its pickup again.
		m_recovery.m_let_go      = -1;
		m_recovery.m_alone_since = -1;

		// the runner hasn't tried what it makes from there on.
		m_recovery.m_next.m_since = -1;
		keep_signs_before( m_recovery.m_next, target );
	}

	// only the track moves: the start stays our timer's, or its next tick would take the move back.
	void Replay::move_track( std::int32_t tick, std::int32_t server_tick ) {
		m_into       = static_cast< double >( tick - m_demo.m_run_start );
		m_track_tick = server_tick;
		m_rate       = 0.0;
		m_stop       = m_into;

		// a batch's older commands are asked for there too, not for ticks before it.
		for( std::int32_t back = 0; back < static_cast< std::int32_t >( track_history ) && back <= server_tick;
		     ++back ) {
			const std::int32_t past = server_tick - back;
			const std::size_t  slot = static_cast< std::size_t >( past ) % track_history;

			m_ring[ slot ]       = m_into;
			m_ring_ticks[ slot ] = past;
		}
	}

	// -- what is still to come again --

	void Replay::reopen_outcomes( std::int32_t tick ) {
		std::vector< partner_outcome_t >& list  = m_demo.m_outcomes;
		std::size_t                       first = list.size( );

		for( std::size_t index = list.size( ); index-- > 0; ) {
			partner_outcome_t& outcome = list[ index ];

			if( outcome.m_tick < tick )
				continue;

			first = index;

			// it isn't counted twice, and one that came early is done again too.
			count_outcome( outcome, -1 );

			if( outcome.m_delivered >= 0 || outcome.m_landed >= 0 )
				m_recovery.m_redo_until = std::max( m_recovery.m_redo_until, outcome.m_tick );

			still_to_come( outcome );
			to_run_place( outcome );
		}

		// from here on, and not as a savestate's rewind. what was said stays said (m_played.m_next_signal).
		m_played.m_next_outcome = std::min( m_played.m_next_outcome, first );
		m_played.m_outcome_tick = tick;
		m_played.m_signal_tick  = std::min( m_played.m_signal_tick, tick );
	}

	// one more, or one fewer, of what became of it.
	void Replay::count_outcome( const partner_outcome_t& outcome, std::int32_t by ) noexcept {
		if( !settled( outcome ) )
			return;

		std::uint32_t* count = &m_counts.m_missed;

		if( outcome.m_delivered >= 0 )
			count = &m_counts.m_delivered;
		else if( outcome.m_landed >= 0 )
			count = &m_counts.m_landed;

		*count += static_cast< std::uint32_t >( by );
	}

	void Replay::reopen_objects( std::int32_t tick ) {
		remember_objects( );

		for( partner_held_t& held : m_demo.m_held ) {
			if( held.m_from < tick )
				continue;

			look_anew( held );
			held.m_done = false;
		}

		// what it lost it takes again.
		lost_object_t& lost = m_recovery.m_lost;

		if( lost.m_held >= 0 && m_demo.m_held[ static_cast< std::size_t >( lost.m_held ) ].m_from >= tick )
			lost = { };

		// one it let go of before isn't moved again, also when it still fell then.
		for( partner_drop_t& drop : m_demo.m_drops ) {
			drop.m_left = drop.m_from < tick;

			if( drop.m_left )
				continue;

			drop.m_ours    = -2;
			drop.m_checked = false;
		}

		m_played.m_next_drop = first_drop( m_demo.m_drops, tick );
		m_played.m_drop_tick = tick;
	}

	// which of ours each object of the run was: a player may hold one that is looked for anew.
	void Replay::remember_objects( ) {
		for( partner_held_t& held : m_demo.m_held ) {
			const std::int32_t index = known_object( held.m_entity );

			if( index >= 0 )
				held.m_had = index;
		}
	}

	// what it reads of our game counts from now on.
	void Replay::ask_again( std::int32_t tick ) {
		for( press_pair_t& pair : m_pairs ) {
			if( pair.m_use >= tick )
				not_pressed( pair );
		}

		// a gate it waits for may have shut since. what is heard or touched only once stays as it was.
		for( std::size_t index = 0; index < m_demo.m_links.size( ); ++index ) {
			const link_t& link = m_demo.m_links[ index ];

			if( link.m_kind == link_kind_t::gate && link.m_side == link_side_t::wait && link.m_block >= tick )
				m_states[ index ] = { };
		}

		// how long a door is open, or a part on its way.
		for( std::size_t index = 0; index < m_game.m_change_live.size( ); ++index ) {
			if( m_demo.m_gate_changes[ index ].m_tick > tick )
				m_game.m_change_live[ index ].m_moving = false;
		}

		// its portals that are gone.
		for( const std::int32_t portal : { 1, 2 } ) {
			server_entity_t found{ };

			if( live_own_portal( portal, found ) && !found.m_placed )
				m_own_portals[ portal - 1 ].m_known = false;
		}
	}

	// what the runner has behind them holds it no more. what is still ahead of them holds it as if for the first time,
	// when it goes back for them, or when they hadn't come to it yet.
	void Replay::ask_ties_again( std::int32_t tick, bool for_player ) {
		const std::int32_t used_to = m_recovery.m_next.m_used_to;

		for( std::size_t index = 0; index < m_demo.m_ties.size( ); ++index ) {
			const tie_t& tie   = m_demo.m_ties[ index ];
			tie_state_t& state = m_tie_states[ index ];

			if( last_held( tie ) < tick )
				continue;

			// a pair it keeps isn't gone before it made it again.
			state.m_there = false;

			if( tie.m_touch.m_first <= used_to ) {
				state.m_over = true;
				continue;
			}

			// their own pair they don't make again for its fall.
			const bool anew = for_player || ( recovers( ) && tie.m_touch.m_made >= 0 && !state.m_touched );

			if( !anew )
				continue;

			state        = { };
			state.m_over = !readable( tie );
		}

		// and where they have to be for it.
		for( std::size_t index = 0; for_player && index < m_demo.m_links.size( ); ++index ) {
			const link_t& link = m_demo.m_links[ index ];

			if( link.m_side == link_side_t::ready && link.m_reach >= 0.0f && link.m_block >= tick &&
			    link.m_used > used_to )
				m_states[ index ] = { };
		}
	}

	// -- savestates --

	void Replay::save_done( clock_save_t& save ) const {
		save.m_recovery = m_recovery;
		save.m_unseen   = m_way.m_hidden || m_way.m_phase == way_phase_t::fades_in;
		save.m_outcomes.clear( );
		save.m_pairs.clear( );
		save.m_buttons.clear( );
		save.m_carried.clear( );
		save.m_left.clear( );

		if( !m_recovers )
			return;

		save.m_outcomes = m_demo.m_outcomes;
		save.m_pairs    = m_pairs;
		save.m_buttons  = m_buttons;
		std::copy( std::begin( m_own_portals ), std::end( m_own_portals ), std::begin( save.m_own_portals ) );

		for( const partner_held_t& held : m_demo.m_held )
			save.m_carried.push_back( held.m_done );

		for( const partner_drop_t& drop : m_demo.m_drops )
			save.m_left.push_back( drop.m_left );
	}

	// going back since the save opened again what was done by then, so the outcomes are the save's own.
	void Replay::load_done( const clock_save_t& save ) {
		m_recovery = save.m_recovery;

		// one that fell lies there anew.
		m_recovery.m_fall.m_since       = -1;
		m_recovery.m_fall.m_still_since = -1;
		m_recovery.m_lost.m_since       = -1;

		// and what the runner does counts from now on.
		m_recovery.m_next.m_since     = -1;
		m_recovery.m_next.m_looked    = -1;
		m_recovery.m_next.m_respawned = false;
		m_recovery.m_idle_since       = -1;
		m_recovery.m_alone_since      = -1;

		// is it of this run, taken while it could go back?
		const bool same_objects = save.m_carried.size( ) == m_demo.m_held.size( ) &&
		                          save.m_left.size( ) == m_demo.m_drops.size( );

		if( !m_recovers || !same_objects || save.m_pairs.size( ) != m_pairs.size( ) ||
		    !same_outcomes( save.m_outcomes, m_demo.m_outcomes ) ) {
			// another run's carries aren't this one's.
			m_recovery.m_lost   = { };
			m_recovery.m_let_go = -1;
			return;
		}

		const std::int32_t tick = whole_tick( );
		m_demo.m_outcomes       = save.m_outcomes;
		m_played.m_next_outcome = 0;
		m_played.m_outcome_tick = tick;

		// its presses, the buttons (none before they were looked up) and its portals.
		m_pairs = save.m_pairs;
		std::copy( std::begin( save.m_own_portals ), std::end( save.m_own_portals ), std::begin( m_own_portals ) );

		if( save.m_buttons.size( ) == m_buttons.size( ) )
			m_buttons = save.m_buttons;

		// the entities may have lost the relay's outputs: they are looked for at once.
		m_relayed.clear( );

		m_counts.m_landed    = 0;
		m_counts.m_delivered = 0;
		m_counts.m_missed    = 0;

		for( partner_outcome_t& outcome : m_demo.m_outcomes ) {
			outcome.m_armed = -1;
			count_outcome( outcome, 1 );
		}

		// its signals from there, without those said before it went back.
		m_played.m_next_signal = first_signal( m_demo.m_signals, std::max( tick, m_recovery.m_said_until ) + 1 );
		m_played.m_signal_tick = tick;

		// its objects are looked for anew, but a carry that was done stays done.
		remember_objects( );
		open_drops( tick );
		m_played.m_drop_tick = tick;

		for( std::size_t index = 0; index < m_demo.m_held.size( ); ++index ) {
			look_anew( m_demo.m_held[ index ] );
			m_demo.m_held[ index ].m_done = save.m_carried[ index ];
		}

		for( std::size_t index = 0; index < m_demo.m_drops.size( ); ++index )
			m_demo.m_drops[ index ].m_left = save.m_left[ index ];
	}
}
