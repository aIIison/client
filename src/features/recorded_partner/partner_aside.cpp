#include "partner_aside.h"

#include "replay.h"

#include <algorithm>
#include <cmath>

// docs/recorded_partner.md, "Beside its path".
namespace p2sr::recorded_partner {
	namespace {
		// a way longer than this, in ticks, isn't looked at to its end.
		constexpr std::int32_t way_most{ 3600 };
		// a portal that moved less than this, in units, is where it was.
		constexpr float same_place{ 1.0f };

		bool is_off( const vector_t& off ) noexcept {
			return apart( off, { } ) > 0.0f;
		}

		vector_t toward( const vector_t& from, const vector_t& to, float most ) noexcept {
			const float away = apart( from, to );

			if( away <= most )
				return to;

			const float part = most / away;

			return { from.m_x + ( to.m_x - from.m_x ) * part, from.m_y + ( to.m_y - from.m_y ) * part,
			         from.m_z + ( to.m_z - from.m_z ) * part };
		}

		std::int32_t last_tick( const replay_demo_t& demo ) noexcept {
			return static_cast< std::int32_t >( demo.m_on_ground.size( ) ) - 1;
		}

		bool on_ground( const replay_demo_t& demo, std::int32_t tick ) noexcept {
			return tick >= 0 && tick <= last_tick( demo ) && demo.m_on_ground[ static_cast< std::size_t >( tick ) ];
		}

		bool shoots( const replay_demo_t& demo, std::int32_t tick ) noexcept {
			const demos::demo_usercmd_t* now    = demos::usercmd_at( demo.m_commands, tick );
			const demos::demo_usercmd_t* before = demos::usercmd_at( demo.m_commands, tick - 1 );

			return now && ( now->m_command.m_buttons & ~( before ? before->m_command.m_buttons : 0u ) &
			                ( button_attack | button_attack2 ) ) != 0;
		}

		// the step from a tick is in a trip's portals, from where the body was last clear of
		// the entry's plane to where it is clear of the exit's: a sweep would hit what
		// they are on, however high ours stand.
		bool in_portals( const trip_t& trip, std::int32_t tick ) noexcept {
			return tick < trip.m_until || ( trip.m_item && trip.m_item->m_clear >= 0 && tick >= trip.m_item->m_clear );
		}

		// what the partner walks on beside its path at a tick, the first of world.m_aside.
		// a moving part may only be there by then.
		bool ground_there( const replay_demo_t& demo, std::int32_t tick, const body_world_t& world ) noexcept {
			for( const body_item_t& item : demo.m_items ) {
				if( item.m_tick > tick )
					break;

				if( item.m_kind == body_item_kind_t::floor && item.m_until + max_step >= tick )
					return ( item.m_carrier < 0 && item.m_gates[ 0 ] < 0 ) || item.m_until < tick ||
					       missing( demo, item, tick, world ) == body_reason_t::none;
			}

			return rests_at( demo, tick ) || floor_below( demo, tick, floor_over, true, world );
		}
	}

	trip_t next_trip( const replay_demo_t& demo, std::int32_t tick, const body_world_t& world ) noexcept {
		trip_t trip{ };

		for( const body_item_t& item : demo.m_items ) {
			if( item.m_kind != body_item_kind_t::trip )
				continue;

			if( item.m_tick > tick ) {
				trip.m_item = &item;
				break;
			}

			trip.m_until = item.m_clear_after;
		}

		trip.m_there = trip.m_item != nullptr;

		if( trip.m_item && trip.m_item->m_gates[ 0 ] >= 0 && trip.m_item->m_clear >= 0 && world.m_pair_shift )
			trip.m_there = world.m_pair_shift(
			    world.m_context, demo.m_gates[ static_cast< std::size_t >( trip.m_item->m_gates[ 0 ] ) ],
			    demo.m_gates[ static_cast< std::size_t >( trip.m_item->m_gates[ 1 ] ) ], trip.m_in, trip.m_out );

		if( !trip.m_there )
			trip.m_in = trip.m_out = { };

		return trip;
	}

	aside_step_t aside_step( const replay_demo_t& demo, std::int32_t tick, const vector_t& off,
	                         const trip_t& trip ) noexcept {
		const body_item_t* item   = trip.m_item;
		const bool         stands = item && tick == item->m_stand;

		if( item && tick + 1 == item->m_tick && !( stands && apart( off, trip.m_in ) > 0.0f ) )
			return { trip.m_out, false };

		if( tick + 1 <= trip.m_until || ( item && item->m_clear >= 0 && tick >= item->m_clear && !stands ) )
			return { off, false };

		vector_t   to  = toward( off, { }, walk_step );
		const auto act = std::upper_bound( demo.m_acts.begin( ), demo.m_acts.end( ), tick );
		const bool in  = item && item->m_clear >= 0;

		if( in || act != demo.m_acts.end( ) ) {
			const bool         acts   = act != demo.m_acts.end( ) && ( !in || *act < item->m_clear );
			const std::int32_t at     = acts ? *act : item->m_clear;
			const vector_t     wanted = acts ? vector_t{ } : trip.m_in;
			const float        room   = walk_step * static_cast< float >( std::max( at - tick - 1, 0 ) );

			if( apart( to, wanted ) > room )
				to = toward( wanted, to, room );
		}

		if( apart( off, to ) <= walk_step + 0.01f )
			return { to, false };

		return { toward( off, to, walk_step ), on_ground( demo, tick ) && ( !item || tick <= item->m_stand ) };
	}

	bool way_free( const replay_demo_t& demo, std::int32_t tick, vector_t off, const body_world_t& world,
	               way_stop_t* stop ) noexcept {
		body_world_t way = world;
		way.m_way_free   = true;

		trip_t       trip  = next_trip( demo, tick, way );
		bool         moved = true;  // the next trip is
		bool         past  = false;
		std::int32_t met   = -1;
		const auto   stops = [ & ]( const char* why ) {
            if( stop )
                *stop = { tick, why, offset_by( place_at( demo, tick ), off ), met };
            return false;
		};

		for( std::int32_t steps = 0; steps < way_most; ++steps ) {
			if( tick >= last_tick( demo ) || ( past && !is_off( off ) && ( !moved || on_ground( demo, tick ) ) ) )
				return true;

			const aside_step_t step  = aside_step( demo, tick, off, trip );
			const bool         trips = !step.m_walks && trip.m_item && tick + 1 == trip.m_item->m_tick;

			way.m_aside_tick = tick;
			way.m_aside[ 0 ] = off;
			way.m_aside[ 1 ] = step.m_off;

			const bool beside = is_off( off ) || is_off( step.m_off );

			if( trips && apart( off, trip.m_in ) >= portal_width )
				return stops( "too far" );

			met = -1;

			if( beside && !trips && ( step.m_walks || !in_portals( trip, tick ) ) &&
			    !step_free( demo, tick + 1, offset_by( place_at( demo, tick ), off ),
			                offset_by( place_at( demo, step.m_walks ? tick : tick + 1 ), step.m_off ), way, &met ) )
				return stops( "blocked" );

			met = -1;

			if( beside && !step.m_walks && shoots( demo, tick + 1 ) )
				return stops( "shot" );

			off = step.m_off;

			if( !step.m_walks )
				++tick;

			if( trips ) {
				past  = true;
				trip  = next_trip( demo, tick, way );
				moved = is_off( trip.m_in ) || is_off( trip.m_out );
			}

			// in front of a portal its floor may be at the other.
			if( !is_off( off ) || !on_ground( demo, tick ) || tick <= trip.m_until ||
			    ( trip.m_item && trip.m_item->m_clear >= 0 && tick > trip.m_item->m_clear ) )
				continue;

			way.m_aside_tick = tick;
			way.m_aside[ 0 ] = off;

			if( !ground_there( demo, tick, way ) )
				return stops( "floor" );
		}

		return stops( "too long" );
	}

	namespace {
		// where the body goes beside its path on the tick after this one.
		void give_way( aside_state_t& state, body_world_t& world, std::int32_t tick, const vector_t& next ) noexcept {
			state.m_next       = next;
			world.m_aside_tick = tick;
			world.m_aside[ 0 ] = state.m_off;
			world.m_aside[ 1 ] = next;
			world.m_way_free   = state.m_free || state.m_through;
		}
	}

	body_step_t go_aside( const replay_demo_t& demo, std::int32_t tick, std::int32_t server_tick, aside_state_t& state,
	                      body_world_t& world ) noexcept {
		trip_t     trip  = next_trip( demo, tick, world );
		const bool moved = is_off( trip.m_in ) || is_off( trip.m_out );

		if( !moved ) {
			state.m_item = nullptr;
			state.m_free = false;
		} else {
			if( trip.m_item != state.m_item || apart( trip.m_in, state.m_in ) > same_place ||
			    apart( trip.m_out, state.m_out ) > same_place ) {
				state.m_item  = trip.m_item;
				state.m_in    = trip.m_in;
				state.m_out   = trip.m_out;
				state.m_free  = false;
				state.m_asked = state.m_asked_at = -1;
			}

			trip.m_in  = state.m_in;
			trip.m_out = state.m_out;
		}

		state.m_through = state.m_through && tick <= trip.m_until;

		const bool stands = trip.m_item && tick == trip.m_item->m_stand;
		give_way( state, world, tick, state.m_off );

		if( moved && !state.m_free ) {
			const bool wants = is_off( state.m_off ) || tick >= trip.m_item->m_stand ||
			                   is_off( aside_step( demo, tick, state.m_off, trip ).m_off );

			if( wants && ( state.m_asked < 0 ||
			               ( stands && ( state.m_asked_at != tick || server_tick - state.m_asked >= ask_again ) ) ) ) {
				state.m_asked    = server_tick;
				state.m_asked_at = tick;
				state.m_free     = way_free( demo, tick, state.m_off, world, &state.m_stop );
			}

			if( !state.m_free )
				trip.m_in = trip.m_out = { };
		}

		const bool there = trip.m_there && ( !moved || state.m_free );

		const aside_step_t step  = aside_step( demo, tick, state.m_off, trip );
		const bool         trips = !step.m_walks && trip.m_item && tick + 1 == trip.m_item->m_tick;

		if( stands && !there && !step.m_walks && trip.m_item->m_stand == trip.m_item->m_clear ) {
			// it was there for a while in the run: it waits clear of the wall, not in it.
			const std::int32_t open =
			    std::max( demo.m_gates[ static_cast< std::size_t >( trip.m_item->m_gates[ 0 ] ) ].m_open,
			              demo.m_gates[ static_cast< std::size_t >( trip.m_item->m_gates[ 1 ] ) ].m_open );

			if( open + outcome_late <= tick )
				return { body_choice_t::stand, body_reason_t::portals };
		}

		give_way( state, world, tick, step.m_off );

		if( ( is_off( state.m_off ) || is_off( step.m_off ) ) && !trips &&
		    ( step.m_walks || !in_portals( trip, tick ) ) &&
		    !step_free( demo, tick + 1, offset_by( place_at( demo, tick ), state.m_off ),
		                offset_by( place_at( demo, step.m_walks ? tick : tick + 1 ), step.m_off ), world ) ) {
			give_way( state, world, tick, state.m_off );

			if( !on_ground( demo, tick ) )
				return { body_choice_t::release, body_reason_t::portals };

			// something came into its way since: it looks for another moment.
			state.m_free     = false;
			state.m_asked    = server_tick;
			state.m_asked_at = tick;
			return { body_choice_t::stand, body_reason_t::portals };
		}

		if( trips && state.m_free )
			state.m_through = true;

		return { step.m_walks ? body_choice_t::stand : body_choice_t::go,
		         step.m_walks ? body_reason_t::aside : body_reason_t::none };
	}
}
