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

		// a door it stands before opened from what the run did at a tick: one that opened long after that is another's
		// work. true when the run shows no door there.
		bool may_open( const replay_demo_t& demo, std::int32_t stands_at, std::int32_t act ) noexcept {
			bool any = false;

			for( const body_item_t& item : demo.m_items ) {
				const bool ahead = item.m_until > stands_at && item.m_tick <= stands_at + door_ahead;

				if( item.m_kind != body_item_kind_t::gate || item.m_state < 0 || !ahead )
					continue;

				const std::int32_t opened = state_of( demo, item ).m_tick;
				any                       = true;

				if( opened >= act - outcome_early && opened <= act + opens_within )
					return true;
			}

			return !any;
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

		return m_fell == body_reason_t::none && m_blocked_link < 0 && m_stood >= cue_after;
	}

	// a portal or a button's press that is to be done again. one that gives another cube takes the one before it away, so
	// not while the runner has any.
	bool Replay::may_redo( const partner_outcome_t& outcome ) {
		if( m_stand != body_reason_t::object )
			return lasted( m_demo, outcome, whole_tick( ) ) && !already_so( outcome );

		const bool runners = std::any_of( std::begin( m_recovery.m_runners ), std::end( m_recovery.m_runners ),
		                                  []( std::int32_t index ) { return index >= 0; } );

		return !runners && outcome.m_kind == outcome_kind_t::use && gave_object( m_demo, whole_tick( ), outcome.m_tick );
	}

	// the last thing it did that the run still had here and our game hasn't. with none it is the runner's part, and it
	// waits. after two goes it stands for as long as a rest before each.
	bool Replay::undone_work( std::int32_t server_tick, redo_t& redo ) {
		if( !stands_alone( ) || server_tick % uses_every != 0 )
			return false;

		const std::int32_t now = whole_tick( );

		if( tries_at( m_recovery, now ) >= tries_in_place && m_stood < rest_ticks )
			return false;

		const std::int32_t first = first_floor( m_demo, now );

		for( std::size_t index = m_demo.m_outcomes.size( ); index-- > 0; ) {
			const partner_outcome_t& outcome = m_demo.m_outcomes[ index ];

			if( outcome.m_tick > now || outcome.m_tick < first )
				continue;

			if( m_stand == body_reason_t::door && !may_open( m_demo, now, outcome.m_tick ) )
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

			if( !may_redo( outcome ) )
				continue;

			const bool          portal = outcome.m_kind == outcome_kind_t::portal;
			const std::uint32_t button = portal ? shot_button( outcome.m_portal ) : sdk::IN_USE;
			const std::int32_t  act    = press_act( m_demo, button, outcome.m_tick );
			redo                       = { now, act, act - use_lead };
			return true;
		}

		return false;
	}

	// -- it goes back for either --

	// false when the game refuses to hold it.
	bool Replay::go_for_work( std::int32_t server_tick, const vector_t& at ) {
		redo_t     redo{ };
		const bool lost = lost_work( server_tick, redo );

		if( !lost && !undone_work( server_tick, redo ) )
			return true;

		if( !can_leave( ) )
			return true;

		// it died in its run since: it can't do that again.
		const std::int32_t target = find_target( whole_tick( ), redo.m_wanted );

		if( target > redo.m_act ) {
			m_recovery.m_lost = lost ? lost_object_t{ } : m_recovery.m_lost;
			return true;
		}

		console_detail( "[p2sr] %s: goes back for %s at run tick %d, from track tick %d for track tick %d (server tick "
		                "%d)\n",
		                m_name, lost ? "its lost object's pickup" : "its own work that is gone,", redo.m_act, whole_tick( ),
		                target, server_tick );

		m_way.m_use       = -1;
		m_way.m_target    = target;
		m_way.m_moves     = 0;
		m_way.m_to_rest   = false;
		m_way.m_redo      = redo.m_wanted;
		m_way.m_redo_goal = redo.m_goal;
		m_blocked_link    = -1;

		// nothing of its run would put it back there after that's end.
		m_recovery.m_off_end = m_ended;
		m_recovery.m_end_at  = at;

		m_placed_known = false;
		++m_way_counts.m_set_off;
		++m_way_counts.m_tries;
		hold_view( );

		return begin_way( server_tick, at );
	}
}
