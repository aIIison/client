#include "partner_aside.h"

#include "replay.h"
#include "server/entities.h"

#include <algorithm>
#include <cmath>

// how the partner walks beside its path to a portal that was moved, and back
// (docs/recorded_partner.md, "Beside its path").
namespace p2sr::recorded_partner {
	namespace {
		// a way longer than this, in ticks, isn't looked at to its end.
		constexpr std::int32_t way_most{ 3600 };
		// a portal that moved less than this, in units, is where it was.
		constexpr float same_place{ 1.0f };

		// -- offsets and trips --

		bool displaced( const vector_t& off ) noexcept {
			return apart( off, { } ) > 0.0f;
		}

		// from one offset to another, by most at a time.
		vector_t toward( const vector_t& from, const vector_t& to, float most ) noexcept {
			const float away = apart( from, to );

			if( away <= most )
				return to;

			const float part = most / away;

			return { from.m_x + ( to.m_x - from.m_x ) * part, from.m_y + ( to.m_y - from.m_y ) * part,
			         from.m_z + ( to.m_z - from.m_z ) * part };
		}

		// the trip goes through a pair that isn't quite where the run's was.
		bool trip_moved( const trip_t& trip ) noexcept {
			return displaced( trip.m_in ) || displaced( trip.m_out );
		}

		// it is known where the body is last clear of the trip's entry.
		bool clear_known( const trip_t& trip ) noexcept {
			return trip.m_item && trip.m_item->m_clear >= 0;
		}

		// the step from a tick is the trip.
		bool goes_through( const trip_t& trip, const aside_step_t& step, std::int32_t tick ) noexcept {
			return !step.m_walks && trip.m_item && tick + 1 == trip.m_item->m_tick;
		}

		// the step from a tick is in a trip's portals, from where the body was last clear of
		// the entry's plane to where it is clear of the exit's: a sweep would hit what
		// they are on, however high ours stand.
		bool in_portals( const trip_t& trip, std::int32_t tick ) noexcept {
			return tick < trip.m_until || ( clear_known( trip ) && tick >= trip.m_item->m_clear );
		}

		// -- what a step beside the path meets --

		// the run fires a portal with the command of a tick.
		bool shoots( const replay_demo_t& demo, std::int32_t tick ) noexcept {
			const demos::demo_usercmd_t* now    = demos::usercmd_at( demo.m_commands, tick );
			const demos::demo_usercmd_t* before = demos::usercmd_at( demo.m_commands, tick - 1 );

			return now && ( now->m_command.m_buttons & ~( before ? before->m_command.m_buttons : 0u ) &
			                ( sdk::IN_ATTACK | sdk::IN_ATTACK2 ) ) != 0;
		}

		// what the partner walks on beside its path at a tick, the first of world.m_aside.
		bool ground_there( const replay_demo_t& demo, std::int32_t tick, const body_world_t& world ) noexcept {
			for( const body_item_t& item : demo.m_items ) {
				if( item.m_tick > tick )
					break;

				if( item.m_kind != body_item_kind_t::floor || item.m_until + max_step < tick )
					continue;

				// a moving part may only be there by then.
				const bool moving_part = item.m_carrier < 0 && item.m_gates[ 0 ] < 0;

				return moving_part || item.m_until < tick || missing( demo, item, tick, world ) == body_reason_t::none;
			}

			// or the world's floor.
			return rests_at( demo, tick ) || floor_below( demo, tick, floor_over, true, world );
		}

		// a step the partner takes from a tick, from one offset to the next.
		struct beside_t {
			std::int32_t m_tick;
			vector_t     m_off;
			aside_step_t m_step;
		};

		// nothing is in the way of one. on the path, and in a portal, it isn't asked
		// here. met is what blocks it.
		bool step_clear( const replay_demo_t& demo, const beside_t& move, const trip_t& trip, const body_world_t& world,
		                 std::int32_t* met = nullptr ) noexcept {
			const aside_step_t& step = move.m_step;
			const std::int32_t  tick = move.m_tick;

			if( !displaced( move.m_off ) && !displaced( step.m_off ) )
				return true;

			if( goes_through( trip, step, tick ) || ( !step.m_walks && in_portals( trip, tick ) ) )
				return true;

			const vector_t from = offset_by( place_at( demo, tick ), move.m_off );
			const vector_t to   = offset_by( place_at( demo, step.m_walks ? tick : tick + 1 ), step.m_off );

			return step_free( demo, tick + 1, from, to, world, met );
		}
	}

	// -- the next trip, and the next step --

	trip_t next_trip( const replay_demo_t& demo, std::int32_t tick, const body_world_t& world ) noexcept {
		trip_t trip{ };

		// the one ahead, and the end of the one behind.
		for( const body_item_t& item : demo.m_items ) {
			if( item.m_kind != body_item_kind_t::trip )
				continue;

			if( item.m_tick > tick ) {
				trip.m_item = &item;
				break;
			}

			trip.m_until = item.m_clear_after;
		}

		// how far are our portals beside the run's?
		trip.m_there = trip.m_item != nullptr;

		if( clear_known( trip ) && trip.m_item->m_gates[ 0 ] >= 0 && world.m_pair_shift )
			trip.m_there = world.m_pair_shift( world.m_context, entry_of( demo, *trip.m_item ),
			                                   exit_of( demo, *trip.m_item ), trip.m_in, trip.m_out );

		if( !trip.m_there )
			trip.m_in = trip.m_out = { };

		return trip;
	}

	aside_step_t aside_step( const replay_demo_t& demo, std::int32_t tick, const vector_t& off,
	                         const trip_t& trip ) noexcept {
		const body_item_t* item   = trip.m_item;
		const bool         ahead  = clear_known( trip );
		const bool         stands = item && tick == item->m_stand;

		// through the portal it comes out beside the other, unless it waits before it to get there.
		const bool waits = stands && apart( off, trip.m_in ) > 0.0f;

		if( item && tick + 1 == item->m_tick && !waits )
			return { trip.m_out, false };

		// in a portal it stays as far beside.
		const bool enters = ahead && tick >= item->m_clear && !stands;

		if( tick + 1 <= trip.m_until || enters )
			return { off, false };

		// else back to its path, but not so far that it can't be in place for its next act or the portal.
		vector_t   to  = toward( off, { }, walk_step );
		const auto act = std::upper_bound( demo.m_acts.begin( ), demo.m_acts.end( ), tick );

		if( ahead || act != demo.m_acts.end( ) ) {
			const bool         acts   = act != demo.m_acts.end( ) && ( !ahead || *act < item->m_clear );
			const std::int32_t at     = acts ? *act : item->m_clear;
			const vector_t     wanted = acts ? vector_t{ } : trip.m_in;
			const float        room   = walk_step * static_cast< float >( std::max( at - tick - 1, 0 ) );

			if( apart( to, wanted ) > room )
				to = toward( wanted, to, room );
		}

		// can it get there in one tick?
		if( apart( off, to ) <= walk_step + 0.01f )
			return { to, false };

		return { toward( off, to, walk_step ), on_ground_at( demo, tick ) && ( !item || tick <= item->m_stand ) };
	}

	// -- the whole way --

	namespace {
		// says what stops the way at a tick; false, for way_free to return.
		bool stopped( const replay_demo_t& demo, way_stop_t* stop, const char* why, std::int32_t tick,
		              const vector_t& off, std::int32_t met = -1 ) noexcept {
			if( stop )
				*stop = { tick, why, offset_by( place_at( demo, tick ), off ), met };

			return false;
		}
	}

	bool way_free( const replay_demo_t& demo, std::int32_t tick, vector_t off, const body_world_t& world,
	               way_stop_t* stop ) noexcept {
		body_world_t way = world;
		way.m_way_free   = true;

		trip_t trip  = next_trip( demo, tick, way );
		bool   moved = true;  // the next trip is
		bool   past  = false;

		for( std::int32_t steps = 0; steps < way_most; ++steps ) {
			// at the track's end, or back on its path after the trip?
			if( tick >= last_tick( demo ) )
				return true;

			const bool back = past && !displaced( off );

			if( back && ( !moved || on_ground_at( demo, tick ) ) )
				return true;

			// its next step.
			const aside_step_t step  = aside_step( demo, tick, off, trip );
			const bool         trips = goes_through( trip, step, tick );

			way.m_aside_tick = tick;
			way.m_aside[ 0 ] = off;
			way.m_aside[ 1 ] = step.m_off;

			// can it take it?
			if( trips && apart( off, trip.m_in ) >= sdk::portal_width )
				return stopped( demo, stop, "too far", tick, off );

			std::int32_t met = -1;

			if( !step_clear( demo, { tick, off, step }, trip, way, &met ) )
				return stopped( demo, stop, "blocked", tick, off, met );

			// a shot from beside its path would land elsewhere.
			const bool beside = displaced( off ) || displaced( step.m_off );

			if( beside && !step.m_walks && shoots( demo, tick + 1 ) )
				return stopped( demo, stop, "shot", tick, off );

			// it does.
			off = step.m_off;

			if( !step.m_walks )
				++tick;

			if( trips ) {
				past  = true;
				trip  = next_trip( demo, tick, way );
				moved = trip_moved( trip );
			}

			// has it something to stand on there? in front of a portal its floor may be at the other.
			if( !displaced( off ) || !on_ground_at( demo, tick ) )
				continue;

			if( tick <= trip.m_until || ( clear_known( trip ) && tick > trip.m_item->m_clear ) )
				continue;

			way.m_aside_tick = tick;
			way.m_aside[ 0 ] = off;

			if( !ground_there( demo, tick, way ) )
				return stopped( demo, stop, "floor", tick, off );
		}

		return stopped( demo, stop, "too long", tick, off );
	}

	// -- each server tick --

	namespace {
		// where the body goes beside its path on the tick after this one.
		void give_way( aside_state_t& state, body_world_t& world, std::int32_t tick, const vector_t& next ) noexcept {
			state.m_next       = next;
			world.m_aside_tick = tick;
			world.m_aside[ 0 ] = state.m_off;
			world.m_aside[ 1 ] = next;
			world.m_way_free   = state.m_free || state.m_through;
		}

		// the shifts its way was asked for hold until a portal really moves.
		void keep_shifts( aside_state_t& state, trip_t& trip ) noexcept {
			const bool same = trip.m_item == state.m_item && apart( trip.m_in, state.m_in ) <= same_place &&
			                  apart( trip.m_out, state.m_out ) <= same_place;

			if( !same ) {
				state.m_item  = trip.m_item;
				state.m_in    = trip.m_in;
				state.m_out   = trip.m_out;
				state.m_free  = false;
				state.m_asked = state.m_asked_at = -1;
			}

			trip.m_in  = state.m_in;
			trip.m_out = state.m_out;
		}

		// asks whether the way through a moved trip is free, once it would leave its path for it: once on
		// its way, and every ask_again ticks where it stands before the portal.
		void look_for_way( const replay_demo_t& demo, std::int32_t tick, std::int32_t server_tick, const trip_t& trip,
		                   aside_state_t& state, const body_world_t& world ) noexcept {
			const std::int32_t stand = trip.m_item->m_stand;
			const bool         wants = displaced( state.m_off ) || tick >= stand ||
			                   displaced( aside_step( demo, tick, state.m_off, trip ).m_off );

			if( !wants )
				return;

			const bool late  = state.m_asked_at != tick || server_tick - state.m_asked >= ask_again;
			const bool again = tick == stand && late;

			if( state.m_asked >= 0 && !again )
				return;

			state.m_asked    = server_tick;
			state.m_asked_at = tick;
			state.m_free     = way_free( demo, tick, state.m_off, world, &state.m_stop );
		}

		// the run's pair was there for a while by a tick.
		bool long_there( const replay_demo_t& demo, const body_item_t& item, std::int32_t tick ) noexcept {
			return std::max( entry_of( demo, item ).m_open, exit_of( demo, item ).m_open ) + outcome_late <= tick;
		}
	}

	body_step_t go_aside( const replay_demo_t& demo, std::int32_t tick, std::int32_t server_tick, aside_state_t& state,
	                      body_world_t& world ) noexcept {
		// is the next trip's pair a moved one?
		trip_t     trip  = next_trip( demo, tick, world );
		const bool moved = trip_moved( trip );

		if( moved )
			keep_shifts( state, trip );
		else {
			state.m_item = nullptr;
			state.m_free = false;
		}

		state.m_through = state.m_through && tick <= trip.m_until;
		give_way( state, world, tick, state.m_off );

		// is the way there free? else it stays on its path.
		if( moved && !state.m_free ) {
			look_for_way( demo, tick, server_tick, trip, state, world );

			if( !state.m_free )
				trip.m_in = trip.m_out = { };
		}

		const bool         gone = !trip.m_there || ( moved && !state.m_free );
		const aside_step_t step = aside_step( demo, tick, state.m_off, trip );

		// a pair that was there for a while in the run: it waits clear of the wall, not in it.
		const body_item_t* item  = trip.m_item;
		const bool         clear = item && tick == item->m_stand && item->m_stand == item->m_clear;
		const bool         waits = clear && gone && !step.m_walks;

		if( waits && long_there( demo, *item, tick ) )
			return { body_choice_t::stand, body_reason_t::portals };

		// can it take the step?
		give_way( state, world, tick, step.m_off );

		if( !step_clear( demo, { tick, state.m_off, step }, trip, world ) ) {
			give_way( state, world, tick, state.m_off );

			if( !on_ground_at( demo, tick ) )
				return { body_choice_t::release, body_reason_t::portals };

			// something came into its way since: it looks for another moment.
			state.m_free     = false;
			state.m_asked    = server_tick;
			state.m_asked_at = tick;

			return { body_choice_t::stand, body_reason_t::portals };
		}

		if( goes_through( trip, step, tick ) && state.m_free )
			state.m_through = true;

		if( step.m_walks )
			return { body_choice_t::stand, body_reason_t::aside };

		return { body_choice_t::go, body_reason_t::none };
	}
}
