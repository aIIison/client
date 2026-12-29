#pragma once

// a run whose player uses what the partner made, and its game, for the partner that goes back for them.

#include "partner_gates_support.h"
#include "recorded_partner/partner_relations.h"
#include "recorded_partner/player_uses.h"
#include "test_partner_run.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace p2sr::tests {
	using recorded_partner::find_uses;
	using recorded_partner::follow_t;
	using recorded_partner::touch_t;
	using recorded_partner::way_phase_t;

	// ---- the run ------------------------------------------------------------------

	// the partner walks a unit a tick from 600 to 1499. its pair stands from 660 on, and it takes the first portal away
	// at 780. the runner goes through at 700, lands at 730 and walks on.
	inline constexpr std::int32_t run_end{ 1500 };
	inline constexpr std::int32_t first_up{ 650 };
	inline constexpr std::int32_t second_up{ 660 };
	inline constexpr std::int32_t trip_tick{ 700 };
	inline constexpr std::int32_t lands_on{ 730 };
	inline constexpr std::int32_t taken_down{ 780 };

	inline constexpr vector_t before_it{ 0.0f, 1000.0f, 0.0f };
	inline constexpr vector_t entry_at{ 0.0f, 500.0f, 0.0f };
	inline constexpr vector_t exit_at{ 1000.0f, 500.0f, 0.0f };
	inline constexpr vector_t behind_it{ 1400.0f, 1000.0f, 0.0f };
	inline constexpr vector_t elsewhere{ 3000.0f, 3000.0f, 0.0f };
	inline constexpr vector_t taken_to{ 3000.0f, 500.0f, 0.0f };

	inline vector_t runner_place( std::int32_t tick ) {
		if( tick < trip_tick )
			return before_it;

		if( tick < lands_on ) {
			const float into = static_cast< float >( tick - trip_tick ) / static_cast< float >( lands_on - trip_tick );

			return { exit_at.m_x + 400.0f * into, exit_at.m_y + 500.0f * into, 300.0f * into * ( 1.0f - into ) };
		}

		return { behind_it.m_x + static_cast< float >( tick - lands_on ), behind_it.m_y, 0.0f };
	}

	inline player_state_t standing( const vector_t& place ) {
		player_state_t player{ };
		player.m_known    = true;
		player.m_grounded = true;
		player.m_position = place;

		return player;
	}

	inline gate_t portal( const char* name, std::int32_t number, std::int32_t open, std::int32_t close, const vector_t& at ) {
		gate_t made   = gate( name, gate_kind_t::portal, open, close, at, 1 );
		made.m_portal = number;

		return made;
	}

	// what the runner touched, of a kind: the partner's pair unless told otherwise.
	inline touch_t touch_of( thing_kind_t kind, std::int32_t made = second_up, std::int32_t first = trip_tick ) {
		touch_t touch      = tie_at( kind, taken_down - 1, made ).m_touch;
		touch.m_first      = first;
		touch.m_last       = first + 1;
		touch.m_end        = taken_down;
		touch.m_gates[ 0 ] = portal( "one", 1, first_up, taken_down, entry_at );
		touch.m_gates[ 1 ] = portal( "two", 2, second_up, -1, exit_at );

		return touch;
	}

	inline std::vector< bool > stands_in_run( ) {
		std::vector< bool > stands( static_cast< std::size_t >( run_end ), true );
		std::fill( stands.begin( ) + trip_tick, stands.begin( ) + lands_on, false );

		return stands;
	}

	inline replay_demo_t try_run( const touch_t& touch, bool keeps ) {
		replay_demo_t demo = walking_run( );
		demo.m_robot       = robot_t::blue;

		for( std::int32_t tick = 700; tick < run_end; ++tick ) {
			demos::demo_usercmd_t command = demo.m_commands.back( );
			demos::demo_moment_t  moment  = demo.m_moments.back( );
			command.m_tick                = tick;
			moment.m_tick                 = tick;
			moment.m_position.m_x         = static_cast< float >( tick - 600 );
			demo.m_commands.push_back( command );
			demo.m_moments.push_back( moment );
		}

		for( std::int32_t tick = 600; tick < run_end; ++tick )
			demo.m_runner_moments.push_back( { tick, runner_place( tick ), { }, false } );

		demo.m_on_ground.assign( static_cast< std::size_t >( run_end ), true );
		demo.m_acts  = { first_up - 6, second_up - 6, taken_down - 6 };
		demo.m_gates = { touch.m_gates[ 0 ], touch.m_gates[ 1 ],
		                 portal( "one", 1, taken_down, -1, taken_to ) };
		find_uses( demo, { touch }, stands_in_run( ) );

		if( !keeps )
			return demo;

		tie_t tie   = tie_at( touch.m_kind, taken_down - 1, touch.m_made );
		tie.m_touch = touch;
		demo.m_ties = { tie };

		return demo;
	}

	// ---- and its game --------------------------------------------------------------

	// our server's tick with the partner on time at one of its run.
	constexpr std::int32_t on_run( std::int32_t tick ) {
		return tick + 400;
	}

	inline constexpr std::int32_t light_bridge{ 12 };

	struct try_rig_t : hold_rig_t {
		std::int32_t m_now{ 999 };  // the last tick played
		std::int32_t m_ends{ };
		std::int32_t m_turns{ };  // how often it set off for the runner
		bool         m_shoots{ true };
		bool         m_failed{ };
		std::int32_t m_was_at{ 600 };
		double       m_blocks_from{ -1.0 };  // a light bridge is in its way for three ticks of its track from there
		bool         m_flies{ };             // the game has it in the air
		float        m_falls{ };             // how deep it falls

		explicit try_rig_t( bool keeps, thing_kind_t kind = thing_kind_t::portals )
		    : try_rig_t( try_run( touch_of( kind ), keeps ) ) {
		}

		explicit try_rig_t( replay_demo_t demo ) : hold_rig_t( std::move( demo ), true, true ) {
			portal_world( *this, { 0.0f, 9000.0f, 0.0f }, { 1000.0f, 9000.0f, 0.0f }, true );
			m_entities[ 22 ].m_placed = false;
			m_entities[ 23 ].m_placed = false;
			set( 1, "m_hAttachedObject", -1 );
			set( 2, "m_hAttachedObject", -1 );
			at( before_it );
			m_replay.set_recovers( true );
			m_replay.start( 1000 );
		}

		way_phase_t phase( ) const {
			return m_replay.way_back( ).m_phase;
		}

		std::int32_t went( ) const {
			return static_cast< std::int32_t >( m_replay.way_counts( ).m_for_player );
		}

		// the runner stands there.
		void at( const vector_t& place ) {
			m_runner.m_position = place;
			m_runner.m_grounded = true;
		}

		void put_portal( std::int32_t index, const vector_t& place ) {
			m_entities[ static_cast< std::size_t >( index ) ].m_placed   = true;
			m_entities[ static_cast< std::size_t >( index ) ].m_position = place;
		}

		// what its shots make, each time its track comes to them. put past them it doesn't shoot.
		void shoot( ) {
			const std::int32_t is_at = static_cast< std::int32_t >( m_replay.track( ) );

			const bool plays   = m_shoots && is_at <= m_was_at + 2;
			const auto came_to = [ & ]( std::int32_t tick ) { return plays && m_was_at < tick && is_at >= tick; };

			if( came_to( first_up ) )
				put_portal( 22, entry_at );

			if( came_to( second_up ) )
				put_portal( 23, exit_at );

			if( came_to( taken_down ) )
				put_portal( 22, taken_to );

			m_was_at = is_at;
		}

		void tick( ) {
			++m_now;

			player_state_t player{ };
			player.m_position = m_now == 1000 ? vector_t{ } : m_moved_to;
			player.m_grounded = !m_flies;
			player.m_known    = true;
			m_replay.set_watched( m_runner );

			if( m_replay.fell( ) != body_reason_t::none && phase( ) == way_phase_t::none )
				player.m_position.m_z -= m_falls;

			const double beyond = m_replay.track( ) - m_blocks_from;
			m_in_way            = m_blocks_from >= 0.0 && beyond >= 0.0 && beyond <= 2.0 ? light_bridge : -1;

			const follow_t did = m_replay.follow( m_now, player );
			m_ends += did == follow_t::ended ? 1 : 0;
			m_failed = m_failed || did == follow_t::failed;
			shoot( );
		}

		void play( std::int32_t ticks ) {
			for( std::int32_t count = 0; count < ticks; ++count )
				tick( );
		}

		void play_until( std::int32_t server_tick ) {
			play( server_tick - m_now );
		}

		// ticks until it is in a phase; -1 when it isn't within a number of them.
		std::int32_t play_to( way_phase_t wanted, std::int32_t most ) {
			for( std::int32_t count = 1; count <= most; ++count ) {
				tick( );

				if( phase( ) == wanted )
					return count;
			}

			return -1;
		}

		// the runner through the pair, as fast as in the run.
		void go_through( ) {
			m_runner.m_grounded = false;
			m_runner.m_position = entry_at;
			tick( );
			m_runner.m_position = exit_at;
			tick( );
		}

		// and short of where the run landed: back to where they were.
		void miss( ) {
			go_through( );
			at( before_it );
		}

		void make_it( ) {
			go_through( );
			m_runner.m_position = { 1200.0f, 800.0f, 50.0f };
			play( 10 );
			at( behind_it );
		}
	};
}
