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

// a coop demo's pings, pointing and taunts, from its messages and the recording player's entity.
namespace p2sr::demos {
	namespace {
		constexpr float default_interval{ 1.0f / 60.0f };
		// the delay the server allows a ping.
		constexpr float longest_delay{ 5.0f };

		struct reading_t {
			DemoEntities m_entities;
			std::int32_t m_player{ -1 };  // the recording player's entity
			float        m_interval{ default_interval };
			std::int32_t m_tick{ -1 };
			bool         m_failed{ };

			// the player's conditions before this packet and after it, and the name of their taunt.
			std::int64_t m_conditions{ };
			std::int64_t m_new_conditions{ };
			bool         m_conditions_changed{ };
			char         m_taunt[ 64 ]{ };

			// what they did: the pings, the taunts, and the ticks they started pointing on.
			std::vector< demo_signal_t > m_pings;
			std::vector< demo_signal_t > m_taunts;
			std::vector< std::int32_t >  m_pointing;
		};

		// -- what the packets send --

		void on_prop( void* context, std::int32_t, const send_prop_t& prop, const prop_value_t& value ) {
			auto& reading = *static_cast< reading_t* >( context );

			if( prop.m_name == "m_nPlayerCond" ) {
				reading.m_new_conditions     = value.m_integer;
				reading.m_conditions_changed = true;
			}
			else if( prop.m_name == "m_szTauntForce" )
				copy_text( reading.m_taunt, sizeof( reading.m_taunt ), value.m_text );
		}

		// a ping everyone was sent: who pinged, the entity, when it shows,
		// where it points, and its name (docs/re/coop.md).
		void read_locator( reading_t& reading, message_bits_t data ) {
			// is it the recording player's?
			if( static_cast< std::int32_t >( data.read( 16 ) ) != reading.m_player )
				return;

			demo_signal_t ping{ };
			ping.m_tick = reading.m_tick;
			ping.m_kind = signal_kind_t::ping;

			// past the entity: when, where and what.
			data.skip( 32 );

			const float shows = data.read_float( );
			ping.m_position   = data.read_coord_vector( );
			ping.m_normal     = data.read_normal_vector( );
			data.read_string( ping.m_name, sizeof( ping.m_name ) );

			if( data.over( ) || !signal_name( ping.m_name ) )
				return;

			// it shows this long after the packet.
			ping.m_delay = std::clamp( shows - static_cast< float >( reading.m_tick ) * reading.m_interval, 0.0f,
			                           longest_delay );
			reading.m_pings.push_back( ping );
		}

		// who recorded it, and how long a tick is.
		void take_server_info( reading_t& reading, const net_message_t& message ) {
			if( message.m_players == 2 && message.m_slot < 2 )
				reading.m_player = static_cast< std::int32_t >( message.m_slot ) + 1;

			if( message.m_tick_interval > 0.0f && message.m_tick_interval < 1.0f )
				reading.m_interval = message.m_tick_interval;

			reading.m_entities.follow( reading.m_player, &on_prop, &reading );
		}

		// false when a packet's entities can't be read.
		bool read_entities( reading_t& reading, const net_message_t& message ) {
			// before the player's slot or the tables there is nobody to follow.
			if( reading.m_player <= 0 || !reading.m_entities.has_tables( ) )
				return true;

			if( reading.m_entities.read_entities( message ) )
				return true;

			reading.m_failed = true;

			return false;
		}

		bool on_message( void* context, const net_message_t& message ) {
			auto& reading = *static_cast< reading_t* >( context );

			switch( message.m_type ) {
			case net_tick:
				reading.m_tick = static_cast< std::int32_t >( message.m_tick );
				return true;

			case net_server_info:
				take_server_info( reading, message );
				return true;

			case net_user_message:
				if( message.m_user_type == add_locator_message && reading.m_player > 0 && reading.m_tick >= 0 )
					read_locator( reading, message.m_data );

				return true;

			case net_create_string_table:
			case net_update_string_table:
				reading.m_entities.take_string_table( message );
				return true;

			case net_packet_entities:
				return read_entities( reading, message );

			default:
				return true;
			}
		}

		// after a packet: what the player started doing in it.
		void take_conditions( reading_t& reading ) {
			if( !reading.m_conditions_changed )
				return;

			// which of them are new?
			const std::int64_t started   = reading.m_new_conditions & ~reading.m_conditions;
			reading.m_conditions         = reading.m_new_conditions;
			reading.m_conditions_changed = false;

			if( reading.m_tick < 0 )
				return;

			if( started & condition_pointing )
				reading.m_pointing.push_back( reading.m_tick );

			// a taunt is only one with a name.
			if( !( started & condition_taunting ) || !signal_name( reading.m_taunt ) )
				return;

			demo_signal_t taunt{ };
			taunt.m_tick = reading.m_tick;
			taunt.m_kind = signal_kind_t::taunt;
			copy_text( taunt.m_name, sizeof( taunt.m_name ), reading.m_taunt );

			reading.m_taunts.push_back( taunt );
		}

		bool read_frame( reading_t& reading, const frame_t& frame ) {
			if( frame.m_command == command_data_tables ) {
				if( !reading.m_entities.read_tables( frame.m_body, frame.m_body_size ) )
					reading.m_failed = true;
			}
			else if( frame.m_command == command_signon || frame.m_command == command_packet ) {
				if( !walk_messages( frame.m_body, frame.m_body_size, &on_message, &reading ) )
					reading.m_failed = true;

				take_conditions( reading );
			}

			return !reading.m_failed;
		}

		// -- the signals --

		// a pointing without a ping of its own is one sent only to the other player.
		void add_points( const reading_t& reading, std::vector< demo_signal_t >& signals ) {
			const std::vector< demo_signal_t >& pings = reading.m_pings;

			for( const std::int32_t tick : reading.m_pointing ) {
				const bool whole = std::any_of( pings.begin( ), pings.end( ), [ tick ]( const demo_signal_t& ping ) {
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
		}

		bool name_letter( char letter ) noexcept {
			if( letter >= 'a' && letter <= 'z' )
				return true;

			if( letter >= 'A' && letter <= 'Z' )
				return true;

			return ( letter >= '0' && letter <= '9' ) || letter == '_';
		}
	}

	bool read_signals( const std::uint8_t* bytes, std::size_t size, std::vector< demo_signal_t >& signals ) {
		signals.clear( );

		demo_header_t header{ };

		if( !parse_header( bytes, size, header ) )
			return false;

		// what the player did, by kind.
		auto       reading = std::make_unique< reading_t >( );
		const bool walked  = walk_frames( bytes, size, header_size, false,
		                                  [ & ]( const frame_t& frame ) { return read_frame( *reading, frame ); } );

		if( !walked || reading->m_failed || reading->m_player < 0 )
			return false;

		// all of it, by tick.
		signals = reading->m_pings;
		add_points( *reading, signals );
		signals.insert( signals.end( ), reading->m_taunts.begin( ), reading->m_taunts.end( ) );

		std::stable_sort(
		    signals.begin( ), signals.end( ),
		    []( const demo_signal_t& left, const demo_signal_t& right ) { return left.m_tick < right.m_tick; } );

		return true;
	}

	bool signal_name( const char* name ) noexcept {
		if( !name || !name[ 0 ] )
			return false;

		for( std::size_t length = 0; name[ length ]; ++length ) {
			if( !name_letter( name[ length ] ) || length >= 63 )
				return false;
		}

		return true;
	}
}
