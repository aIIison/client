#include "timing_messages.h"

#include <cstdio>
#include <cstring>
#include <string>

// writes and reads the timing messages. all are text but the clamped frames, of which there can be thousands.
namespace p2sr::demos::stamp {
	namespace {
		double milliseconds( double seconds ) noexcept {
			return seconds * 1000.0;
		}

		void put_float( MessageWriter& message, float value ) noexcept {
			std::uint32_t bits{ };
			std::memcpy( &bits, &value, sizeof( bits ) );
			message.u32( bits );
		}

		bool read_float( message_reader_t& reader, float& value ) noexcept {
			return reader.bytes( &value, sizeof( value ) );
		}

		// NaN is the same as NaN here: fps_max can be one, and would change on every frame.
		bool same_value( float one, float other ) noexcept {
			return std::memcmp( &one, &other, sizeof( one ) ) == 0;
		}
	}

	// -- clamped frames --

	MessageWriter clamped_frames( bool paused, const clamped_frame_t* frames, std::size_t count ) noexcept {
		MessageWriter out = message( message_clamped_frames );
		out.byte( paused ? 1 : 0 );
		out.byte( static_cast< std::uint8_t >( count ) );

		for( std::size_t index = 0; index < count; ++index ) {
			out.u32( static_cast< std::uint32_t >( frames[ index ].m_tick ) );
			put_float( out, frames[ index ].m_passed );
			put_float( out, frames[ index ].m_counted );
		}

		return out;
	}

	namespace {
		// "at tick <n>, <ms> ms counted as <ms> ms (<floor or ceiling>)", and "while paused".
		bool read_clamped( message_reader_t& reader, bool paused, std::string& item ) {
			std::uint32_t tick{ };
			float         passed{ }, counted{ };

			if( !reader.u32( tick ) || !read_float( reader, passed ) || !read_float( reader, counted ) )
				return false;

			char text[ 160 ]{ };
			std::snprintf( text, sizeof( text ), "at tick %d, %.7g ms counted as %.7g ms (%s)%s",
			               static_cast< int >( tick ), milliseconds( passed ), milliseconds( counted ),
			               counted > passed ? "floor" : "ceiling", paused ? " while paused" : "" );
			item = text;

			return true;
		}

		bool clamped_entry( message_reader_t& reader, entry_t& entry ) {
			std::uint8_t paused{ }, count{ };

			if( !reader.byte( paused ) || !reader.byte( count ) )
				return false;

			for( std::uint8_t index = 0; index < count; ++index ) {
				std::string item;

				if( !read_clamped( reader, paused != 0, item ) )
					return false;

				entry.m_value += ( index ? "; " : "" ) + item;
			}

			entry.m_name = "clamped frames";

			return true;
		}
	}

	// -- what a frame is counted under --

	bool frame_setup_t::operator==( const frame_setup_t& other ) const noexcept {
		const bool same_flags = m_cap_known == other.m_cap_known && m_cap_lifted == other.m_cap_lifted &&
		                        m_limits_known == other.m_limits_known && m_floor == other.m_floor;

		return same_flags && same_value( m_cap, other.m_cap ) && same_value( m_step, other.m_step ) &&
		       same_value( m_pacing, other.m_pacing );
	}

	namespace {
		// "none", or the length in milliseconds.
		void length_text( char* out, std::size_t size, float seconds ) noexcept {
			if( seconds == 0.0f )
				std::snprintf( out, size, "none" );
			else
				std::snprintf( out, size, "%.7g ms", milliseconds( seconds ) );
		}

		// "fps_max <n>[ lifted for a load], 1 ms floor <on, off or unknown>, fixed step <n>, forced pacing <n>".
		void setup_text( char* out, std::size_t size, const frame_setup_t& setup ) noexcept {
			char cap[ 32 ]{ "unknown" };

			if( setup.m_cap_known )
				std::snprintf( cap, sizeof( cap ), "%.7g", static_cast< double >( setup.m_cap ) );

			char step[ 32 ]{ }, pacing[ 32 ]{ };
			length_text( step, sizeof( step ), setup.m_step );
			length_text( pacing, sizeof( pacing ), setup.m_pacing );

			const char* known_floor = setup.m_floor ? "on" : "off";

			std::snprintf( out, size, "fps_max %s%s, 1 ms floor %s, fixed step %s, forced pacing %s", cap,
			               setup.m_cap_lifted ? " lifted for a load" : "",
			               setup.m_limits_known ? known_floor : "unknown", step, pacing );
		}
	}

	MessageWriter frame_setup( const frame_setup_t& setup ) noexcept {
		char text[ 200 ]{ };
		setup_text( text, sizeof( text ), setup );

		return text_message( message_frame_setup, text );
	}

	MessageWriter first_frame( const first_frame_t& frame ) noexcept {
		char counted[ 80 ]{ "the engine's time unknown" };

		if( frame.m_known )
			std::snprintf( counted, sizeof( counted ), "%.7g ms to the engine, counted as %.7g ms",
			               milliseconds( frame.m_passed ), milliseconds( frame.m_counted ) );

		char setup[ 200 ]{ };
		setup_text( setup, sizeof( setup ), frame.m_setup );

		char text[ 360 ]{ };
		std::snprintf( text, sizeof( text ), "at tick %d: %.7g ms passed, %s; %s", static_cast< int >( frame.m_tick ),
		               milliseconds( frame.m_real ), counted, setup );

		return text_message( message_first_frame, text );
	}

	// -- the game's speed --

	namespace {
		// "<speed>, <n> ticks in <ms> ms after tick <n>".
		void span_text( char* out, std::size_t size, const tick_span_t& span, float interval ) noexcept {
			std::snprintf( out, size, "%.4f, %d ticks in %.3f ms after tick %d", speed_of( span, interval ),
			               static_cast< int >( span.m_ticks ), milliseconds( span.m_seconds ),
			               static_cast< int >( span.m_after ) );
		}
	}

	MessageWriter speed_departure( const speed_departure_t& departure, float interval ) noexcept {
		char worst[ 100 ]{ }, whole[ 100 ]{ };
		span_text( worst, sizeof( worst ), departure.m_worst, interval );
		span_text( whole, sizeof( whole ), departure.m_whole, interval );

		char text[ 280 ]{ };
		std::snprintf( text, sizeof( text ), "%s; all of it %s; a tick is %.7g ms", worst, whole,
		               milliseconds( interval ) );

		return text_message( message_speed, text );
	}

	MessageWriter measured_speed( const SpeedMeter& meter, float interval, bool server ) noexcept {
		if( meter.total( ).m_ticks == 0 )
			return text_message( message_measured_speed, "nothing: no play after a level's first 60 ticks" );

		char total[ 100 ]{ };
		span_text( total, sizeof( total ), meter.total( ), interval );

		char text[ 240 ]{ };
		std::snprintf( text, sizeof( text ), "%s, %u departures; a tick is %.7g ms, by the %s", total,
		               static_cast< unsigned >( meter.departures( ) ), milliseconds( interval ),
		               server ? "server's ticks" : "guest's own ticks" );

		return text_message( message_measured_speed, text );
	}

	// -- a pause --

	namespace {
		const char* side_text( coop_role_t role ) noexcept {
			switch( role ) {
			case coop_role_t::host:
				return "host";

			case coop_role_t::guest:
				return "guest";

			case coop_role_t::none:
				break;
			}

			return "single player";
		}

		// "fullgame timer counts pauses here, <n> ticks credited", or why it doesn't.
		void credit_text( char* out, std::size_t size, const pause_part_t& part ) noexcept {
			if( !part.m_fullgame )
				std::snprintf( out, size, "no fullgame run" );
			else
				std::snprintf( out, size, "fullgame timer %s, %d ticks credited",
				               part.m_policy ? "counts pauses here" : "doesn't count pauses here",
				               static_cast< int >( part.m_credited ) );
		}
	}

	MessageWriter pause_part( const pause_part_t& part, bool goes_on ) noexcept {
		// a guest doesn't see the server's ticks.
		char idle[ 32 ]{ "unknown" };

		if( part.m_server )
			std::snprintf( idle, sizeof( idle ), "%u", static_cast< unsigned >( part.m_idle_ticks ) );

		char credit[ 96 ]{ };
		credit_text( credit, sizeof( credit ), part );

		char text[ 400 ]{ };
		std::snprintf( text, sizeof( text ), "at tick %d: %.3f ms, %s idle server ticks; %s%s; by %s, %s%s%s",
		               static_cast< int >( part.m_tick ), milliseconds( part.m_seconds ), idle, credit,
		               part.m_challenge ? "; the challenge timer stood still" : "",
		               part.m_cause ? part.m_cause : "an unknown cause", side_text( part.m_role ),
		               part.m_earlier ? "; it was on before" : "", goes_on ? "; it goes on" : "" );

		return text_message( message_pause_part, text );
	}

	// -- reading --

	bool timing_entry( std::uint8_t type, message_reader_t& reader, entry_t& entry ) {
		switch( type ) {
		case message_clamped_frames:
			return clamped_entry( reader, entry );

		case message_frame_setup:
			entry.m_name = "frame setup";
			break;

		case message_first_frame:
			entry.m_name = "first frame";
			break;

		case message_speed:
			entry.m_name = "speed";
			break;

		case message_measured_speed:
			entry.m_name = "speed measured";
			break;

		case message_pause_part:
			entry.m_name = "pause measured";
			break;

		default:
			return false;
		}

		return reader.text( entry.m_value );
	}
}
