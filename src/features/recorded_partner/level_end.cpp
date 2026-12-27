#include "level_end.h"

#include "text.h"

#include <cstring>

namespace p2sr::recorded_partner {
	namespace {
		// the lifts' and the falling floors', the four levels that blow the robots up, and the hub's pit to Course 5.
		// a map instance or a hub track puts its own name in front.
		constexpr const char* exit_relays[]{ "rl_start_exit", "relay_explode_bots_transition", "relay_open_doors" };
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
}
