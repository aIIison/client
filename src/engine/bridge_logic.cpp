#include "bridge_logic.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace p2sr {

	std::int32_t ticks_from_seconds( float seconds, float interval ) noexcept {
		if( !( interval > 0.0f ) || !( seconds > 0.0f ) )
			return 0;

		return static_cast< std::int32_t >( std::lround( static_cast< double >( seconds ) / static_cast< double >( interval ) ) );
	}

	void copy_map_name( const char* name, char* out, std::size_t size ) noexcept {
		if( !out || !size )
			return;

		out[ 0 ] = '\0';
		if( !name )
			return;

		if( std::strncmp( name, "maps/", 5 ) == 0 || std::strncmp( name, "maps\\", 5 ) == 0 )
			name += 5;

		std::size_t length = std::strlen( name );
		if( length >= 4 && std::strcmp( name + length - 4, ".bsp" ) == 0 )
			length -= 4;
		if( length >= size )
			length = size - 1;

		for( std::size_t index = 0; index < length; ++index )
			out[ index ] = name[ index ] == '\\' ? '/' : name[ index ];
		out[ length ] = '\0';
	}

	void format_variant( const sdk::variant_t& value, char* out, std::size_t size ) noexcept {
		if( !out || !size )
			return;

		out[ 0 ] = '\0';
		switch( value.m_type ) {
		case sdk::field_type_t::string_type:
			std::snprintf( out, size, "%s", value.m_string ? value.m_string : "" );
			break;
		case sdk::field_type_t::float_type:
		case sdk::field_type_t::time_type:
			std::snprintf( out, size, "%g", static_cast< double >( value.m_float ) );
			break;
		case sdk::field_type_t::integer_type:
		case sdk::field_type_t::tick_type:
			std::snprintf( out, size, "%d", static_cast< int >( value.m_integer ) );
			break;
		case sdk::field_type_t::short_type:
			std::snprintf( out, size, "%d", static_cast< int >( static_cast< std::int16_t >( value.m_integer ) ) );
			break;
		case sdk::field_type_t::character_type:
			std::snprintf( out, size, "%d", static_cast< int >( static_cast< std::int8_t >( value.m_integer ) ) );
			break;
		case sdk::field_type_t::boolean_type:
			std::snprintf( out, size, "%d", value.m_bool ? 1 : 0 );
			break;
		case sdk::field_type_t::vector_type:
		case sdk::field_type_t::position_type:
			std::snprintf( out, size, "%g %g %g", static_cast< double >( value.m_vector[ 0 ] ), static_cast< double >( value.m_vector[ 1 ] ),
			               static_cast< double >( value.m_vector[ 2 ] ) );
			break;
		case sdk::field_type_t::color32_type:
			std::snprintf( out, size, "%u %u %u %u", value.m_color[ 0 ], value.m_color[ 1 ], value.m_color[ 2 ], value.m_color[ 3 ] );
			break;
		default:
			// no value, or an entity handle: inputs that carry one have no
			// text parameter in a map's I/O.
			break;
		}
	}

	cm_timer_change_t CmTimerTracker::stop( std::int32_t tick, bool finished ) noexcept {
		cm_timer_change_t change{ };
		change.m_stopped   = true;
		change.m_stop_tick = tick;
		change.m_ticks     = m_ticks;
		change.m_finished  = finished;
		m_running          = false;
		return change;
	}

	cm_timer_change_t CmTimerTracker::sample( bool challenge_mode, float seconds, std::int32_t tick, float interval ) noexcept {
		cm_timer_change_t change{ };

		// a value below the last one: the game reset the statistic.
		const bool reset = seconds < m_seconds;
		if( m_running && ( reset || !challenge_mode ) )
			change = stop( tick, false );
		if( reset )
			m_finished = false;

		m_seconds = seconds;
		if( m_running )
			m_ticks = ticks_from_seconds( seconds, interval );

		if( !m_running && !m_finished && challenge_mode && seconds > 0.0f ) {
			// the timer counted for some ticks before this one; it started
			// at the tick the count began.
			m_ticks             = ticks_from_seconds( seconds, interval );
			m_running           = true;
			change.m_started    = true;
			change.m_start_tick = tick - m_ticks;
		}

		return change;
	}

	cm_timer_change_t CmTimerTracker::finish( float seconds, std::int32_t tick, float interval ) noexcept {
		if( !m_running )
			return { };

		m_seconds  = seconds;
		m_ticks    = ticks_from_seconds( seconds, interval );
		m_finished = true;
		return stop( tick, true );
	}

	cm_timer_change_t CmTimerTracker::level_end( std::int32_t tick ) noexcept {
		const cm_timer_change_t change = m_running ? stop( tick, false ) : cm_timer_change_t{ };
		m_finished                     = false;
		m_seconds                      = 0.0f;
		m_ticks                        = 0;
		return change;
	}

	bool LevelTracker::map_loaded( const char* map ) noexcept {
		copy_map_name( map, m_map, sizeof( m_map ) );
		m_loaded  = true;
		m_running = false;
		return true;
	}

	bool LevelTracker::frame( bool connected, bool in_game, bool loading, bool& restart ) noexcept {
		restart = false;
		if( !connected ) {
			m_menu = true;
			return false;
		}

		if( !m_loaded || m_running || !in_game || loading )
			return false;

		restart   = !m_menu && m_previous[ 0 ] && std::strcmp( m_previous, m_map ) == 0;
		m_running = true;
		m_menu    = false;
		return true;
	}

	bool LevelTracker::level_shutdown( ) noexcept {
		if( !m_loaded )
			return false;

		// a level that never started still ends: features saw its map_loaded.
		std::memcpy( m_previous, m_map, sizeof( m_previous ) );
		m_map[ 0 ] = '\0';
		m_loaded   = false;
		m_running  = false;
		return true;
	}

	launch_options_t parse_launch_options( int count, const char* const* arguments ) noexcept {
		launch_options_t options{ };
		if( !arguments )
			return options;

		for( int index = 0; index < count; ++index ) {
			const char* argument = arguments[ index ];
			if( !argument )
				continue;

			if( std::strcmp( argument, "-p2sr_safe" ) == 0 )
				options.m_safe = true;
			else if( std::strcmp( argument, "-p2sr_data" ) == 0 && index + 1 < count && arguments[ index + 1 ] && arguments[ index + 1 ][ 0 ] &&
			         arguments[ index + 1 ][ 0 ] != '-' && arguments[ index + 1 ][ 0 ] != '+' )
				options.m_data = arguments[ ++index ];
		}

		return options;
	}

}
