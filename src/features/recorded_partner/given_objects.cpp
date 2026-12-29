#include "given_objects.h"

#include "carried_objects.h"
#include "player_uses.h"
#include "run_demo.h"
#include "run_lookup.h"
#include "run_path.h"
#include "runner_way.h"
#include "vector_maths.h"

#include <algorithm>
#include <limits>

namespace p2sr::recorded_partner {
	// -- in the run --

	namespace {
		// a dropper lets its object go this many ticks after the press at most.
		constexpr std::int32_t drops_within{ 120 };

		// an object of the run's last fall out of a dropper before a tick; null for none.
		const partner_fall_t* dropped_before( const replay_demo_t& demo, std::int32_t entity, std::int32_t until ) noexcept {
			const partner_fall_t* last = nullptr;

			for( const partner_fall_t& fall : demo.m_falls ) {
				if( fall.m_entity == entity && !fall.m_lay && !fall.m_path.empty( ) && fall.m_path.front( ).m_tick < until )
					last = &fall;
			}

			return last;
		}

		// the partner's press that set it falling at a tick; -1 when it wasn't its.
		std::int32_t given_at( const replay_demo_t& demo, std::int32_t fell ) noexcept {
			// the last press before that, unless the runner was at another since. a dropper moves like a button too.
			const partner_outcome_t* press = nullptr;

			for( const partner_outcome_t& outcome : demo.m_outcomes ) {
				const bool presses = outcome.m_kind == outcome_kind_t::press || outcome.m_kind == outcome_kind_t::use;

				if( presses && outcome.m_tick <= fell && outcome.m_tick >= fell - drops_within )
					press = &outcome;
			}

			if( !press )
				return none;

			const bool theirs = std::any_of(
			    demo.m_presses.begin( ), demo.m_presses.end( ), [ & ]( const demos::press_change_t& change ) {
				    return change.m_down && change.m_entity != press->m_entity && change.m_tick > press->m_tick &&
				           change.m_tick <= fell &&
				           away_at( demo.m_runner_moments, change.m_tick, change.m_position ) <= ready_reach;
			    } );

			return theirs ? none : press->m_tick;
		}
	}

	void add_given( const replay_demo_t& demo, std::vector< touch_t >& touches ) {
		for( const demos::taken_t& taken : demo.m_taken ) {
			const auto same = [ & ]( const touch_t& touch ) {
				return touch.m_kind == thing_kind_t::object && touch.m_entity == taken.m_entity && touch.m_first <= taken.m_tick;
			};

			// out of the partner's hands, or taken before.
			if( std::any_of( touches.begin( ), touches.end( ), same ) )
				continue;

			const partner_fall_t* const fall = dropped_before( demo, taken.m_entity, taken.m_tick );

			if( !fall )
				continue;

			touch_t one{ };
			one.m_kind   = thing_kind_t::object;
			one.m_given  = true;
			one.m_first  = taken.m_tick;
			one.m_last   = taken.m_tick;
			one.m_made   = given_at( demo, fall->m_path.front( ).m_tick );
			one.m_timed  = fall->m_path.back( ).m_tick >= taken.m_tick - max_step;
			one.m_end    = one.m_timed ? taken.m_tick + 1 : none;
			one.m_entity = taken.m_entity;

			if( one.m_made >= 0 && runner_place( demo.m_runner_moments, taken.m_tick, one.m_place ) )
				touches.push_back( one );
		}
	}

	std::int32_t given_ended( const replay_demo_t& demo, const touch_t& touch ) noexcept {
		for( const demos::object_place_t& one : demo.m_objects ) {
			if( one.m_entity == touch.m_entity && one.m_event == demos::object_event_t::gone &&
			    one.m_place.m_tick > touch.m_first )
				return one.m_place.m_tick;
		}

		return ( std::numeric_limits< std::int32_t >::max )( );
	}

	// -- ours --

	void drop_given( const replay_demo_t& demo, std::int32_t entity, std::int32_t ours, next_try_t& next ) noexcept {
		for( const use_t& use : demo.m_uses ) {
			if( !use.m_touch.m_given || use.m_touch.m_entity != entity )
				continue;

			next.m_object = ours;
			next.m_given  = use.m_touch.m_made;
			next.m_gone   = false;
		}
	}

	bool not_caught( const touch_t& touch, std::int32_t track, const vector_t& place ) noexcept {
		return touch.m_timed && track > touch.m_first && apart( place, touch.m_place ) > own_reach;
	}

	void take_given( const replay_demo_t& demo, const player_state_t& runner, std::int32_t ours,
	                 next_try_t& next ) noexcept {
		if( ours == next.m_object )
			return;

		next.m_object = ours;
		next.m_given  = none;
		next.m_gone   = false;

		// where the run's was before it took it?
		for( const use_t& use : demo.m_uses ) {
			const touch_t& touch = use.m_touch;

			if( touch.m_given && was_near( demo.m_runner_moments, use.m_from, touch.m_first, runner.m_position, ready_reach ) )
				next.m_given = touch.m_made;
		}
	}
}
