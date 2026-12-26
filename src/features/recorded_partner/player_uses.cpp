#include "player_uses.h"

#include "replay.h"

#include "console.h"
#include "live_read.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>

// the partner goes back in its run for a player who needs another try with something it made
// (docs/recorded_partner.md, "The player's next try").
namespace p2sr::recorded_partner {
	// -- in the run --

	void find_uses( replay_demo_t& demo, const std::vector< touch_t >& touches,
	                const std::vector< bool >& runner_stands ) {
		demo.m_uses.clear( );

		if( demo.m_runner_moments.empty( ) )
			return;

		const std::int32_t first = std::max( demo.m_run_start, demo.m_runner_moments.front( ).m_tick );
		const std::int32_t last  = demo.m_runner_moments.back( ).m_tick;

		// the runner's own pair has no act of the partner's that made it.
		for( const touch_t& touch : touches ) {
			if( touch.m_made < 0 )
				continue;

			std::int32_t landing = touch.m_last + 1;

			while( landing < last && !on_ground_at( runner_stands, landing ) )
				++landing;

			demo.m_uses.push_back( { touch, first, std::min( landing, last ) } );
		}

		std::stable_sort( demo.m_uses.begin( ), demo.m_uses.end( ), []( const use_t& left, const use_t& right ) {
			return left.m_touch.m_first < right.m_touch.m_first;
		} );

		// each begins where they had landed from one before it.
		for( use_t& use : demo.m_uses ) {
			for( const use_t& before : demo.m_uses ) {
				if( before.m_landing <= use.m_touch.m_first && before.m_landing < use.m_landing )
					use.m_from = std::max( use.m_from, before.m_landing );
			}
		}
	}

	std::int32_t next_use( const replay_demo_t& demo, std::int32_t used_to ) noexcept {
		for( std::size_t index = 0; index < demo.m_uses.size( ); ++index ) {
			if( demo.m_uses[ index ].m_touch.m_first > used_to )
				return static_cast< std::int32_t >( index );
		}

		return none;
	}

	std::int32_t done_by( const replay_demo_t& demo, std::int32_t tick ) noexcept {
		std::int32_t done = none;

		for( const use_t& use : demo.m_uses ) {
			if( use.m_landing <= tick )
				done = std::max( done, use.m_touch.m_first );
		}

		return done;
	}

	// -- how far our runner is --

	namespace {
		// the first and the last tick the run's runner was near a place; -1 never.
		struct near_ticks_t {
			std::int32_t m_first{ -1 };
			std::int32_t m_last{ -1 };
		};

		near_ticks_t near_ticks( const replay_demo_t& demo, const vector_t& place ) noexcept {
			near_ticks_t found{ };

			for( const demos::track_moment_t& moment : demo.m_runner_moments ) {
				if( apart( moment.m_position, place ) > ready_reach )
					continue;

				found.m_first = found.m_first < 0 ? moment.m_tick : found.m_first;
				found.m_last  = moment.m_tick;
			}

			return found;
		}

		// they stand where the run's had just landed, and not under it.
		bool landed( const replay_demo_t& demo, std::int32_t landing, const vector_t& place ) noexcept {
			return std::any_of( demo.m_runner_moments.begin( ), demo.m_runner_moments.end( ),
			                    [ & ]( const demos::track_moment_t& moment ) {
				                    return moment.m_tick >= landing && moment.m_tick <= landing + landing_ticks &&
				                           apart( moment.m_position, place ) <= ready_reach &&
				                           place.m_z >= moment.m_position.m_z - landing_climb;
			                    } );
		}

		// the last one that shares a use's landing: its first tick, and the last tick of any of them.
		struct landing_uses_t {
			std::int32_t m_first;
			std::int32_t m_last;
		};

		landing_uses_t uses_of_landing( const replay_demo_t& demo, const use_t& one ) noexcept {
			landing_uses_t found{ one.m_touch.m_first, one.m_touch.m_last };

			for( const use_t& use : demo.m_uses ) {
				if( use.m_landing != one.m_landing )
					continue;

				found.m_first = std::max( found.m_first, use.m_touch.m_first );
				found.m_last  = std::max( found.m_last, use.m_touch.m_last );
			}

			return found;
		}

		// what is known of the next use is about another one now.
		void set_used_to( next_try_t& next, std::int32_t used_to, std::int32_t sign ) noexcept {
			next.m_used_to  = used_to;
			next.m_touching = false;
			next.m_touched  = false;
			next.m_sign     = sign;
			next.m_since    = none;
			next.m_tries    = 0;
		}
	}

	void follow_uses( const replay_demo_t& demo, const player_state_t& runner, std::int32_t track,
	                  next_try_t& next ) noexcept {
		const vector_t&    place = runner.m_position;
		const near_ticks_t at    = near_ticks( demo, place );

		if( !runner.m_grounded || at.m_first < 0 )
			return;

		// the run had them all behind it whenever it was here.
		std::int32_t       done  = std::max( next.m_used_to, done_by( demo, at.m_first ) );
		const std::int32_t index = next_use( demo, next.m_used_to );

		// or they landed from the next one, or got there without it.
		if( index >= 0 ) {
			const use_t&         use    = demo.m_uses[ static_cast< std::size_t >( index ) ];
			const landing_uses_t shared = uses_of_landing( demo, use );
			const bool           by_it  = next.m_touched || at.m_first > shared.m_last;

			if( by_it && landed( demo, use.m_landing, place ) )
				done = std::max( done, shared.m_first );
		}

		// but the run never came back here after those.
		const std::int32_t most = done_by( demo, at.m_last );

		if( most < next.m_used_to )
			set_used_to( next, most, track );
		else if( std::min( done, most ) > next.m_used_to )
			set_used_to( next, std::min( done, most ), none );
	}

	// the earliest time the run was there: one that is too early costs nothing, as only the next use that is gone counts.
	void follow_respawn( const replay_demo_t& demo, const vector_t& place, std::int32_t track,
	                     next_try_t& next ) noexcept {
		const near_ticks_t at = near_ticks( demo, place );

		set_used_to( next, at.m_first < 0 ? none : done_by( demo, at.m_first ), track );
	}

	bool waits_for( const replay_demo_t& demo, const use_t& use, const player_state_t& runner ) noexcept {
		return runner.m_grounded &&
		       was_near( demo.m_runner_moments, use.m_from, use.m_touch.m_first, runner.m_position, ready_reach );
	}

	std::int32_t need_ticks( const next_try_t& next, std::int32_t made ) noexcept {
		if( next.m_sign >= made )
			return need_tried;

		return next.m_tries < player_tries ? need_waited : need_rested;
	}

	// -- each server tick --

	void Replay::respawned( std::int32_t slot ) noexcept {
		// as the level starts, or a savestate is loaded, nobody died.
		if( slot == 1 - m_slot && m_last_tick >= 0 && recovers( ) )
			m_recovery.m_next.m_respawned = true;
	}

	void Replay::watch_uses( std::int32_t server_tick ) {
		next_try_t& next = m_recovery.m_next;

		if( !recovers( ) || m_demo.m_uses.empty( ) || !m_watched.m_known )
			return;

		if( next.m_respawned ) {
			next.m_respawned = false;
			follow_respawn( m_demo, m_watched.m_position, whole_tick( ), next );
			console_detail( "[p2sr] %s: the runner is back from a death, done with its things up to run tick %d\n",
			                m_name, next.m_used_to );
		}

		watch_next_use( server_tick );

		// how far are they?
		if( !m_watched.m_grounded || ( next.m_looked >= 0 && server_tick - next.m_looked < uses_every ) )
			return;

		const std::int32_t before = next.m_used_to;
		next.m_looked             = server_tick;
		follow_uses( m_demo, m_watched, whole_tick( ), next );

		if( next.m_used_to != before )
			console_detail( "[p2sr] %s: the runner is done with its things up to run tick %d, not %d (server tick %d)\n",
			                m_name, next.m_used_to, before, server_tick );
	}

	// do they touch what they use next? each time is another try.
	void Replay::watch_next_use( std::int32_t server_tick ) {
		next_try_t&        next  = m_recovery.m_next;
		const std::int32_t index = next_use( m_demo, next.m_used_to );
		const std::int32_t ran   = std::max( server_tick - m_track_tick, 1 );
		bool               now   = false;

		if( index < 0 )
			return;

		const std::int32_t landing = m_demo.m_uses[ static_cast< std::size_t >( index ) ].m_landing;

		for( std::size_t at = static_cast< std::size_t >( index ); at < m_demo.m_uses.size( ) && !now; ++at ) {
			const use_t& use = m_demo.m_uses[ at ];

			now = use.m_landing == landing && use.m_touch.m_made <= whole_tick( ) &&
			      touches( use.m_touch, next.m_touching, ran );
		}

		if( now && !next.m_touching ) {
			next.m_touched = true;
			next.m_sign    = whole_tick( );
			next.m_tries   = 0;
		}

		next.m_touching = now;
	}

	// -- is it there? --

	// one that can't be read counts as there: the partner never goes back for that.
	bool Replay::use_there( std::size_t index ) {
		const touch_t& touch = m_demo.m_uses[ index ].m_touch;

		switch( touch.m_kind ) {
		case thing_kind_t::portals:
		case thing_kind_t::bridge:
		case thing_kind_t::funnel:
			return pair_there( touch );

		// one it still keeps for them is as it was made.
		case thing_kind_t::gate: {
			const demos::gate_t& gate = touch.m_gates[ 0 ];
			std::int64_t         value{ };

			return still_kept( touch ) ||
			       !read_field( m_sources, m_use_live[ index ].m_index, field_name( gate.m_prop ), value ) ||
			       opens_with( gate, value );
		}
		case thing_kind_t::body: {
			const bool stays = touch.m_end < 0 || whole_tick( ) < touch.m_end;

			return m_fell != body_reason_t::none || still_kept( touch ) ||
			       ( stays && apart( m_player_at, touch.m_place ) <= hull_half );
		}
		case thing_kind_t::object: {
			server_entity_t found{ };

			return !m_sources.m_entity ||
			       ( read_entity( m_sources, our_object( touch.m_entity ), found ) && carriable( found.m_class ) );
		}
		}

		return true;
	}

	// its pair, or one that stands a little beside the run's.
	bool Replay::pair_there( const touch_t& touch ) {
		const demos::gate_t& entry = touch.m_gates[ 0 ];
		const demos::gate_t& exit  = touch.m_gates[ 1 ];
		vector_t             in{ };
		vector_t             out{ };

		if( !entry.m_name[ 0 ] || !exit.m_name[ 0 ] || portals_serve( m_slot, entry, exit ) )
			return true;

		return portals_shift( m_slot, entry, exit, in, out ) &&
		       std::max( apart( in, { } ), apart( out, { } ) ) <= portal_reach;
	}

	// a tie about it still holds the partner before the act that ends it, or will.
	bool Replay::still_kept( const touch_t& touch ) const noexcept {
		for( std::size_t index = 0; index < m_demo.m_ties.size( ); ++index ) {
			const tie_t&       tie   = m_demo.m_ties[ index ];
			const tie_state_t& state = m_tie_states[ index ];
			const bool         about = tie.m_touch.m_kind == touch.m_kind && tie.m_touch.m_first == touch.m_first;

			if( about && !state.m_touched && !state.m_over && whole_tick( ) <= last_held( tie ) )
				return true;
		}

		return false;
	}

	// the first one that is gone of a use and those that share its landing, of what the run had made by now; -1 none.
	std::int32_t Replay::gone_use( std::int32_t first ) {
		const std::int32_t landing = m_demo.m_uses[ static_cast< std::size_t >( first ) ].m_landing;

		for( std::size_t index = static_cast< std::size_t >( first ); index < m_demo.m_uses.size( ); ++index ) {
			const use_t& use = m_demo.m_uses[ index ];

			if( use.m_landing == landing && use.m_touch.m_made <= whole_tick( ) && !use_there( index ) )
				return static_cast< std::int32_t >( index );
		}

		return none;
	}

	// -- when it goes back for them --

	// it may leave its run here: it finishes the step it is in, but where it stands it may stand for good.
	bool Replay::can_leave( ) const noexcept {
		const std::int32_t tick = whole_tick( );

		if( m_ended || m_way.m_phase == way_phase_t::rests )
			return true;

		if( dead_at( m_demo, tick ) )
			return false;

		if( m_rate <= 0.0 )
			return on_ground_at( m_demo, tick );

		const bool acts    = std::any_of( m_demo.m_acts.begin( ), m_demo.m_acts.end( ), [ & ]( std::int32_t act ) {
            return act >= tick && act <= tick + act_ahead;
        } );
		const bool carries = std::any_of(
		    m_demo.m_held.begin( ), m_demo.m_held.end( ),
		    [ & ]( const partner_held_t& held ) { return held.m_from <= tick && tick <= held.m_to; } );

		return on_floor( m_demo, tick ) && !acts && !carries;
	}

	// they stand on it, or on or in what comes out of its pair.
	bool Replay::on_its_things( ) {
		const std::int32_t ground = handle_of( 2 - m_slot, touch_field( thing_kind_t::bridge ) );

		return ground == m_slot + 1 || ( ground >= 0 && from_pair( ground, m_slot ) ) || in_funnel( m_slot );
	}

	// the use they need another try with, once they have needed it for long enough; -1 for none.
	std::int32_t Replay::needed_use( std::int32_t server_tick ) {
		next_try_t&        next = m_recovery.m_next;
		const std::int32_t use  = next_use( m_demo, next.m_used_to );
		std::int32_t       gone = none;

		const bool waits = use >= 0 && m_watched.m_known &&
		                   waits_for( m_demo, m_demo.m_uses[ static_cast< std::size_t >( use ) ], m_watched );

		if( waits && !next.m_touching && !on_its_things( ) )
			gone = gone_use( use );

		if( gone < 0 ) {
			next.m_since = none;
			return none;
		}

		if( next.m_since < 0 )
			next.m_since = server_tick;

		const std::int32_t made = m_demo.m_uses[ static_cast< std::size_t >( gone ) ].m_touch.m_made;

		const bool long_enough = server_tick - next.m_since + 1 >= need_ticks( next, made );

		// a runner's robot hops and acts nearly all the time, so its step only says when it leaves, not since when they
		// need it.
		return long_enough && can_leave( ) ? use : none;
	}

	// the act of the run that made a thing of its: its shot of the first portal that isn't up now.
	std::int32_t Replay::made_by( const touch_t& touch ) {
		const bool of_pair = touch.m_kind == thing_kind_t::portals || touch.m_kind == thing_kind_t::bridge ||
		                     touch.m_kind == thing_kind_t::funnel;

		if( !of_pair )
			return touch.m_made;

		std::int32_t act = touch.m_made;

		for( const demos::gate_t& gate : touch.m_gates ) {
			if( own_portal_gone( gate ) )
				act = std::min( act, shot_act( m_demo, gate, gate.m_open ) );
		}

		return act;
	}

	// the tick it goes back to for a use: a little before what made all that is gone of it. -1 when it can't, as it died
	// in its run since.
	std::int32_t Replay::player_target( std::int32_t first ) {
		const std::int32_t landing = m_demo.m_uses[ static_cast< std::size_t >( first ) ].m_landing;
		std::int32_t       act     = ( std::numeric_limits< std::int32_t >::max )( );

		for( std::size_t index = static_cast< std::size_t >( first ); index < m_demo.m_uses.size( ); ++index ) {
			const use_t& use = m_demo.m_uses[ index ];

			if( use.m_landing == landing && use.m_touch.m_made <= whole_tick( ) && !use_there( index ) )
				act = std::min( act, made_by( use.m_touch ) );
		}

		// all of it is back.
		if( act > whole_tick( ) )
			return none;

		const std::int32_t target = find_target( whole_tick( ), act - use_lead );

		return target <= act ? target : none;
	}

	// false when the game refuses to hold it.
	bool Replay::go_for_player( std::int32_t server_tick, const vector_t& at ) {
		const std::int32_t use    = needed_use( server_tick );
		const std::int32_t target = use >= 0 ? player_target( use ) : none;

		// one it can't make again is asked for anew later.
		if( target < 0 ) {
			m_recovery.m_next.m_since = use >= 0 ? none : m_recovery.m_next.m_since;
			return true;
		}

		const touch_t& touch = m_demo.m_uses[ static_cast< std::size_t >( use ) ].m_touch;
		console_detail( "[p2sr] %s: goes back for the runner's next try with its %s at run tick %d, from track tick %d "
		                "for track tick %d (server tick %d)\n",
		                m_name, thing_kind_name( touch.m_kind ), touch.m_first, whole_tick( ), target, server_tick );

		// where it is now it comes back to, when they make it after all.
		m_way.m_left_tick = m_way.m_phase == way_phase_t::rests ? m_way.m_target : whole_tick( );
		m_way.m_left      = at;
		m_way.m_use       = use;
		m_way.m_target    = target;
		m_way.m_moves     = 0;
		m_way.m_to_rest   = false;

		++m_way_counts.m_set_off;
		++m_way_counts.m_for_player;
		m_recovery.m_next.m_since = none;
		m_blocked_link            = -1;
		m_placed_known            = false;

		if( m_fell == body_reason_t::none )
			hold_view( );

		m_way.m_left_view = m_idle_now;

		return begin_way( server_tick, at );
	}

	// -- they make it after all --

	bool Replay::made_it( ) {
		const touch_t& touch = m_demo.m_uses[ static_cast< std::size_t >( m_way.m_use ) ].m_touch;

		return m_recovery.m_next.m_used_to >= touch.m_first || gone_use( m_way.m_use ) < 0;
	}

	// it gets back to the place it left, and nothing of its run comes again. false when the game refuses that.
	bool Replay::turn_back( std::int32_t server_tick ) {
		console_detail( "[p2sr] %s: the runner makes it without it, so it goes back to track tick %d (server tick %d)\n",
		                m_name, m_way.m_left_tick, server_tick );

		m_way.m_use       = none;
		m_way.m_turned    = true;
		m_way.m_target    = m_way.m_left_tick;
		const bool unseen = m_way.m_phase == way_phase_t::unseen || m_way.m_phase == way_phase_t::waits;

		if( unseen )
			return arrive( server_tick );

		// it hasn't left yet, or is seen there already.
		if( m_way.m_phase == way_phase_t::fades_in ) {
			start_phase( way_phase_t::fades_out, server_tick );
			show( false );
		}

		return true;
	}

	// it is there again: one that rested rests on, else its run goes on from where it stood.
	void Replay::go_on( std::int32_t server_tick ) {
		if( m_fell != body_reason_t::none ) {
			m_way.m_turned  = false;
			m_way.m_to_rest = true;
			be_there( server_tick );
			return;
		}

		leave_way( );
		set_stand( body_reason_t::none, server_tick );
		m_asked  = -1.0;
		m_jumped = true;
	}

	// -- after its run's end --

	follow_t Replay::after_end( std::int32_t server_tick, const vector_t& at ) {
		// nobody watches the runner then: where they were is old by the time it does again.
		if( !recovers( ) ) {
			m_runner_before_known = false;
			return follow_t::none;
		}

		m_player_at = at;
		look_up_once( );
		watch_uses( server_tick );
		keep_tick( server_tick );

		return go_for_player( server_tick, at ) ? follow_t::none : fail( );
	}
}
