#include "demo_signals.h"

#include "demo_entities.h"
#include "demo_messages.h"
#include "demo_reader.h"
#include "demos/demos.h"
#include "text.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <memory>

namespace p2sr::demos {
	namespace {
		constexpr float default_interval{ 1.0f / 60.0f };
		// the delay the server allows a ping.
		constexpr float longest_delay{ 5.0f };

		struct reading_t {
			DemoEntities                 m_entities;
			std::int32_t                 m_player{ -1 };  // the recording player's entity
			float                        m_interval{ default_interval };
			std::int32_t                 m_tick{ -1 };
			bool                         m_failed{ };
			std::int64_t                 m_conditions{ };
			std::int64_t                 m_new_conditions{ };
			bool                         m_conditions_changed{ };
			char                         m_taunt[ 64 ]{ };
			std::vector< demo_signal_t > m_pings;
			std::vector< demo_signal_t > m_others;
			std::vector< std::int32_t >  m_pointing;
		};

		void on_prop( void* context, std::int32_t, const send_prop_t& prop, const prop_value_t& value ) {
			auto& reading = *static_cast< reading_t* >( context );
			if( prop.m_name == "m_nPlayerCond" ) {
				reading.m_new_conditions     = value.m_integer;
				reading.m_conditions_changed = true;
			} else if( prop.m_name == "m_szTauntForce" )
				copy_text( reading.m_taunt, sizeof( reading.m_taunt ), value.m_text );
		}

		// a ping everyone was sent: who pinged, the entity, when it shows,
		// where it points, and its name (docs/re/coop.md).
		void read_locator( reading_t& reading, message_bits_t data ) {
			if( static_cast< std::int32_t >( data.read( 16 ) ) != reading.m_player )
				return;

			demo_signal_t ping{ };
			ping.m_tick = reading.m_tick;
			ping.m_kind = signal_kind_t::ping;
			data.skip( 32 );
			const float shows = data.read_float( );
			ping.m_position   = data.read_coord_vector( );
			ping.m_normal     = data.read_normal_vector( );
			data.read_string( ping.m_name, sizeof( ping.m_name ) );
			if( data.over( ) || !signal_name( ping.m_name ) )
				return;

			ping.m_delay = std::clamp( shows - static_cast< float >( reading.m_tick ) * reading.m_interval, 0.0f, longest_delay );
			reading.m_pings.push_back( ping );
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
			case net_user_message:
				if( message.m_user_type == add_locator_message && reading.m_player > 0 && reading.m_tick >= 0 )
					read_locator( reading, message.m_data );
				break;
			case net_create_string_table:
			case net_update_string_table:
				reading.m_entities.take_string_table( message );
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

		// after a packet: what the player started doing in it.
		void take_conditions( reading_t& reading ) {
			if( !reading.m_conditions_changed )
				return;

			reading.m_conditions_changed = false;
			const std::int64_t started   = reading.m_new_conditions & ~reading.m_conditions;
			reading.m_conditions         = reading.m_new_conditions;
			if( reading.m_tick < 0 )
				return;
			if( started & condition_pointing )
				reading.m_pointing.push_back( reading.m_tick );
			if( ( started & condition_taunting ) && signal_name( reading.m_taunt ) ) {
				demo_signal_t taunt{ };
				taunt.m_tick = reading.m_tick;
				taunt.m_kind = signal_kind_t::taunt;
				copy_text( taunt.m_name, sizeof( taunt.m_name ), reading.m_taunt );
				reading.m_others.push_back( taunt );
			}
		}
	}

	bool signal_name( const char* name ) noexcept {
		if( !name || !name[ 0 ] )
			return false;

		std::size_t length{ };
		for( ; name[ length ]; ++length ) {
			const char letter = name[ length ];
			const bool fits   = ( letter >= 'a' && letter <= 'z' ) || ( letter >= 'A' && letter <= 'Z' ) || ( letter >= '0' && letter <= '9' ) || letter == '_';
			if( !fits || length >= 63 )
				return false;
		}
		return true;
	}

	bool read_signals( const std::uint8_t* bytes, std::size_t size, std::vector< demo_signal_t >& signals ) {
		signals.clear( );
		auto          reading = std::make_unique< reading_t >( );
		demo_header_t header{ };
		const bool    walked = parse_header( bytes, size, header ) && walk_frames( bytes, size, header_size, false, [ & ]( const frame_t& frame ) {
                                if( frame.m_command == command_data_tables ) {
                                    if( !reading->m_entities.read_tables( frame.m_body, frame.m_body_size ) )
                                        reading->m_failed = true;
                                } else if( frame.m_command == command_signon || frame.m_command == command_packet ) {
                                    if( !walk_messages( frame.m_body, frame.m_body_size, &on_message, reading.get( ) ) )
                                        reading->m_failed = true;
                                    take_conditions( *reading );
                                }
                                return !reading->m_failed;
                            } );
		if( !walked || reading->m_failed || reading->m_player < 0 )
			return false;

		// a pointing without a ping of its own is one sent only to the other player.
		signals = reading->m_pings;
		for( const std::int32_t tick : reading->m_pointing ) {
			const bool whole = std::any_of( reading->m_pings.begin( ), reading->m_pings.end( ), [ tick ]( const demo_signal_t& ping ) {
				return std::abs( ping.m_tick - tick ) <= ping_window;
			} );
			if( whole )
				continue;
			demo_signal_t point{ };
			point.m_tick = tick;
			point.m_kind = signal_kind_t::point;
			copy_text( point.m_name, sizeof( point.m_name ), "look" );
			signals.push_back( point );
		}
		signals.insert( signals.end( ), reading->m_others.begin( ), reading->m_others.end( ) );
		std::stable_sort( signals.begin( ), signals.end( ), []( const demo_signal_t& left, const demo_signal_t& right ) {
			return left.m_tick < right.m_tick;
		} );
		return true;
	}
}
