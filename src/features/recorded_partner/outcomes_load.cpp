#include "outcomes.h"

#include "demo_files/demo_lag.h"
#include "demos/demos.h"
#include "falls.h"
#include "press_ticks.h"
#include "run_demo.h"
#include "text.h"

#include <algorithm>
#include <cstdlib>
#include <limits>
#include <utility>

// what the run's player did to the world, read from its demo: the floor buttons it stood on, the ones it
// used, the objects it took and let go of, and its portals.
namespace p2sr::recorded_partner {
	namespace {
		partner_outcome_t make_outcome( std::int32_t tick, outcome_kind_t kind, std::int32_t entity, const char* name,
		                                const vector_t& position ) {
			partner_outcome_t outcome{ };
			outcome.m_tick     = tick;
			outcome.m_kind     = kind;
			outcome.m_entity   = entity;
			outcome.m_position = position;
			copy_text( outcome.m_name, sizeof( outcome.m_name ), name );

			return outcome;
		}

		// a button's change as an outcome.
		partner_outcome_t button_outcome( const demos::press_change_t& change, outcome_kind_t kind ) {
			return make_outcome( change.m_tick, kind, change.m_entity, change.m_name, change.m_position );
		}

		// -- the floor buttons --

		// how near the player came to a floor button at its press: their middle, or what they held.
		float touch_distance( const replay_demo_t& demo, const demos::press_change_t& change, const path_t& at ) {
			float away = apart( raised( at.m_position, middle_height ), change.m_position );

			// a held ball or cube presses one too (Separation's ball button).
			for( const partner_held_t& held : demo.m_held ) {
				path_t object{ };

				if( held.m_from > change.m_tick || change.m_tick > held.m_to )
					continue;

				if( path_at( held.m_path, change.m_tick, object ) )
					away = std::min( away, apart( object.m_position, change.m_position ) );
			}

			return away;
		}

		// the other player was nearer to it (their moments; null: not known).
		bool other_nearer( const std::vector< demos::demo_moment_t >* other, const demos::press_change_t& change,
		                   float away ) noexcept {
			path_t theirs{ };

			if( !other || !path_at( *other, change.m_tick, theirs ) )
				return false;

			return apart( raised( theirs.m_position, middle_height ), change.m_position ) < away;
		}

		// the floor buttons it went onto and off: touched by it, or by what it
		// held, and not nearer to the other player.
		void touch_outcomes( const replay_demo_t& demo, const std::vector< demos::demo_moment_t >* other,
		                     std::vector< partner_outcome_t >& outcomes ) {
			std::vector< std::int32_t > pressed;  // the floor buttons down under it

			for( const demos::press_change_t& change : demo.m_presses ) {
				if( change.m_tick <= demo.m_run_start || change.m_kind != demos::press_kind_t::touch )
					continue;

				const auto down = std::find( pressed.begin( ), pressed.end( ), change.m_entity );

				// one of its own came up again.
				if( !change.m_down ) {
					if( down == pressed.end( ) )
						continue;

					pressed.erase( down );
					outcomes.push_back( button_outcome( change, outcome_kind_t::release ) );
					continue;
				}

				// one went down: was it under this player?
				path_t at{ };

				if( down != pressed.end( ) || !path_at( demo.m_moments, change.m_tick, at ) )
					continue;

				const float away = touch_distance( demo, change, at );

				if( away > touch_reach || other_nearer( other, change, away ) )
					continue;

				pressed.push_back( change.m_entity );
				outcomes.push_back( button_outcome( change, outcome_kind_t::press ) );
			}
		}

		// -- the buttons it used --

		// the tick of the player's use (a command pressing it that the one before didn't) that something changed
		// after: the nearest to the tick before, up to use_lead earlier; -1 for none.
		std::int32_t use_tick( const replay_demo_t& demo, std::int32_t changed ) noexcept {
			const auto    shown = demos::packet_showing( demo.m_packets, changed );
			std::int32_t  found{ -1 };
			std::uint32_t before{ };

			for( const demos::demo_usercmd_t& one : demo.m_commands ) {
				const bool pressed = ( one.m_command.m_buttons & ~before & sdk::IN_USE ) != 0;
				before             = one.m_command.m_buttons;

				// a guest's must have run by the packet that shows the change, whatever its own tick.
				const bool later = shown == demo.m_packets.end( ) ? one.m_tick > changed
				                                                  : one.m_command.m_number > shown->m_acknowledged;

				if( !pressed || later )
					continue;

				const std::int32_t ran = ran_on( demo, one );

				if( ran < changed - use_lead )
					continue;

				if( found < 0 || std::abs( ran - changed + 1 ) <= std::abs( found - changed + 1 ) )
					found = ran;
			}

			return found;
		}

		// the nearest button that went down after each use.
		void use_outcomes( const replay_demo_t& demo, std::vector< partner_outcome_t >& outcomes ) {
			struct used_t {
				std::int32_t m_use;
				float        m_away;
			};
			std::vector< partner_outcome_t > uses;
			std::vector< used_t >            used;  // the use of each, and how near it was

			for( const demos::press_change_t& change : demo.m_presses ) {
				if( change.m_tick <= demo.m_run_start || change.m_kind == demos::press_kind_t::touch || !change.m_down )
					continue;

				// did a use of this player's come before it?
				path_t             at{ };
				const std::int32_t use = use_tick( demo, change.m_tick );

				if( use < 0 || !path_at( demo.m_moments, use, at ) )
					continue;

				// and was it near enough?
				const vector_t eye  = raised( at.m_position, eye_height );
				const float    away = use_distance( demo.m_gates, use, eye, change.m_position );

				if( away > use_reach )
					continue;

				// one use is of one button: the nearest.
				const partner_outcome_t outcome = button_outcome( change, outcome_kind_t::use );

				const auto same = std::find_if( used.begin( ), used.end( ),
				                                [ use ]( const used_t& one ) { return one.m_use == use; } );

				if( same == used.end( ) ) {
					used.push_back( { use, away } );
					uses.push_back( outcome );
				}
				else if( away < same->m_away ) {
					same->m_away                                               = away;
					uses[ static_cast< std::size_t >( same - used.begin( ) ) ] = outcome;
				}
			}

			outcomes.insert( outcomes.end( ), uses.begin( ), uses.end( ) );
		}

		bool portal_up_at( const demos::gate_t& gate, std::int32_t tick ) noexcept {
			if( gate.m_kind != demos::gate_kind_t::portal || gate.m_open > tick )
				return false;

			return gate.m_close < 0 || gate.m_close > tick;
		}

		// -- the objects and its portals --

		// what it picked up and dropped.
		void hand_outcomes( const replay_demo_t& demo, std::vector< partner_outcome_t >& outcomes ) {
			for( const partner_held_t& held : demo.m_held ) {
				if( held.m_from <= demo.m_run_start || held.m_path.empty( ) )
					continue;

				outcomes.push_back( make_outcome( held.m_from, outcome_kind_t::pickup, held.m_entity, "",
				                                  held.m_path.front( ).m_position ) );

				// one held to the end isn't dropped.
				if( held.m_to != ( std::numeric_limits< std::int32_t >::max )( ) )
					outcomes.push_back( make_outcome( held.m_to, outcome_kind_t::drop, held.m_entity, "",
					                                  held.m_path.back( ).m_position ) );
			}
		}

		void portal_outcomes( const replay_demo_t& demo, std::vector< partner_outcome_t >& outcomes ) {
			const std::int32_t own = portal_owner( demo.m_robot );

			if( own == 0 )
				return;

			for( const demos::gate_t& gate : demo.m_gates ) {
				if( gate.m_kind != demos::gate_kind_t::portal || gate.m_owner != own ||
				    gate.m_open <= demo.m_run_start )
					continue;

				partner_outcome_t portal = make_outcome( gate.m_open, outcome_kind_t::portal, -1, gate.m_name,
				                                         gate.m_position );
				portal.m_portal          = gate.m_portal;
				portal.m_angles          = gate.m_angles;

				outcomes.push_back( portal );
			}
		}
	}

	float use_distance( const std::vector< demos::gate_t >& gates, std::int32_t tick, const vector_t& eye,
	                    const vector_t& target, const demos::gate_t** entry, const demos::gate_t** exit ) noexcept {
		float best = apart( eye, target );

		for( const demos::gate_t& near : gates ) {
			if( !portal_up_at( near, tick ) )
				continue;

			for( const demos::gate_t& far : gates ) {
				// the other one of the same pair.
				if( far.m_owner != near.m_owner || far.m_portal == near.m_portal || !portal_up_at( far, tick ) )
					continue;

				// from the eye to the one, and from the other to the target.
				const float away = apart( eye, near.m_position ) + apart( far.m_position, target );

				if( away >= best )
					continue;

				best = away;

				if( entry )
					*entry = &near;

				if( exit )
					*exit = &far;
			}
		}

		return best;
	}

	void outcomes_from( const replay_demo_t& demo, const std::vector< demos::demo_moment_t >* other,
	                    std::vector< partner_outcome_t >& outcomes ) {
		outcomes.clear( );
		touch_outcomes( demo, other, outcomes );
		use_outcomes( demo, outcomes );
		hand_outcomes( demo, outcomes );
		portal_outcomes( demo, outcomes );

		std::stable_sort( outcomes.begin( ), outcomes.end( ),
		                  []( const partner_outcome_t& left, const partner_outcome_t& right ) {
			                  return left.m_tick < right.m_tick;
		                  } );
	}

	bool share_outcomes( const std::uint8_t* other, std::size_t size, replay_demo_t& demo ) {
		if( !same_run( demos::last_server_tick( other, size ), demo.m_last_server ) )
			return false;

		// its positions on the server's clock, as the demo's own (to_run_clock).
		std::vector< demos::demo_moment_t >  moments;
		std::vector< demos::demo_usercmd_t > no_commands;
		demos::read_moments( other, size, moments );
		to_run_clock( no_commands, moments );

		// where it saw the objects go, for the falls.
		std::vector< demos::carried_t >      carried;
		std::vector< demos::taken_t >        taken;
		std::vector< demos::object_place_t > objects;
		demos::read_carried( other, size, carried, &taken, &objects );
		falls_from( demo.m_objects, objects, demo.m_falls );

		// this one is a guest's: the host's demo has the buttons' changes on every tick.
		if( !demo.m_packets.empty( ) ) {
			std::vector< demos::press_change_t > seen;
			demos::read_presses( other, size, seen );
			take_presses( demo, std::move( seen ) );
			demo.m_host_taken = std::move( taken );

			// and what the host picked up, which a guest's demo doesn't tell.
			taken_from( carried, demo.m_taken );
		}

		outcomes_from( demo, &moments, demo.m_outcomes );

		return true;
	}
}
