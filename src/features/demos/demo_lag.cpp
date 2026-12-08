#include "demo_lag.h"

#include "demo_entities.h"
#include "demo_messages.h"
#include "demo_reader.h"
#include "demo_usercmds.h"
#include "demos.h"
#include "game_state.h"

#include <algorithm>
#include <cmath>
#include <memory>

namespace p2sr::demos {
	namespace {
		constexpr float default_interval{ 1.0f / 60.0f };
		// how far off a whole tick a jump's speed may say it left the ground.
		constexpr float tick_slack{ 0.25f };
		// a press the player still stands after this long didn't jump.
		constexpr std::int32_t standing_ticks{ max_command_lag + 8 };

		struct reading_t {
			DemoEntities                 m_entities;
			std::int32_t                 m_player{ -1 };  // the recording player's entity
			float                        m_interval{ default_interval };
			std::int32_t                 m_tick{ -1 };
			float                        m_speed{ };       // upward, as the last packet had it
			float                        m_last_speed{ };  // at the packet before
			std::uint32_t                m_buttons{ };     // the last command's
			std::vector< std::int32_t >  m_pressed;        // jump presses not yet seen leaving the ground
			bool                         m_mixed{ };       // one of them came while the player wasn't standing
			std::vector< jump_sample_t > m_jumps;
			bool                         m_failed{ };
		};

		void on_prop( void* context, const send_prop_t& prop, const prop_value_t& value ) {
			if( prop.m_name == "m_vecVelocity[2]" )
				static_cast< reading_t* >( context )->m_speed = value.m_float[ 0 ];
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
				if( message.m_tick_interval > 0.0f && message.m_tick_interval < 1.0f )
					reading.m_interval = message.m_tick_interval;
				reading.m_entities.follow( reading.m_player, &on_prop, &reading );
				break;
			case net_packet_entities:
				if( reading.m_player > 0 && reading.m_entities.has_tables( ) && !reading.m_entities.read_entities( message ) ) {
					reading.m_failed = true;
					return false;
				}
				break;
			default:
				break;
			}
			return true;
		}

		// a jump press: one while standing is a sample once the player
		// leaves the ground; one in the air (a jump on landing) or a second
		// before that spoils it, as which press jumped isn't certain.
		void take_press( reading_t& reading, std::int32_t tick ) {
			if( reading.m_speed != 0.0f || !reading.m_pressed.empty( ) )
				reading.m_mixed = true;
			reading.m_pressed.push_back( tick );
		}

		// after a packet: the jump left the ground when the player first
		// moves up, from standing in the packet before.
		void take_packet( reading_t& reading, std::int32_t tick ) {
			const float speed = reading.m_speed, before = reading.m_last_speed;
			reading.m_last_speed = speed;
			if( reading.m_pressed.empty( ) || tick < 0 )
				return;

			const bool done = speed != 0.0f || tick - reading.m_pressed.front( ) > standing_ticks;
			if( speed > 0.0f && before == 0.0f && !reading.m_mixed && reading.m_pressed.front( ) < tick )
				reading.m_jumps.push_back( { reading.m_pressed.front( ), tick, speed } );
			if( done ) {
				reading.m_pressed.clear( );
				reading.m_mixed = false;
			}
		}
	}

	std::int32_t jump_lag( const jump_sample_t& jump, float tick_interval ) noexcept {
		const float step = gravity * tick_interval;
		if( step <= 0.0f || jump.m_speed <= 0.0f || jump.m_speed > jump_speed + tick_slack * step )
			return -1;

		const float  flown = ( jump_speed - jump.m_speed ) / step;
		const double whole = std::round( flown );
		if( std::fabs( flown - static_cast< float >( whole ) ) > tick_slack )
			return -1;

		// the first packet after the tick it left the ground on has jump_speed.
		const std::int32_t lag = jump.m_server_tick - 1 - static_cast< std::int32_t >( whole ) - jump.m_pressed;
		return lag >= 0 && lag <= max_command_lag ? lag : -1;
	}

	std::int32_t median_lag( std::vector< jump_sample_t >& jumps, float tick_interval ) {
		std::vector< std::int32_t > lags;
		for( const jump_sample_t& jump : jumps ) {
			const std::int32_t lag = jump_lag( jump, tick_interval );
			if( lag >= 0 )
				lags.push_back( lag );
		}
		if( lags.empty( ) )
			return -1;

		const auto middle = lags.begin( ) + static_cast< std::ptrdiff_t >( lags.size( ) / 2 );
		std::nth_element( lags.begin( ), middle, lags.end( ) );
		return *middle;
	}

	std::int32_t command_lag( const std::uint8_t* bytes, std::size_t size ) {
		auto          reading = std::make_unique< reading_t >( );
		demo_header_t header{ };
		const bool    walked = parse_header( bytes, size, header ) && walk_frames( bytes, size, header_size, false, [ & ]( const frame_t& frame ) {
                                switch( frame.m_command ) {
                                case command_data_tables:
                                    if( !reading->m_entities.read_tables( frame.m_body, frame.m_body_size ) )
                                        reading->m_failed = true;
                                    break;
                                case command_signon:
                                case command_packet:
                                    reading->m_tick = -1;
                                    if( !walk_messages( frame.m_body, frame.m_body_size, &on_message, reading.get( ) ) )
                                        reading->m_failed = true;
                                    else if( frame.m_command == command_packet )
                                        take_packet( *reading, reading->m_tick );
                                    break;
                                case command_user_command: {
                                    if( frame.m_slot != 0 )
                                        break;
                                    usercmd_t command{ };
                                    decode_usercmd( frame.m_body, frame.m_body_size, command );
                                    if( ( command.m_buttons & ~reading->m_buttons & button_jump ) && command.m_tick > 0 )
                                        take_press( *reading, command.m_tick );
                                    reading->m_buttons = command.m_buttons;
                                    break;
                                }
                                default:
                                    break;
                                }
                                return !reading->m_failed;
                            } );
		if( !walked || reading->m_failed || reading->m_player < 0 )
			return -1;

		return median_lag( reading->m_jumps, reading->m_interval );
	}
}
