#pragma once

// a run and a game made here for the partner's body.

#include "demo_files/demo_robot_track.h"
#include "recorded_partner/partner_body.h"
#include "recorded_partner/partner_links.h"
#include "recorded_partner/replay.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <tuple>
#include <vector>

namespace p2sr::tests {
	using demos::gate_kind_t;
	using recorded_partner::apart;
	using recorded_partner::body_entities_t;
	using recorded_partner::body_reason_t;
	using recorded_partner::body_world_t;
	using recorded_partner::build_body;
	using recorded_partner::floor_over;
	using recorded_partner::floor_under;
	using recorded_partner::portal_zone;
	using recorded_partner::replay_demo_t;
	using recorded_partner::step_blocked;

	inline constexpr std::int32_t runner_entity{ 1 };
	inline constexpr std::int32_t partner_entity{ 2 };
	inline constexpr std::int32_t door_entity{ 40 };
	inline constexpr std::int32_t bridge_entity{ 50 };

	// ---- a run ----------------------------------------------------------------------

	// orange plays the partner (its portals are player 2's), blue the runner.
	struct body_run_t {
		replay_demo_t        m_demo;
		demos::robot_track_t m_partner;
		demos::robot_track_t m_runner;

		body_run_t( ) {
			m_demo.m_robot     = robot_t::orange;
			m_demo.m_run_start = 0;
			m_partner.m_robot  = robot_t::orange;
			m_runner.m_robot   = robot_t::blue;
			m_partner.m_grounds.push_back( { 0, 0 } );
		}

		// the partner along x at 4 units a tick, at height, from the last moment on.
		void walk( std::int32_t last, float height = 0.0f ) {
			for( std::int32_t tick = m_demo.m_moments.empty( ) ? 0 : m_demo.m_moments.back( ).m_tick + 1; tick <= last;
			     ++tick )
				m_demo.m_moments.push_back(
				    { tick, { static_cast< float >( tick ) * 4.0f, 0.0f, height }, { }, { }, 0u, 0u, tick } );
		}

		// the runner at a place from a tick on, to the track's end.
		void runner_at( std::int32_t from, const vector_t& place ) {
			for( std::int32_t tick = from; tick <= m_demo.m_moments.back( ).m_tick; ++tick )
				m_runner.m_moments.push_back( { tick, place, { }, false } );
		}

		void gate( const char* name, gate_kind_t kind, std::int32_t open, std::int32_t close, const vector_t& at,
		           std::int32_t owner = 0, std::int32_t entity = 0 ) {
			demos::gate_t one{ };
			copy_text( one.m_name, sizeof( one.m_name ), name );
			one.m_kind     = kind;
			one.m_open     = open;
			one.m_close    = close;
			one.m_position = at;
			one.m_owner    = owner;
			one.m_entity   = entity;
			m_demo.m_gates.push_back( one );
		}

		// a door at a place and the ticks its animation changed, to 2 (shut),
		// 1 (open) and 2 again. its gate is the wrong way round, as an airlock's is.
		void door( const vector_t& at, std::int32_t shut, std::int32_t open, std::int32_t shut_again ) {
			gate( "airlock-door1", gate_kind_t::door, shut, open, at );
			std::int64_t value{ 2 };

			for( const std::int32_t tick : { shut, open, shut_again } ) {
				demos::gate_change_t change{ };
				change.m_tick  = tick;
				change.m_kind  = gate_kind_t::door;
				change.m_prop  = demos::gate_prop_t::sequence;
				change.m_value = value;
				copy_text( change.m_name, sizeof( change.m_name ), "airlock-door1-panel_1" );
				m_demo.m_gate_changes.push_back( change );
				value = 3 - value;
			}
		}

		// the partner in the air from its jump after tick 20 to its landing on
		// ground at 40. the packet after shows it.
		void jump( std::int32_t ground = 0 ) {
			walk( 20 );
			walk( 39, 40.0f );
			walk( 60 );
			m_partner.m_grounds.push_back( { 22, -1 } );
			m_partner.m_grounds.push_back( { 41, ground } );
		}

		void build( ) {
			build_body( m_demo, m_partner, &m_runner );
		}
	};

	// ---- a game ---------------------------------------------------------------------

	// what the rules are told, and what they asked.
	struct body_game_t {
		bool         m_floor{ true };
		float        m_floor_solid{ 1e6f };  // a hull this wide starts in what stands on the floor
		float        m_floor_missed{ };      // one this narrow is beside it
		float        m_floor_rise{ };        // how much deeper it has to be looked for
		float        m_floor_depth{ };       // how far it was
		std::int32_t m_floor_entity{ -1 };
		bool         m_pair{ true };
		std::int32_t m_pair_until{ 1000 };  // only one placed before this tick
		bool         m_carrier{ true };
		bool         m_gate{ true };
		std::int32_t m_gate_age{ 1000 };
		bool         m_portal{ };
		std::int32_t m_in_way{ -1 };    // the entity a sweep of the body hits
		std::int32_t m_inside{ -1 };    // the one it starts in
		float        m_way_to{ 1e6f };  // m_in_way is only in the way of steps from before here
		float        m_way_from{ };     // and from here on

		std::int32_t m_owner{ };        // the pair asked about
		vector_t     m_runner_mins{ };  // the body against the runner, and how far it went
		float        m_runner_moved{ };
		vector_t     m_mins{ };
		vector_t     m_maxs{ };
		int          m_sweeps{ };
		int          m_floors{ };

		std::int32_t    m_runner{ runner_entity };
		std::int32_t    m_bridge{ bridge_entity };
		std::int32_t    m_door{ door_entity };
		body_entities_t m_door_entities{ &m_door, 1 };

		// a sweep down for the floor: what a hull of this width finds under the partner.
		void sweep_floor( const vector_t& from, const vector_t& to, const vector_t& maxs, std::int32_t skip,
		                  sweep_t& out ) {
			++m_floors;
			m_floor_depth     = from.m_z - to.m_z;
			out.m_entity      = m_floor_entity;
			out.m_start_solid = maxs.m_x >= m_floor_solid;
			out.m_hit         = out.m_start_solid || ( m_floor && maxs.m_x > m_floor_missed && skip == partner_entity &&
                                               m_floor_depth >= floor_over + floor_under + m_floor_rise );
		}

		static bool sweep( void* context, const vector_t& from, const vector_t& to, const vector_t& mins,
		                   const vector_t& maxs, const std::int32_t* only, std::size_t count, std::int32_t skip,
		                   sweep_t& out ) {
			body_game_t& game = *static_cast< body_game_t* >( context );

			// a sweep against anything is the one for the floor.
			if( !only ) {
				game.sweep_floor( from, to, maxs, skip, out );
				return true;
			}

			// note the hull the rules asked with.
			if( only[ 0 ] == runner_entity ) {
				game.m_runner_mins  = mins;
				game.m_runner_moved = apart( from, to );
			}

			// one against doors and bridges.
			else {
				++game.m_sweeps;
				game.m_mins = mins;
				game.m_maxs = maxs;
			}

			// hit what the test put inside the body or in its way, when it is swept.
			const std::int32_t* end = only + count;

			out.m_start_solid = std::find( only, end, game.m_inside ) != end;
			out.m_hit         = out.m_start_solid ||
			            ( from.m_x >= game.m_way_from && from.m_x < game.m_way_to &&
			              std::find( only, end, game.m_in_way ) != end );

			return true;
		}

		static bool pair_serves( void* context, const demos::gate_t& entry, const demos::gate_t& exit ) {
			body_game_t& game = *static_cast< body_game_t* >( context );
			game.m_owner      = entry.m_owner == exit.m_owner ? entry.m_owner : 0;

			return game.m_pair && exit.m_open < game.m_pair_until;
		}

		static bool carrier_serves( void* context, const demos::carrier_use_t&, std::int32_t ) {
			return static_cast< body_game_t* >( context )->m_carrier;
		}

		static bool gate_open( void* context, const demos::gate_change_t& state, std::int32_t age ) {
			body_game_t& game = *static_cast< body_game_t* >( context );
			return game.m_gate && state.m_value == 1 && game.m_gate_age >= age;
		}

		static bool portal_near( void* context, const vector_t&, float reach ) {
			return static_cast< body_game_t* >( context )->m_portal && reach == portal_zone;
		}

		body_world_t world( ) {
			body_world_t world{ };
			world.m_context         = this;
			world.m_sweep           = sweep;
			world.m_pair_serves     = pair_serves;
			world.m_carrier_serves  = carrier_serves;
			world.m_gate_open       = gate_open;
			world.m_portal_near     = portal_near;
			world.m_runner.m_known  = true;
			world.m_runner_entity   = m_runner;
			world.m_players_collide = true;
			world.m_bridges         = { &m_bridge, 1 };
			world.m_gate_entities   = &m_door_entities;

			return world;
		}
	};

	inline body_reason_t step( const body_run_t& run, std::int32_t tick, body_game_t& game ) {
		return step_blocked( run.m_demo, tick, game.world( ) );
	}

	// a jump through a pair of owner's portals, the later one placed at a tick.
	inline body_run_t jump_through( std::int32_t owner, std::int32_t placed ) {
		body_run_t run;
		run.jump( );

		for( std::size_t index = 31; index < run.m_demo.m_moments.size( ); ++index )
			run.m_demo.m_moments[ index ].m_position.m_y = 2000.0f;

		run.gate( "one", gate_kind_t::portal, 5, -1, { 120.0f, 0.0f, 54.0f }, owner );
		run.gate( "two", gate_kind_t::portal, placed, -1, { 124.0f, 2000.0f, 54.0f }, owner );
		run.runner_at( 0, { 500.0f, 0.0f, 0.0f } );
		run.build( );

		return run;
	}

	// a jump onto a bridge out of the runner's pair (its later portal placed
	// at a tick), or straight from its projector, switched on at a tick.
	inline body_run_t jump_onto( std::int32_t source, std::int32_t made ) {
		body_run_t run;
		run.jump( bridge_entity );

		if( source >= 0 ) {
			run.gate( "one", gate_kind_t::portal, 5, -1, { }, 1, source );
			run.gate( "two", gate_kind_t::portal, made, -1, { }, 1, source + 1 );
		}
		else if( made >= 0 )
			run.gate( "projector", gate_kind_t::projector, made, -1, { }, 0, 61 );

		run.m_demo.m_carriers.push_back(
		    { 40, -1, partner_entity, demos::carrier_kind_t::bridge, bridge_entity, 61, source } );
		run.runner_at( 0, { 500.0f, 0.0f, 0.0f } );
		run.build( );

		return run;
	}

	// a jump onto a plate, a brush on a part of a moving part that is set going
	// at a tick and stops at 38.
	inline body_run_t jump_onto_plate( std::int32_t moves ) {
		body_run_t run;
		run.jump( 99 );
		run.m_partner.m_parents = { { 99, 98 }, { 98, 97 } };

		// the plate hangs on 98, on 97: another part moves at 5, its own from then to 38.
		for( const auto& [ tick, value, entity ] :
		     { std::tuple{ 5, 1, 96 }, std::tuple{ moves, 1, 97 }, std::tuple{ 38, 0, 97 } } ) {
			demos::gate_change_t change{ };
			change.m_tick   = tick;
			change.m_kind   = gate_kind_t::mover;
			change.m_prop   = demos::gate_prop_t::movement;
			change.m_value  = value;
			change.m_entity = entity;
			run.m_demo.m_gate_changes.push_back( change );
		}

		run.runner_at( 0, { 500.0f, 0.0f, 0.0f } );
		run.build( );

		return run;
	}
}
