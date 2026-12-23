#include "demo_runner.h"

#include "demo_entities.h"
#include "demo_messages.h"
#include "demo_reader.h"
#include "demos/demos.h"
#include "files.h"
#include "interfaces/server.h"
#include "ticks.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>

// a run's own clock in its demo, the recording player's crouch, and the run's positions placed on that clock.
namespace p2sr::demos {
	namespace {
		// the first player, whose timer the board's time is: the host in coop.
		constexpr std::int32_t first_player{ 1 };

		// m_InAirState of a player who jumped (docs/re/demo_playback.md); 0 on
		// the ground, 3 off it without a jump.
		constexpr std::int64_t air_jumped{ 1 };

		struct reading_t {
			DemoEntities m_entities;
			std::int32_t m_player{ first_player };  // the recording player's entity
			std::int32_t m_tick{ -1 };
			bool         m_failed{ };

			// the timer's seconds, when this packet sent them; -1 when not.
			float m_seconds{ -1.0f };

			// the recording player's state, as the packets left it.
			std::int64_t m_flags{ };
			bool         m_ducked{ };
			bool         m_jumped{ };
			vector_t     m_velocity{ };

			// where the results go.
			std::vector< runner_state_t >* m_states{ };
		};

		// -- reading --

		void on_prop( void* context, std::int32_t entity, const send_prop_t& prop, const prop_value_t& value ) {
			auto&       reading = *static_cast< reading_t* >( context );
			const char* name    = prop.m_name.c_str( );

			if( entity == first_player && std::strcmp( name, "fNumSecondsTaken" ) == 0 )
				reading.m_seconds = value.m_float;

			// the rest is the recording player's own.
			if( entity != reading.m_player )
				return;

			if( std::strcmp( name, "m_fFlags" ) == 0 )
				reading.m_flags = value.m_integer;
			else if( std::strcmp( name, "m_bDucked" ) == 0 )
				reading.m_ducked = value.m_integer != 0;
			else if( std::strcmp( name, "m_InAirState" ) == 0 )
				reading.m_jumped = value.m_integer == air_jumped;
			else if( std::strcmp( name, "m_vecVelocity[0]" ) == 0 )
				reading.m_velocity.m_x = value.m_float;
			else if( std::strcmp( name, "m_vecVelocity[1]" ) == 0 )
				reading.m_velocity.m_y = value.m_float;
			else if( std::strcmp( name, "m_vecVelocity[2]" ) == 0 )
				reading.m_velocity.m_z = value.m_float;
		}

		bool on_message( void* context, const net_message_t& message ) {
			auto& reading = *static_cast< reading_t* >( context );

			switch( message.m_type ) {
			case net_tick:
				reading.m_tick = static_cast< std::int32_t >( message.m_tick );
				break;

			case net_server_info:
				if( message.m_players == 2 && message.m_slot < 2 )
					reading.m_player = static_cast< std::int32_t >( message.m_slot ) + 1;

				break;

			case net_create_string_table:
			case net_update_string_table:
				reading.m_entities.take_string_table( message );
				break;

			case net_packet_entities:
				if( reading.m_entities.tables_read( ) && !reading.m_entities.read_entities( message ) ) {
					reading.m_failed = true;
					return false;
				}

				break;

			default:
				break;
			}

			return true;
		}

		// after a packet: its tick's state, one a tick. a guest's demo is
		// sent the first player's timer seldom: only a packet that has it
		// says it.
		void take_packet( reading_t& reading ) {
			if( reading.m_tick < 0 )
				return;

			runner_state_t state{ };
			state.m_tick     = reading.m_tick;
			state.m_seconds  = reading.m_seconds;
			state.m_ducked   = reading.m_ducked || ( reading.m_flags & sdk::entity_flag_ducking ) != 0;
			state.m_grounded = ( reading.m_flags & sdk::entity_flag_on_ground ) != 0;
			state.m_jumped   = reading.m_jumped;
			state.m_velocity = reading.m_velocity;

			// the next packet has to say its own.
			reading.m_seconds = -1.0f;

			std::vector< runner_state_t >& states = *reading.m_states;

			if( !states.empty( ) && states.back( ).m_tick == state.m_tick )
				states.back( ) = state;
			else
				states.push_back( state );
		}

		bool read_frame( reading_t& reading, const frame_t& frame ) {
			reading.m_failed = !reading.m_entities.read_table_frame( frame );

			// only these hold messages.
			if( frame.m_command != command_signon && frame.m_command != command_packet )
				return !reading.m_failed;

			// a sign-on has no state of the run.
			if( !walk_messages( frame.m_body, frame.m_body_size, &on_message, &reading ) )
				reading.m_failed = true;
			else if( frame.m_command == command_packet )
				take_packet( reading );

			return !reading.m_failed;
		}

		// -- the run's ticks --

		// the run's tick a coop demo's packet shows: the one after the last
		// command before it. a host's commands carry the tick of the packet
		// before (docs/re/coop.md), so this is the packet's own server tick.
		std::int32_t run_tick( const demo_moment_t& moment ) noexcept {
			return moment.m_command_tick + 1;
		}
	}

	// -- each packet's state --

	bool read_runner( const std::uint8_t* bytes, std::size_t size, std::vector< runner_state_t >& states ) {
		states.clear( );

		auto reading      = std::make_unique< reading_t >( );
		reading->m_states = &states;
		reading->m_entities.follow( every_entity, &on_prop, reading.get( ) );

		demo_header_t header{ };

		if( !parse_header( bytes, size, header ) )
			return false;

		const bool walked = walk_frames( bytes, size, header_size, false,
		                                 [ & ]( const frame_t& frame ) { return read_frame( *reading, frame ); } );

		std::stable_sort(
		    states.begin( ), states.end( ),
		    []( const runner_state_t& left, const runner_state_t& right ) { return left.m_tick < right.m_tick; } );

		return walked && !reading->m_failed;
	}

	const runner_state_t* runner_at( const std::vector< runner_state_t >& states, std::int32_t tick ) noexcept {
		const auto after = std::upper_bound(
		    states.begin( ), states.end( ), tick,
		    []( std::int32_t wanted, const runner_state_t& state ) { return wanted < state.m_tick; } );

		return after == states.begin( ) ? nullptr : &*( after - 1 );
	}

	// -- where the run starts --

	std::int32_t timer_start_tick( const std::vector< runner_state_t >& states, float interval ) noexcept {
		if( interval <= 0.0f )
			return -1;

		std::int32_t start{ -1 };
		float        last{ -1.0f };

		for( const runner_state_t& state : states ) {
			// does this packet have the timer?
			if( state.m_seconds < 0.0f )
				continue;

			// counted on from the last start; anything less is a restart.
			if( last < 0.0f || state.m_seconds < last )
				start = state.m_tick - static_cast< std::int32_t >( std::lround( state.m_seconds / interval ) );

			last = state.m_seconds;
		}

		return start;
	}

	std::int32_t timer_last_tick( const std::vector< runner_state_t >& states ) noexcept {
		const auto last = std::find_if( states.rbegin( ), states.rend( ),
		                                []( const runner_state_t& state ) { return state.m_seconds >= 0.0f; } );

		return last == states.rend( ) ? -1 : last->m_tick;
	}

	bool run_start_tick( const std::vector< runner_state_t >& states, const std::vector< server_tick_t >& ticks,
	                     float interval, std::int32_t& tick ) noexcept {
		const std::int32_t start = timer_start_tick( states, interval );

		if( start < 0 )
			return false;

		// a single player demo's early packets have no server tick (they
		// open with sounds), so the timer often starts before the first.
		const auto after = std::find_if( ticks.begin( ), ticks.end( ), [ start ]( const server_tick_t& packet ) {
			return packet.m_server >= start;
		} );

		if( after == ticks.end( ) )
			return false;

		// counted back from that packet.
		tick = after->m_tick - ( after->m_server - start );

		return true;
	}

	std::int32_t coop_run_start( const std::vector< runner_state_t >& states,
	                             const std::vector< demo_moment_t >& moments, std::int32_t final_ticks ) noexcept {
		const std::int32_t timer = timer_start_tick( states, default_interval_per_tick );

		if( timer >= 0 )
			return timer;

		// without the timer, back from the demo's end by the run's time.
		if( moments.empty( ) || final_ticks <= 0 || moments.back( ).m_command_tick <= 0 )
			return -1;

		return run_tick( moments.back( ) ) - final_ticks;
	}

	// -- the run's positions --

	void coop_positions( const std::vector< demo_moment_t >& moments, std::int32_t start,
	                     std::vector< demo_position_t >& positions ) {
		positions.clear( );
		positions.reserve( moments.size( ) );

		// a moment before the player's first command has no tick of the run.
		for( const demo_moment_t& moment : moments ) {
			if( moment.m_command_tick > 0 )
				positions.push_back( { run_tick( moment ), moment.m_position } );
		}

		// only from the run's start on.
		if( !positions.empty( ) && start > positions.back( ).m_tick )
			positions.clear( );
		else if( start >= 0 )
			keep_run_from( positions, start );
	}

	namespace {
		// a coop demo's positions, on its commands' ticks; false for one without a moment.
		bool read_coop_positions( const std::uint8_t* bytes, std::size_t size, bool by_timer, std::int32_t final_ticks,
		                          std::vector< demo_position_t >& positions ) {
			std::vector< demo_moment_t > moments;
			read_moments( bytes, size, moments );

			if( moments.empty( ) )
				return false;

			std::vector< runner_state_t > states;

			if( by_timer )
				read_runner( bytes, size, states );

			const std::int32_t start = coop_run_start( states, moments, final_ticks );
			coop_positions( moments, start, positions );

			return true;
		}

		// the tick a single player demo's own timer says its run started on; false when it doesn't.
		bool timed_start( const std::uint8_t* bytes, std::size_t size, std::int32_t& start ) {
			std::vector< runner_state_t > states;
			std::vector< server_tick_t >  ticks;

			read_runner( bytes, size, states );
			read_server_ticks( bytes, size, ticks );

			return run_start_tick( states, ticks, default_interval_per_tick, start );
		}
	}

	bool read_run_positions( const std::uint8_t* bytes, std::size_t size, bool by_timer, std::int32_t final_ticks,
	                         std::vector< demo_position_t >& positions ) {
		positions.clear( );

		if( recorded_robot( bytes, size ) != robot_t::none )
			return read_coop_positions( bytes, size, by_timer, final_ticks, positions );

		if( !read_positions( bytes, size, positions ) )
			return false;

		// a single player one is placed by its timer, else by the run's time.
		std::int32_t start{ };

		if( by_timer && timed_start( bytes, size, start ) )
			keep_run_from( positions, start );
		else
			keep_run( positions, final_ticks );

		return true;
	}

	bool read_run_positions_file( const std::string& path, bool by_timer, std::int32_t final_ticks,
	                              std::vector< demo_position_t >& positions ) {
		positions.clear( );

		std::string bytes;

		if( !read_file( path, bytes ) )
			return false;

		return read_run_positions( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ), by_timer,
		                           final_ticks, positions );
	}
}
