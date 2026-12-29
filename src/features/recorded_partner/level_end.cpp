#include "level_end.h"

#include "text.h"
#include "vector_maths.h"

#include <cstring>

namespace p2sr::recorded_partner {
	namespace {
		// the lifts' and the falling floors', the four levels that blow the robots up, and the hub's pit to Course 5.
		// a map instance or a hub track puts its own name in front.
		constexpr const char* exit_relays[]{ "rl_start_exit", "relay_explode_bots_transition", "relay_open_doors" };

		// the tube is 116 units from the lift's floor, and the ride 516 ticks long.
		constexpr float        tube_away{ 100.0f };
		constexpr std::int32_t ride_ticks{ 300 };
	}

	bool ends_level( const entity_input_event_t& event ) noexcept {
		if( !event.m_class_name || !event.m_target_name || !event.m_input_name )
			return false;

		if( std::strcmp( event.m_input_name, "Trigger" ) != 0 || std::strcmp( event.m_class_name, "logic_relay" ) != 0 )
			return false;

		for( const char* relay : exit_relays ) {
			if( ends_with( event.m_target_name, relay ) )
				return true;
		}

		return false;
	}

	std::int32_t last_in_lift( const std::vector< demos::demo_moment_t >& moments ) noexcept {
		// how long was it where it is at the end?
		std::size_t still = moments.size( );

		while( still > 0 && apart( moments[ still - 1 ].m_position, moments.back( ).m_position ) < 1.0f )
			--still;

		if( still == 0 || still == moments.size( ) )
			return -1;

		const demos::demo_moment_t& before = moments[ still - 1 ];
		const demos::demo_moment_t& tube   = moments[ still ];

		// was it put there at once?
		const bool rides = moments.back( ).m_tick - tube.m_tick >= ride_ticks;
		const bool put   = !tube.m_portal && apart( before.m_position, tube.m_position ) >= tube_away;

		return rides && put ? before.m_tick - 1 : -1;
	}
}
