#include "replay.h"

#include "console.h"
#include "live_read.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <string>
#include <vector>

// a partner that fell gets up and tries again (docs/recorded_partner.md, "Recoveries"): when it sets off, the tick of
// its run it goes back to, and how often.
namespace p2sr::recorded_partner {
	needed_pair_t pair_of( const replay_demo_t& demo, const body_item_t& item ) noexcept {
		if( item.m_kind == body_item_kind_t::gate )
			return { };

		// it goes through them, or stands on what is seen through them.
		if( item.m_gates[ 0 ] >= 0 )
			return { &entry_of( demo, item ), item.m_gates[ 1 ] >= 0 ? &exit_of( demo, item ) : nullptr };

		if( item.m_carrier < 0 )
			return { };

		// a bridge or funnel comes out of one of them.
		const demos::carrier_use_t& use = demo.m_carriers[ static_cast< std::size_t >( item.m_carrier ) ];

		if( use.m_source < 0 )
			return { };

		const demos::gate_t* out = gate_of( demo.m_gates, demos::gate_kind_t::portal, use.m_source, use.m_tick );

		return { out ? paired( demo.m_gates, *out, use.m_tick ) : nullptr, out };
	}

	// -- a death its run has --

	std::int32_t respawn_after( const replay_demo_t& demo, std::int32_t death ) noexcept {
		const std::vector< demos::demo_moment_t >& moments = demo.m_moments;

		auto from = std::lower_bound(
		    moments.begin( ), moments.end( ), death,
		    []( const demos::demo_moment_t& one, std::int32_t wanted ) { return one.m_tick < wanted; } );

		// the first step from there on that no body walks.
		for( ; from != moments.end( ) && from + 1 != moments.end( ); ++from ) {
			if( ( from + 1 )->m_tick > death + respawn_most )
				break;

			if( !drawn_step( *from, *( from + 1 ) ) )
				return ( from + 1 )->m_tick;
		}

		return death;
	}

	// it holds the object on this tick, picked up before it.
	bool carries( const partner_held_t& held, std::int32_t tick ) noexcept {
		return held.m_from < tick && tick < held.m_to;
	}

	bool dead_at( const replay_demo_t& demo, std::int32_t tick ) noexcept {
		return std::any_of( demo.m_deaths.begin( ), demo.m_deaths.end( ), [ & ]( std::int32_t death ) {
			return death <= tick && tick < respawn_after( demo, death );
		} );
	}

	std::int32_t first_floor( const replay_demo_t& demo, std::int32_t goal ) noexcept {
		std::int32_t from = demo.m_run_start;

		for( const std::int32_t death : demo.m_deaths ) {
			if( death <= goal )
				from = std::max( from, respawn_after( demo, death ) );
		}

		for( std::int32_t tick = from; tick <= goal; ++tick ) {
			if( on_floor( demo, tick ) )
				return tick;
		}

		return std::min( from, goal );
	}

	// -- when it sets off --

	namespace {
		// not for one that is in its way.
		bool isnt_there( body_reason_t missing ) noexcept {
			return missing == body_reason_t::portals || missing == body_reason_t::door ||
			       missing == body_reason_t::floor || missing == body_reason_t::funnel;
		}

		// the runner is where the run's was before a tick, and not from there on.
		bool on_the_way( const replay_demo_t& demo, std::int32_t tick, const player_state_t& runner ) noexcept {
			const std::vector< demos::track_moment_t >& moments = demo.m_runner_moments;

			if( !runner.m_known || moments.empty( ) )
				return false;

			const std::int32_t first = std::max( demo.m_run_start, moments.front( ).m_tick );

			return was_near( moments, first, tick - 1, runner.m_position, ready_reach ) &&
			       !was_near( moments, tick, moments.back( ).m_tick, runner.m_position, ready_reach );
		}
	}

	bool Replay::recover( std::int32_t server_tick, const player_state_t& player ) {
		own_fall_t& own = m_recovery.m_fall;

		// nobody asks meanwhile whether the runner still waits for a thing.
		m_recovery.m_next.m_since = none;

		// what it fell for, to tell once it can't go on any more whether that changed.
		if( !own.m_looked ) {
			own.m_missing = still_missing( );
			own.m_looked  = true;
		}

		// a late one's thing is still to come: how long it lies there counts from when they are as far.
		if( waits_for_runner( server_tick ) ) {
			own.m_since       = -1;
			own.m_still_since = -1;
			return true;
		}

		return !lies_still( server_tick, player ) || set_off( server_tick, player.m_position );
	}

	// it lies there for something a runner who is still on their way brings: getting up wouldn't, and once it is there
	// the jump may be taken up again. not when a thing of its own is gone, or one they need first: only it can make that.
	bool Replay::waits_for_runner( std::int32_t server_tick ) {
		const body_reason_t missing = still_missing( );
		const bool          brings  = isnt_there( missing ) && on_the_way( m_demo, fell_at( ), m_watched );
		const bool          waits   = brings && !own_part_gone( ) && missed_use( next_use( m_demo, m_recovery.m_next.m_used_to ) ) < 0;

		if( waits && !m_recovery.m_fall.m_waits )
			console_detail( "[p2sr] %s: stays down at track tick %d (server tick %d): the runner is still to bring what "
			                "is missing (%s)\n",
			                m_name, fell_at( ), server_tick, body_reason_name( missing ) );

		m_recovery.m_fall.m_waits = waits;

		return waits;
	}

	// something it did itself up to its fall is undone, or a timed button of its own moved what its next step needs.
	bool Replay::own_part_gone( ) {
		const std::int32_t now = fell_at( );

		return std::any_of( m_demo.m_outcomes.begin( ), m_demo.m_outcomes.end( ), [ & ]( const partner_outcome_t& outcome ) {
			return outcome.m_tick <= now &&
			       ( ( lasted( m_demo, outcome, now ) && !already_so( outcome ) ) || undone_carry( outcome ) >= 0 ||
			         timed_for( m_demo, outcome, now ) );
		} );
	}

	// long enough to be seen to miss, and not on a lift on its way; or what it fell into never lets it rest.
	bool Replay::lies_still( std::int32_t server_tick, const player_state_t& player ) noexcept {
		own_fall_t& own   = m_recovery.m_fall;
		const bool  still = player.m_grounded && apart( player.m_velocity, { } ) < standing_speed &&
		                   std::fabs( own.m_body.m_rise ) < lies_rise;

		// after a savestate's load both count from here.
		if( own.m_since < 0 )
			own.m_since = server_tick;

		if( !still )
			own.m_still_since = -1;
		else if( own.m_still_since < 0 )
			own.m_still_since = server_tick;

		if( server_tick - own.m_since >= fall_most )
			return true;

		return still && server_tick - own.m_still_since + 1 >= settle_ticks;
	}

	bool Replay::set_off( std::int32_t server_tick, const vector_t& at ) {
		const std::int32_t tries = tries_at( m_recovery, fell_at( ) );
		m_way.m_to_rest          = tries >= most_tries;
		m_way.m_target           = try_target( );

		m_way.m_use    = none;
		m_way.m_turned = false;

		console_detail( "[p2sr] %s: gets up after its fall at track tick %d, for track tick %d (server tick %d), %d "
		                "tries before it\n",
		                m_name, fell_at( ), m_way.m_target, server_tick, tries );

		++m_way_counts.m_set_off;

		if( !m_way.m_to_rest )
			++m_way_counts.m_tries;

		return begin_way( server_tick, at );
	}

	// what it holds stays here, unless its run holds it at its target too.
	void Replay::leave_object( ) {
		const std::int32_t index = handle_of( m_slot + 1, touch_field( thing_kind_t::object ) );

		if( index < 0 || !m_sources.m_run )
			return;

		for( const partner_held_t& held : m_demo.m_held ) {
			if( carries( held, m_way.m_target ) && holds_ours( m_slot, held.m_entity ) )
				return;
		}

		partner_outcome_t drop{ };
		std::string       command;
		drop.m_kind = outcome_kind_t::drop;

		if( !deliver_command( drop, m_slot, nullptr, { }, command ) )
			return;

		m_sources.m_run( m_sources.m_context, command.c_str( ) );
		m_recovery.m_let_go = index;
	}

	// back where it left with nothing done, at a tick of its run, it takes up again what it put down there, unless the
	// runner took it since.
	void Replay::take_up_object( std::int32_t tick, const vector_t& place, const vector_t& view ) {
		const std::int32_t index = m_recovery.m_let_go;
		m_recovery.m_let_go      = -1;

		if( !in_no_hands( index ) || runner_had( index ) || !m_sources.m_move || !m_sources.m_run )
			return;

		for( partner_held_t& held : m_demo.m_held ) {
			if( !carries( held, tick ) || held.m_done )
				continue;

			// in front of its eye.
			const vector_t    still{ };
			const vector_t    forward = forward_of( view );
			const vector_t    eye     = offset_by( place, { 0.0f, 0.0f, eye_height } );
			const vector_t    at      = offset_by( eye, forward, held_distance );
			server_entity_t   found{ };
			partner_outcome_t pickup{ };
			std::string       command;
			pickup.m_kind     = outcome_kind_t::pickup;
			pickup.m_entity   = held.m_entity;
			pickup.m_position = at;

			if( !read_entity( m_sources, index, found ) ||
			    !m_sources.m_move( m_sources.m_context, index, &at, nullptr, &still ) ||
			    !deliver_command( pickup, m_slot, found.m_class, at, command ) )
				return;

			held.m_ours = index;
			m_sources.m_run( m_sources.m_context, command.c_str( ) );
			return;
		}
	}

	// a savestate made on its way has the object on the floor, and its run in the middle of the carry.
	void Replay::take_up_after_load( ) {
		vector_t view{ };

		if( m_recovery.m_let_go < 0 ||
		    !view_at( m_demo.m_commands, m_demo.m_moments, std::max( m_demo.m_lag, 0 ), whole_tick( ), view ) )
			return;

		take_up_object( whole_tick( ), offset_by( place_at( m_demo, whole_tick( ) ), m_aside.m_off ), view );
	}

	// -- its tries --

	std::int32_t& tries_at( recovery_t& recovery, std::int32_t tick ) noexcept {
		for( std::size_t index = 0; index < recovery.m_goal_count; ++index ) {
			goal_tries_t& goal = recovery.m_goals[ index ];

			if( std::abs( goal.m_tick - tick ) <= goal_reach )
				return goal.m_tries;
		}

		if( recovery.m_goal_count == most_goals )
			return recovery.m_goals[ most_goals - 1 ].m_tries;

		goal_tries_t& added = recovery.m_goals[ recovery.m_goal_count++ ];
		added               = { tick, 0 };

		return added.m_tries;
	}

	// it got past all it fell at: the next fall is another one. not while its object is lost again.
	void Replay::end_tries( std::int32_t tick ) noexcept {
		if( redoing( tick - goal_reach ) || m_recovery.m_lost.m_held >= 0 )
			return;

		m_recovery.m_goal_count = 0;
		m_recovery.m_unrested   = false;
	}

	bool Replay::rest_over( std::int32_t server_tick ) {
		if( server_tick - m_way.m_since >= rest_ticks || portal_came( ) )
			return true;

		const body_reason_t missing = still_missing( );

		// at a door they wait for too, a runner who walks by changes nothing.
		if( m_way.m_redo >= 0 && missing == body_reason_t::runner )
			return false;

		return missing != m_way.m_missing;
	}

	namespace {
		// a portal is up that wasn't, or stood elsewhere.
		bool came( bool up, const vector_t& at, bool was_up, const vector_t& was_at ) noexcept {
			constexpr float same_place{ 1.0f };

			return up && ( !was_up || apart( at, was_at ) > same_place );
		}
	}

	// a portal of either player's was placed since its rest began.
	bool Replay::portal_came( ) {
		for( std::int32_t slot = 0; slot < 2; ++slot ) {
			const live_pair_t  now = live_pair( slot );
			const live_pair_t& was = m_way.m_portals[ slot ];

			if( came( now.m_has_first, now.m_first, was.m_has_first, was.m_first ) ||
			    came( now.m_has_second, now.m_second, was.m_has_second, was.m_second ) )
				return true;
		}

		return false;
	}

	// why it still couldn't take the step it fell on, or stood before.
	body_reason_t Replay::still_missing( ) {
		if( m_way.m_redo >= 0 )
			return still_undone( );

		const std::int32_t  tick   = fell_at( );
		const body_world_t  world  = body_world( );
		const body_reason_t reason = step_blocked( m_demo, tick + 1, world );

		if( reason != body_reason_t::none || floor_there( m_demo, tick, world ) )
			return reason;

		return rests_at( m_demo, tick ) ? body_reason_t::funnel : body_reason_t::floor;
	}

	// -- where it goes back to --

	// the first tries go where it can last go on from; two more each one act of its own further back, in case that
	// wants doing again. then it rests at the first place. for its own work that place is before the act it does again.
	std::int32_t Replay::try_target( ) {
		const bool         work    = m_way.m_redo >= 0;
		const std::int32_t goal    = work ? whole_tick( ) : fell_at( );
		const std::int32_t tries   = tries_at( m_recovery, work ? m_way.m_redo_goal : goal );
		std::int32_t       target  = find_target( goal, work ? m_way.m_redo : goal );
		std::int32_t       further = tries < most_tries ? tries + 1 - tries_in_place : 0;

		const std::vector< partner_outcome_t >& list = m_demo.m_outcomes;

		for( std::size_t index = list.size( ); index-- > 0 && further > 0; ) {
			const std::int32_t before = list[ index ].m_tick - use_lead;

			if( before >= target )
				continue;

			target = find_target( goal, before );
			--further;
		}

		return target;
	}

	// from a wanted tick back to one it can go on from up to the goal: with its own portals up, or still to shoot, also
	// those it keeps for the runner.
	std::int32_t Replay::find_target( std::int32_t goal, std::int32_t wanted ) {
		return find_target( goal, wanted, first_floor( m_demo, goal ) );
	}

	std::int32_t Replay::find_target( std::int32_t goal, std::int32_t wanted, std::int32_t first ) {
		const body_world_t world  = body_world( );
		std::int32_t       target = floor_before( wanted, first, world );

		// each of its portals moves it once at most.
		for( std::size_t moves = 0; moves < m_demo.m_gates.size( ); ++moves ) {
			const std::int32_t needed = own_pair_made( target, goal );
			const std::int32_t kept   = kept_pair_made( target );
			const std::int32_t made   = needed < 0 || ( kept >= 0 && kept < needed ) ? kept : needed;

			if( made < 0 || target <= first )
				break;

			target = floor_before( std::min( made, target - 1 ), first, world );
		}

		return target;
	}

	namespace {
		// it has jumped off already: a packet shows it on the floor for up to max_step ticks more.
		bool jumped( const replay_demo_t& demo, std::int32_t tick ) noexcept {
			for( std::int32_t at = tick; at <= tick + max_step; ++at ) {
				if( !on_ground_at( demo, at ) || trips_on( demo, at ) )
					return at > tick;

				if( place_at( demo, at ).m_z <= place_at( demo, at - 1 ).m_z )
					return false;
			}

			return false;
		}
	}

	namespace {
		// its feet at a place are in the world: the run's stood in a portal's hole, which is closed without the pair.
		bool in_wall( const vector_t& place, const body_world_t& world ) noexcept {
			const vector_t mins{ -body_half, -body_half, feet_lift };
			const vector_t maxs{ body_half, body_half, floor_over };
			sweep_t        hit{ };

			// the world is entity 0.
			return world.m_sweep( world.m_context, place, place, mins, maxs, nullptr, 0, -1, hit ) && hit.m_start_solid &&
			       hit.m_entity == 0;
		}

		// something is under it there, which isn't gone with a pair.
		bool has_ground( const replay_demo_t& demo, std::int32_t tick, const body_world_t& world ) noexcept {
			const vector_t place = place_at( demo, tick );

			if( world.m_portal_near( world.m_context, place, portal_zone ) )
				return true;

			return !in_wall( place, world ) && floor_below( demo, tick, floor_over, true, world );
		}
	}

	// the last tick it can stand on in our game now, and not in the middle of a carry whose object it hasn't got, nor in
	// a portal: where it only grazes the floor between two trips nothing holds it.
	std::int32_t Replay::floor_before( std::int32_t wanted, std::int32_t first, const body_world_t& world ) const {
		for( std::int32_t tick = wanted; tick > first; --tick ) {
			if( trips_on( m_demo, tick ) || trips_on( m_demo, tick + 1 ) || jumped( m_demo, tick ) )
				continue;

			if( on_floor( m_demo, tick ) && !misses_object( tick ) && floor_there( m_demo, tick, world ) &&
			    has_ground( m_demo, tick, world ) )
				return tick;
		}

		return first;
	}

	namespace {
		// what it is to take may not lie there any more: it waits for that on the last floor before.
		bool about_to_take( const partner_held_t& held, std::int32_t tick ) noexcept {
			return held.m_wait_at >= 0 && held.m_wait_at < tick && tick <= held.m_from;
		}
	}

	bool Replay::misses_object( std::int32_t tick ) const {
		return std::any_of( m_demo.m_held.begin( ), m_demo.m_held.end( ), [ & ]( const partner_held_t& held ) {
			return ( about_to_take( held, tick ) || carries( held, tick ) ) && !holds_ours( m_slot, held.m_entity );
		} );
	}

	// when it began to shoot the first of its own portals that its way from a tick to the goal needs, made before
	// that tick and gone since; none when there is none. the runner's don't count: it can't make those.
	std::int32_t Replay::own_pair_made( std::int32_t from, std::int32_t goal ) {
		std::int32_t earliest = none;

		for( const body_item_t& item : m_demo.m_items ) {
			// the step it fell on is the one after the goal.
			if( item.m_until <= from || item.m_tick > goal + 1 )
				continue;

			const needed_pair_t pair = pair_of( m_demo, item );

			if( pair.m_entry && pair.m_exit && pair_serves( *pair.m_entry, *pair.m_exit ) )
				continue;

			for( const demos::gate_t* gate : { pair.m_entry, pair.m_exit } ) {
				if( !gate || gate->m_open >= from || !own_portal_gone( *gate ) )
					continue;

				const std::int32_t shot = shot_act( m_demo, *gate, gate->m_open );
				earliest                = earliest < 0 ? shot : std::min( earliest, shot );
			}
		}

		return earliest;
	}

	// the same for the pairs it stands for from a tick on, which the runner hasn't used yet: gone and not made again, it
	// would keep nothing for them, for good.
	std::int32_t Replay::kept_pair_made( std::int32_t from ) {
		std::int32_t earliest = none;

		for( std::size_t index = 0; index < m_demo.m_ties.size( ); ++index ) {
			const tie_t& tie = m_demo.m_ties[ index ];

			const bool keeps = tie.m_kind == tie_kind_t::keep && tie.m_touch.m_made >= 0 && last_held( tie ) >= from;

			if( !keeps || m_tie_states[ index ].m_touched || tie.m_touch.m_first <= m_recovery.m_next.m_used_to )
				continue;

			for( const demos::gate_t& gate : tie.m_touch.m_gates ) {
				if( gate.m_open >= from || !own_portal_gone( gate ) )
					continue;

				const std::int32_t shot = shot_act( m_demo, gate, gate.m_open );
				earliest                = earliest < 0 ? shot : std::min( earliest, shot );
			}
		}

		return earliest;
	}

	bool Replay::own_portal_gone( const demos::gate_t& gate ) {
		if( gate.m_owner != portal_owner( m_demo.m_robot ) || ( gate.m_portal != 1 && gate.m_portal != 2 ) )
			return false;

		server_entity_t found{ };

		return !live_own_portal( gate.m_portal, found ) || !found.m_placed || !serves( gate, found.m_position );
	}
}
