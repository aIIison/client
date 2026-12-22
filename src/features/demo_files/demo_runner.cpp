#include "demo_runner.h"

#include "demo_entities.h"
#include "demo_messages.h"
#include "demo_reader.h"
#include "demos/demos.h"
#include "files.h"
#include "ticks.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>

namespace p2sr::demos {
	namespace {
		// the first player, whose timer the board's time is: the host in coop.
		constexpr std::int32_t first_player{ 1 };
		// m_fFlags bits (const.h).
		constexpr std::int64_t flag_on_ground{ 1 << 0 };
		constexpr std::int64_t flag_ducking{ 1 << 1 };
		// m_InAirState of a player who jumped (docs/re/demo_playback.md); 0 on
		// the ground, 3 off it without a jump.
		constexpr std::int64_t air_jumped{ 1 };

		// the run's tick a coop demo's packet shows: the one after
		// the last command before it. a host's commands carry the tick of
		// the packet before (docs/re/coop.md), so this is the packet's own
		// server tick.
		std::int32_t run_tick( const demo_moment_t& moment ) noexcept {
			return moment.m_command_tick + 1;
		}

		struct reading_t {
			DemoEntities                   m_entities;
			std::int32_t                   m_player{ first_player };  // the recording player's entity
			std::int32_t                   m_tick{ -1 };
			bool                           m_failed{ };
			float                          m_seconds{ -1.0f };  // sent in this packet; -1 when not
			std::int64_t                   m_flags{ };
			bool                           m_ducked{ };
			bool                           m_jumped{ };
			std::vector< runner_state_t >* m_states{ };
		};

		void on_prop( void* context, std::int32_t entity, const send_prop_t& prop, const prop_value_t& value ) {
			auto&       reading = *static_cast< reading_t* >( context );
			const char* name    = prop.m_name.c_str( );
			if( entity == first_player && std::strcmp( name, "fNumSecondsTaken" ) == 0 )
				reading.m_seconds = value.m_float;
			if( entity != reading.m_player )
				return;
			if( std::strcmp( name, "m_fFlags" ) == 0 )
				reading.m_flags = value.m_integer;
			else if( std::strcmp( name, "m_bDucked" ) == 0 )
				reading.m_ducked = value.m_integer != 0;
			else if( std::strcmp( name, "m_InAirState" ) == 0 )
				reading.m_jumped = value.m_integer == air_jumped;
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
				if( reading.m_entities.has_tables( ) && !reading.m_entities.read_entities( message ) ) {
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

			const runner_state_t           state{ reading.m_tick, reading.m_seconds,
                                        reading.m_ducked || ( reading.m_flags & flag_ducking ) != 0,
                                        ( reading.m_flags & flag_on_ground ) != 0, reading.m_jumped };
			std::vector< runner_state_t >& states = *reading.m_states;
			reading.m_seconds                     = -1.0f;
			if( !states.empty( ) && states.back( ).m_tick == state.m_tick )
				states.back( ) = state;
			else
				states.push_back( state );
		}
	}

	bool read_runner( const std::uint8_t* bytes, std::size_t size, std::vector< runner_state_t >& states ) {
		states.clear( );
		auto reading      = std::make_unique< reading_t >( );
		reading->m_states = &states;
		reading->m_entities.follow( every_entity, &on_prop, reading.get( ) );

		demo_header_t header{ };
		const bool    walked = parse_header( bytes, size, header ) &&
		                    walk_frames( bytes, size, header_size, false, [ & ]( const frame_t& frame ) {
			                    if( frame.m_command == command_data_tables ) {
				                    if( !reading->m_entities.read_tables( frame.m_body, frame.m_body_size ) )
					                    reading->m_failed = true;
			                    } else if( frame.m_command == command_string_table ) {
				                    if( !reading->m_entities.read_string_tables( frame.m_body, frame.m_body_size ) )
					                    reading->m_failed = true;
			                    } else if( frame.m_command == command_signon || frame.m_command == command_packet ) {
				                    if( !walk_messages( frame.m_body, frame.m_body_size, &on_message, reading.get( ) ) )
					                    reading->m_failed = true;
				                    else if( frame.m_command == command_packet )
					                    take_packet( *reading );
			                    }
			                    return !reading->m_failed;
		                    } );
		std::stable_sort(
		    states.begin( ), states.end( ),
		    []( const runner_state_t& left, const runner_state_t& right ) { return left.m_tick < right.m_tick; } );
		return walked && !reading->m_failed;
	}

	std::int32_t timer_start_tick( const std::vector< runner_state_t >& states, float interval ) noexcept {
		std::int32_t start{ -1 };
		float        last{ -1.0f };
		if( interval <= 0.0f )
			return -1;

		for( const runner_state_t& state : states ) {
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

		tick = after->m_tick - ( after->m_server - start );
		return true;
	}

	std::int32_t coop_run_start( const std::vector< runner_state_t >& states,
	                             const std::vector< demo_moment_t >& moments, std::int32_t final_ticks ) noexcept {
		const std::int32_t timer = timer_start_tick( states, default_interval_per_tick );
		if( timer >= 0 )
			return timer;
		if( moments.empty( ) || final_ticks <= 0 || moments.back( ).m_command_tick <= 0 )
			return -1;
		return run_tick( moments.back( ) ) - final_ticks;
	}

	void coop_positions( const std::vector< demo_moment_t >& moments, std::int32_t start,
	                     std::vector< demo_position_t >& positions ) {
		// a moment before the player's first command has no tick of the run.
		positions.clear( );
		positions.reserve( moments.size( ) );
		for( const demo_moment_t& moment : moments ) {
			if( moment.m_command_tick > 0 )
				positions.push_back( { run_tick( moment ), moment.m_position } );
		}
		if( !positions.empty( ) && start > positions.back( ).m_tick )
			positions.clear( );
		else if( start >= 0 )
			keep_run_from( positions, start );
	}

	bool read_run_positions( const std::uint8_t* bytes, std::size_t size, bool by_timer, std::int32_t final_ticks,
	                         std::vector< demo_position_t >& positions ) {
		positions.clear( );
		std::vector< runner_state_t > states;
		if( recorded_robot( bytes, size ) != robot_t::none ) {
			std::vector< demo_moment_t > moments;
			read_moments( bytes, size, moments );
			if( moments.empty( ) )
				return false;
			if( by_timer )
				read_runner( bytes, size, states );
			coop_positions( moments, coop_run_start( states, moments, final_ticks ), positions );
			return true;
		}

		if( !read_positions( bytes, size, positions ) )
			return false;

		std::vector< server_tick_t > ticks;
		std::int32_t                 start{ };
		if( by_timer ) {
			read_runner( bytes, size, states );
			read_server_ticks( bytes, size, ticks );
		}
		if( by_timer && run_start_tick( states, ticks, default_interval_per_tick, start ) )
			keep_run_from( positions, start );
		else
			keep_run( positions, final_ticks );
		return true;
	}

	bool read_run_positions_file( const std::string& path, bool by_timer, std::int32_t final_ticks,
	                              std::vector< demo_position_t >& positions ) {
		positions.clear( );
		std::string bytes;
		return read_file( path, bytes ) && read_run_positions( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ),
		                                                       bytes.size( ), by_timer, final_ticks, positions );
	}

	const runner_state_t* runner_at( const std::vector< runner_state_t >& states, std::int32_t tick ) noexcept {
		const auto after = std::upper_bound(
		    states.begin( ), states.end( ), tick,
		    []( std::int32_t wanted, const runner_state_t& state ) { return wanted < state.m_tick; } );
		return after == states.begin( ) ? nullptr : &*( after - 1 );
	}
}
