#include "partner_sync.h"

#include "text.h"

#include <cstdio>

namespace p2sr::partner_sync {
	const char* waits_for( wait_t wait ) noexcept {
		switch( wait ) {
		case wait_t::portal:
			return "for your portal";
		case wait_t::door:
			return "for the door";
		case wait_t::fizzler:
			return "for the fizzler";
		case wait_t::press:
			return "for your press";
		case wait_t::object:
			return "for the cube";
		case wait_t::join:
			return "for you";
		case wait_t::contact:
			return "for you to get in place";
		case wait_t::come_through:
			return "for you to come through";
		case wait_t::pass:
			return "for you to pass";
		case wait_t::bridge:
			return "for your bridge";
		case wait_t::funnel:
			return "for your funnel";
		case wait_t::gel:
			return "for the gel";
		case wait_t::way:
			return "for you to move";
		case wait_t::blocked:
			return "for the bridge to go";
		case wait_t::floor:
			return "for a floor";
		}
		return "for you";
	}

	const char* stands_for( wait_t wait ) noexcept {
		switch( wait ) {
		case wait_t::portal:
			return "Partner waits for your portals";
		case wait_t::way:
			return "You are in the partner's way";
		case wait_t::door:
			return "Partner waits at a shut door";
		case wait_t::blocked:
			return "A bridge is in the partner's way";
		case wait_t::floor:
			return "Partner has nothing to stand on";
		case wait_t::funnel:
			return "Partner waits for the funnel";
		case wait_t::contact:
			return "Partner waits for you to be in place";
		default:
			return nullptr;
		}
	}

	const char* waited_for( wait_t wait ) noexcept {
		return wait == wait_t::come_through ? "to let you through" : waits_for( wait );
	}

	const char* wait_name( wait_t wait ) noexcept {
		switch( wait ) {
		case wait_t::portal:
			return "Portal";
		case wait_t::door:
			return "Door";
		case wait_t::fizzler:
			return "Fizzler";
		case wait_t::press:
			return "Press";
		case wait_t::object:
			return "Object";
		case wait_t::join:
			return "Join";
		case wait_t::contact:
			return "Position";
		case wait_t::come_through:
			return "Hold";
		case wait_t::pass:
			return "Pass";
		case wait_t::bridge:
			return "Bridge";
		case wait_t::funnel:
			return "Funnel";
		case wait_t::gel:
			return "Gel";
		case wait_t::way:
			return "In the way";
		case wait_t::blocked:
			return "Bridge";
		case wait_t::floor:
			return "Floor";
		}
		return "Wait";
	}

	void meeting_label( meetings::kind_t kind, std::size_t number, std::size_t of, char* buffer, std::size_t size ) noexcept {
		const char* name = "Meeting point";
		switch( kind ) {
		case meetings::kind_t::airlock:
			name = "Airlock";
			break;
		case meetings::kind_t::hub_door:
			name = "Hub door";
			break;
		case meetings::kind_t::exit:
			name = "Exit";
			break;
		default:
			break;
		}
		if( of > 1 )
			std::snprintf( buffer, size, "%s %u", name, static_cast< unsigned >( number ) );
		else
			copy_text( buffer, size, name );
	}

	void record( log_t& log, const event_t& event ) noexcept {
		switch( event.m_kind ) {
		case kind_t::level:
			log          = { };
			log.m_orange = event.m_orange;
			return;
		case kind_t::meeting: {
			std::size_t kept{ };
			for( std::size_t index = 0; index < log.m_meeting_count; ++index ) {
				if( log.m_meetings[ index ].m_index < event.m_index )
					log.m_meetings[ kept++ ] = log.m_meetings[ index ];
			}
			log.m_meeting_count = kept;
			if( kept == max_meetings )
				return;
			meeting_row_t& row = log.m_meetings[ log.m_meeting_count++ ];
			row.m_index        = event.m_index;
			copy_text( row.m_name, sizeof( row.m_name ), event.m_name ? event.m_name : "" );
			row.m_ticks     = event.m_ticks;
			row.m_reference = event.m_reference;
			return;
		}
		case kind_t::waited:
			if( event.m_ticks >= min_wait_ticks && log.m_wait_count < max_waits )
				log.m_waits[ log.m_wait_count++ ] = { event.m_wait, event.m_ticks, event.m_reference };
			return;
		case kind_t::rewind: {
			std::size_t kept{ };
			for( std::size_t index = 0; index < log.m_meeting_count; ++index ) {
				if( log.m_meetings[ index ].m_ticks <= event.m_ticks )
					log.m_meetings[ kept++ ] = log.m_meetings[ index ];
			}
			log.m_meeting_count = kept;
			kept                = 0;
			for( std::size_t index = 0; index < log.m_wait_count; ++index ) {
				if( log.m_waits[ index ].m_at <= event.m_ticks )
					log.m_waits[ kept++ ] = log.m_waits[ index ];
			}
			log.m_wait_count = kept;
			return;
		}
		default:
			return;
		}
	}
}
