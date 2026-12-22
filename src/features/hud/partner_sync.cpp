#include "partner_sync.h"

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
		case wait_t::jump:
			return "for your jump";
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
		case wait_t::come_through:
			return "Partner keeps this for you";
		case wait_t::jump:
			return "Partner waits for your jump";
		default:
			return nullptr;
		}
	}

	const char* fell_for( wait_t wait ) noexcept {
		switch( wait ) {
		case wait_t::portal:
			return "Partner fell: no portals";
		case wait_t::way:
			return "Partner fell: you were in its way";
		case wait_t::door:
			return "Partner fell: the door was shut";
		case wait_t::blocked:
			return "Partner fell: a bridge was in its way";
		case wait_t::floor:
			return "Partner fell: nothing to stand on";
		case wait_t::funnel:
			return "Partner fell: no funnel";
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
		case wait_t::jump:
			return "Jump";
		}
		return "Wait";
	}

	void record( log_t& log, const event_t& event ) noexcept {
		switch( event.m_kind ) {
		case kind_t::level:
			log = { };
			return;
		case kind_t::waited:
			if( event.m_ticks >= min_wait_ticks && log.m_wait_count < max_waits )
				log.m_waits[ log.m_wait_count++ ] = { event.m_wait, event.m_ticks, event.m_reference };
			return;
		case kind_t::rewind: {
			std::size_t kept{ };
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
