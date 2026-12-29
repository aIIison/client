#include "replay.h"

#include "console.h"
#include "live_read.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>

// what the partner did itself is gone from our game, and it stands for that (docs/recorded_partner.md, "Its own work
// undone"): a portal, a button that ran out, a cube it had put down.
namespace p2sr::recorded_partner {
	namespace {
		// a door opens at most this long after what opened it.
		constexpr std::int32_t opens_within{ 120 };

		// and how far ahead of the step it stands before the door can be: that asks for a whole jump.
		constexpr std::int32_t door_ahead{ 60 };

		// a run's object that still moved as its way ended went into something there.
		constexpr float lies_still{ 1.0f };

		// a button that comes up by itself at a tick, which the partner pressed at another: what it did ends by itself
		// too, so it counts only for what opened soon after the press, or shut soon after the button came up.
		struct timed_press_t {
			std::int32_t m_act;
			std::int32_t m_up;
		};

		bool moved_by( const timed_press_t& press, std::int32_t opened, std::int32_t shut ) noexcept {
			const bool opens = opened >= press.m_act - outcome_early && opened <= press.m_act + opens_within;
			const bool shuts = shut >= press.m_up - outcome_early && shut <= press.m_up + opens_within;

			return opens || shuts;
		}

		// a door it stands before is the press's. true when the run shows no door there.
		bool moves_door( const replay_demo_t& demo, std::int32_t stands_at, const timed_press_t& press ) noexcept {
			bool any = false;

			for( const body_item_t& item : demo.m_items ) {
				const bool ahead = item.m_until > stands_at && item.m_tick <= stands_at + door_ahead;

				if( item.m_kind != body_item_kind_t::gate || item.m_state < 0 || !ahead )
					continue;

				any = true;

				if( moved_by( press, state_of( demo, item ).m_tick, item.m_state_end ) )
					return true;
			}

			return !any;
		}

		// the same for a moving part, or the projector of a bridge or funnel. false when the run shows neither.
		bool moves_item( const replay_demo_t& demo, const body_item_t& item, const timed_press_t& press ) noexcept {
			if( item.m_state >= 0 )
				return moved_by( press, state_of( demo, item ).m_tick, item.m_state_end );

			if( item.m_carrier < 0 )
				return false;

			const demos::carrier_use_t& use       = demo.m_carriers[ static_cast< std::size_t >( item.m_carrier ) ];
			const demos::gate_t*        projector = gate_of( demo.m_gates, demos::gate_kind_t::projector, use.m_projector, use.m_tick );

			return projector && moved_by( press, projector->m_open, projector->m_close );
		}

		// the last tick its body asks about as it stands at one: the next, or the end of the jump it is to take there.
		std::int32_t asks_up_to( const replay_demo_t& demo, std::int32_t stands_at ) noexcept {
			for( const flight_t& flight : demo.m_flights ) {
				if( flight.m_takeoff == stands_at )
					return flight.m_landing < 0 ? last_tick( demo ) : flight.m_landing;
			}

			return stands_at + 1;
		}

		// what it waits for at a tick fell soon after an act of its at another: from a dropper with a button.
		bool gave_object( const replay_demo_t& demo, std::int32_t waits_at, std::int32_t act ) noexcept {
			for( const partner_held_t& held : demo.m_held ) {
				const partner_fall_t* fall = held.m_wait_at == waits_at ? fall_before( demo, held ) : nullptr;

				if( !fall )
					continue;

				const std::int32_t from = fall->m_path.front( ).m_tick;

				if( from >= act && from <= act + opens_within )
					return true;
			}

			return false;
		}

		bool came_to_rest( const partner_drop_t& drop ) noexcept {
			const std::size_t count = drop.m_path.size( );

			return count >= 2 &&
			       apart( drop.m_path[ count - 2 ].m_position, drop.m_path[ count - 1 ].m_position ) <= lies_still;
		}

		// it makes a press of its run again: from the group's first one that ran out, as it counts only together with that.
		redo_t redo_press( const replay_demo_t& demo, std::uint32_t button, std::int32_t pressed, std::int32_t stands_at,
		                   std::int32_t server_tick ) noexcept {
			for( const press_span_t& span : demo.m_press_spans ) {
				if( button == sdk::IN_USE && span.m_second == pressed && ran_out( demo, span, server_tick ) ) {
					pressed = span.m_first;
					break;
				}
			}

			const std::int32_t act = press_act( demo, button, pressed );

			return { stands_at, act, act - use_lead };
		}
	}

	bool ran_out( const replay_demo_t& demo, const press_span_t& span, std::int32_t server_tick ) noexcept {
		for( const partner_outcome_t& outcome : demo.m_outcomes ) {
			if( outcome.m_kind != outcome_kind_t::use || outcome.m_tick != span.m_first )
				continue;

			const std::int32_t since = std::max( outcome.m_landed, outcome.m_delivered );

			return since >= 0 && server_tick - since > span.m_lasts;
		}

		return false;
	}

	bool timed_for( const replay_demo_t& demo, const partner_outcome_t& outcome, std::int32_t tick ) noexcept {
		const bool         pressed = outcome.m_kind == outcome_kind_t::press || outcome.m_kind == outcome_kind_t::use;
		const std::int32_t up      = pressed ? came_up( demo.m_presses, outcome.m_entity, outcome.m_tick ) : none;

		if( up < 0 )
			return false;

		return std::any_of( demo.m_items.begin( ), demo.m_items.end( ), [ & ]( const body_item_t& item ) {
			return item.m_until > tick && item.m_tick <= tick + door_ahead && moves_item( demo, item, { outcome.m_tick, up } );
		} );
	}

	// what it put down for good at a tick isn't where it lay in the run: the number of that carry, -1 when nothing is
	// wrong with it. what the runner took since is theirs.
	std::int32_t Replay::undone_carry( const partner_outcome_t& outcome ) const {
		for( std::size_t index = 0; index < m_demo.m_held.size( ); ++index ) {
			const partner_held_t& held = m_demo.m_held[ index ];
			const partner_drop_t* drop = drop_of( m_demo, held );
			const bool            ends = drop && held.m_entity == outcome.m_entity && held.m_to == outcome.m_tick;

			if( !ends )
				continue;

			const bool stays = came_to_rest( *drop ) && drop->m_to <= whole_tick( ) && !taken_since( m_demo, held, whole_tick( ) );

			return stays && !theirs( held.m_entity ) && !rests_after( held, held ) ? static_cast< std::int32_t >( index )
			                                                                       : -1;
		}

		return -1;
	}

	bool taken_since( const replay_demo_t& demo, const partner_held_t& held, std::int32_t tick ) noexcept {
		for( const partner_held_t& later : demo.m_held ) {
			if( later.m_entity == held.m_entity && later.m_from > held.m_from && later.m_from <= tick )
				return true;
		}

		for( const demos::taken_t& taken : demo.m_taken ) {
			if( taken.m_entity == held.m_entity && taken.m_tick > held.m_from && taken.m_tick <= tick )
				return true;
		}

		return false;
	}

	// its body stands for something of our game's that no tie or link of the runner's is about.
	bool Replay::stands_alone( ) const noexcept {
		switch( m_stand ) {
		case body_reason_t::portals:
		case body_reason_t::door:
		case body_reason_t::floor:
		case body_reason_t::funnel:
		case body_reason_t::object:
			break;
		default:
			return false;
		}

		return m_fell == body_reason_t::none && m_blocked_link < 0;
	}

	// long enough. what it stood at a tie, a link or beside its path before that doesn't count.
	bool Replay::stood_alone( std::int32_t server_tick ) noexcept {
		std::int32_t& since = m_recovery.m_alone_since;

		if( !stands_alone( ) ) {
			since = none;
			return false;
		}

		if( since < 0 )
			since = server_tick;

		return server_tick - since + 1 >= cue_after;
	}

	stood_for_t Replay::stands_for( ) {
		if( m_stand == body_reason_t::door || m_stand == body_reason_t::object )
			return { };

		const body_world_t world = body_world( );
		const std::int32_t next  = whole_tick( ) + 1;
		const std::int32_t last  = asks_up_to( m_demo, next - 1 );

		for( const body_item_t& item : m_demo.m_items ) {
			if( item.m_until < next || item.m_tick > last || item.m_kind == body_item_kind_t::gate )
				continue;

			if( missing( m_demo, item, std::max( item.m_tick, next ), world ) != m_stand )
				continue;

			// it stands on them.
			if( item.m_on_runner )
				return { &item, false, true };

			const needed_pair_t  pair = pair_of( m_demo, item );
			const demos::gate_t* one  = pair.m_entry ? pair.m_entry : pair.m_exit;
			const bool           gone = one && !( pair.m_entry && pair.m_exit && pair_serves( *pair.m_entry, *pair.m_exit ) );
			const bool           own  = one && one->m_owner == portal_owner( m_demo.m_robot );

			return { &item, gone && own, gone && !own };
		}

		return { };
	}

	// a portal or a button's press that is to be done again. one that gives another cube takes the one before it away, so
	// not while the runner has any.
	bool Replay::may_redo( const partner_outcome_t& outcome, const stood_for_t& what ) {
		const std::int32_t now = whole_tick( );

		if( m_stand == body_reason_t::object ) {
			const bool runners = std::any_of( std::begin( m_recovery.m_runners ), std::end( m_recovery.m_runners ),
			                                  []( std::int32_t index ) { return index >= 0; } );

			return !runners && outcome.m_kind == outcome_kind_t::use && gave_object( m_demo, now, outcome.m_tick );
		}

		if( !lasted( m_demo, outcome, now ) || already_so( outcome ) )
			return false;

		if( outcome.m_kind == outcome_kind_t::portal )
			return true;

		// one that runs out does so in our game while it only waits for the runner.
		const timed_press_t press{ outcome.m_tick, came_up( m_demo.m_presses, outcome.m_entity, outcome.m_tick ) };

		if( press.m_up < 0 )
			return true;

		if( m_stand == body_reason_t::door )
			return moves_door( m_demo, now, press );

		return what.m_item && moves_item( m_demo, *what.m_item, press );
	}

	// it stands before a press of a group's, and one it made before that has run out (next_stop).
	bool Replay::ran_out_before( redo_t& redo ) const {
		if( m_rate > 0.0 || m_blocked_link >= 0 )
			return false;

		for( const press_span_t& span : m_demo.m_press_spans ) {
			if( span.m_block != whole_tick( ) || !ran_out( m_demo, span, m_last_tick ) )
				continue;

			redo = redo_press( m_demo, sdk::IN_USE, span.m_second, whole_tick( ), m_last_tick );

			return true;
		}

		return false;
	}

	// the last thing it did that the run still had here and our game hasn't. with none it is the runner's part, and it
	// waits, as it does for a pair of theirs.
	bool Replay::undone_work( std::int32_t server_tick, redo_t& redo ) {
		if( !stood_alone( server_tick ) || server_tick % uses_every != 0 )
			return false;

		const std::int32_t now   = whole_tick( );
		const std::int32_t first = first_floor( m_demo, now );
		const stood_for_t  what  = stands_for( );

		if( what.m_runners )
			return false;

		for( std::size_t index = m_demo.m_outcomes.size( ); index-- > 0; ) {
			const partner_outcome_t& outcome = m_demo.m_outcomes[ index ];
			const bool               portal  = outcome.m_kind == outcome_kind_t::portal;

			if( outcome.m_tick > now || outcome.m_tick < first || ( what.m_own_pair && !portal ) )
				continue;

			if( outcome.m_kind == outcome_kind_t::drop ) {
				const std::int32_t carry = undone_carry( outcome );

				if( carry < 0 )
					continue;

				// one that is still there somewhere is only carried the last way.
				const bool         there = in_no_hands( known_object( outcome.m_entity ) );
				const std::int32_t from  = there ? carry : first_carry( m_demo, carry, first );
				redo                     = redo_carry( m_demo.m_held[ static_cast< std::size_t >( from ) ] );
				redo.m_goal              = now;
				return true;
			}

			if( !may_redo( outcome, what ) )
				continue;

			const std::uint32_t button = portal ? shot_button( outcome.m_portal ) : sdk::IN_USE;
			redo                       = redo_press( m_demo, button, outcome.m_tick, now, server_tick );

			return true;
		}

		return false;
	}

	// why it still couldn't go on from where it stood. an object it lost it lacks until it has carried the next one.
	body_reason_t Replay::still_undone( ) {
		if( m_way.m_lost )
			return body_reason_t::object;

		for( const partner_held_t& held : m_demo.m_held ) {
			if( held.m_wait_at == m_way.m_redo_goal && !held.m_done && next_object( held ) < 0 )
				return body_reason_t::object;
		}

		return next_step( m_demo, m_way.m_redo_goal, body_world( ) ).m_reason;
	}

	// -- it goes back for either --

	// false when the game refuses to hold it.
	bool Replay::go_for_work( std::int32_t server_tick, const vector_t& at ) {
		redo_t     redo{ };
		const bool lost = lost_work( server_tick, redo );

		if( !lost && !ran_out_before( redo ) && !undone_work( server_tick, redo ) )
			return true;

		if( !can_leave( ) )
			return true;

		// it died in its run since: it can't do that again.
		if( find_target( whole_tick( ), redo.m_wanted ) > redo.m_act ) {
			m_recovery.m_lost = lost ? lost_object_t{ } : m_recovery.m_lost;
			return true;
		}

		m_way.m_use       = -1;
		m_way.m_moves     = 0;
		m_way.m_redo      = redo.m_wanted;
		m_way.m_redo_goal = redo.m_goal;
		m_way.m_lost      = lost;
		m_way.m_to_rest   = tries_at( m_recovery, redo.m_goal ) >= most_tries;
		m_way.m_target    = try_target( );
		m_way.m_missing   = still_undone( );

		console_detail( "[p2sr] %s: goes back for %s at run tick %d, from track tick %d for track tick %d (server tick "
		                "%d)\n",
		                m_name, lost ? "its lost object's pickup" : "its own work that is gone,", redo.m_act, whole_tick( ),
		                m_way.m_target, server_tick );

		m_blocked_link = -1;

		// nothing of its run would put it back there after that's end.
		m_recovery.m_off_end = m_ended;
		m_recovery.m_end_at  = at;

		m_placed_known = false;
		++m_way_counts.m_set_off;
		m_way_counts.m_tries += m_way.m_to_rest ? 0u : 1u;
		hold_view( );

		return begin_way( server_tick, at );
	}
}
