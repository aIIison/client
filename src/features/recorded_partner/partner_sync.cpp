#include "partner_sync.h"

#include <cstdio>

// the partner's lines about its waits and falls, and the log of the level's waits.
namespace p2sr::partner_sync {
	const char* waits_line( wait_t wait ) noexcept {
		switch( wait ) {
		case wait_t::portal:
			return "Waiting for your portals";
		case wait_t::door:
			return "Waiting for the door";
		case wait_t::fizzler:
			return "Waiting for the fizzler";
		case wait_t::press:
			return "Waiting for your press";
		case wait_t::object:
			return "Waiting for the cube";
		case wait_t::contact:
			return "Waiting for you to get in place";
		case wait_t::come_through:
			return "Keeping this for you";
		case wait_t::pass:
			return "Waiting for you to pass";
		case wait_t::bridge:
			return "Waiting for your bridge";
		case wait_t::funnel:
			return "Waiting for the funnel";
		case wait_t::gel:
			return "Waiting for the gel";
		case wait_t::way:
			return "You're in my way";
		case wait_t::blocked:
			return "A bridge is in my way";
		case wait_t::floor:
			return "I have nothing to stand on";
		case wait_t::jump:
			return "Waiting for your jump";
		}

		return nullptr;
	}

	const char* fell_line( wait_t wait ) noexcept {
		switch( wait ) {
		case wait_t::portal:
			return "Fell, no portals";
		case wait_t::way:
			return "Fell, you were in my way";
		case wait_t::door:
			return "Fell, the door was shut";
		case wait_t::blocked:
			return "Fell, a bridge was in my way";
		case wait_t::floor:
			return "Fell, nothing to stand on";
		case wait_t::funnel:
			return "Fell, no funnel";
		default:
			return nullptr;
		}
	}

	const char* recovery_line( recovery_line_t line ) noexcept {
		switch( line ) {
		case recovery_line_t::again:
			return "Trying that again";
		case recovery_line_t::rests:
			return "I can't go on from here. Restart level gets us both going";
		case recovery_line_t::comes:
			return "Coming back for you";
		}

		return nullptr;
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

	// -- which line is said --

	namespace {
		void write_line( const char* runner, const char* line, char* text, std::size_t size ) noexcept {
			std::snprintf( text, size, "%s: %s", runner && runner[ 0 ] ? runner : "Partner", line );
		}
	}

	void Lines::waits( std::int32_t tick ) noexcept {
		// a new wait: every line can come again.
		if( tick - m_waited_at >= min_wait_ticks )
			m_said = 0;

		m_waited_at = tick;
	}

	bool Lines::say( const char* runner, wait_t wait, bool fell, char* text, std::size_t size ) noexcept {
		const std::uint32_t bit  = 1u << ( static_cast< std::uint32_t >( wait ) + ( fell ? 16u : 0u ) );
		const char*         line = fell ? fell_line( wait ) : waits_line( wait );

		// does it have one, not said yet?
		if( !line || ( m_said & bit ) != 0 )
			return false;

		m_said |= bit;
		write_line( runner, line, text, size );

		return true;
	}

	bool Lines::say( const char* runner, recovery_line_t line, char* text, std::size_t size ) noexcept {
		const std::uint32_t bit = 1u << static_cast< std::uint32_t >( line );

		if( ( m_recovery_said & bit ) != 0 )
			return false;

		m_recovery_said |= bit;
		write_line( runner, recovery_line( line ), text, size );

		return true;
	}

	// -- the level's log --

	namespace {
		// one of min_wait_ticks or more, while there is room.
		void add( log_t& log, const event_t& event ) noexcept {
			if( event.m_ticks < min_wait_ticks || log.m_wait_count >= max_waits )
				return;

			wait_row_t& row = log.m_waits[ log.m_wait_count++ ];
			row.m_wait      = event.m_wait;
			row.m_ticks     = event.m_ticks;
			row.m_at        = event.m_reference;
		}

		// back to a time of our run: what came after goes.
		void rewind( log_t& log, std::int32_t time ) noexcept {
			std::size_t kept{ };

			for( std::size_t index = 0; index < log.m_wait_count; ++index ) {
				if( log.m_waits[ index ].m_at <= time )
					log.m_waits[ kept++ ] = log.m_waits[ index ];
			}

			log.m_wait_count = kept;
		}
	}

	void record( log_t& log, const event_t& event ) noexcept {
		switch( event.m_kind ) {
		case kind_t::level:
			log = { };
			return;
		case kind_t::waited:
			add( log, event );
			return;
		case kind_t::rewind:
			rewind( log, event.m_ticks );
			return;
		}
	}
}
