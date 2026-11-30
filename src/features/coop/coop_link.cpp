#include "coop_link.h"

#include "clock.h"
#include "text.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace p2sr::coop {
	namespace {
		bool plain_character( unsigned char value ) noexcept {
			return ( value >= 'a' && value <= 'z' ) || ( value >= 'A' && value <= 'Z' ) || ( value >= '0' && value <= '9' ) || value == '_' || value == '.' || value == '-';
		}

		int hex_value( char character ) noexcept {
			if( character >= '0' && character <= '9' )
				return character - '0';
			if( character >= 'A' && character <= 'F' )
				return character - 'A' + 10;
			if( character >= 'a' && character <= 'f' )
				return character - 'a' + 10;

			return -1;
		}

		// encode_token that also says whether all of text fit.
		std::size_t encode( const char* text, char* buffer, std::size_t size, bool& whole ) noexcept {
			static constexpr char digits[]{ "0123456789ABCDEF" };

			whole = false;
			if( !buffer || size == 0 )
				return 0;

			std::size_t written{ };
			const char* character = text ? text : "";
			for( ; *character; ++character ) {
				const auto        value = static_cast< unsigned char >( *character );
				const std::size_t need  = plain_character( value ) ? 1 : 3;
				if( written + need >= size )
					break;
				if( need == 1 ) {
					buffer[ written++ ] = *character;
				} else {
					buffer[ written++ ] = '%';
					buffer[ written++ ] = digits[ value >> 4 ];
					buffer[ written++ ] = digits[ value & 0xf ];
				}
			}

			buffer[ written ] = '\0';
			whole             = *character == '\0';
			return written;
		}

		// a whole number from minimum to maximum, nothing else around it.
		bool parse_number( const char* text, std::int64_t minimum, std::int64_t maximum, std::int64_t& value ) noexcept {
			if( !text || !text[ 0 ] )
				return false;

			const bool   negative = text[ 0 ] == '-';
			const char*  digit    = negative ? text + 1 : text;
			std::int64_t result{ };
			if( !*digit )
				return false;
			for( ; *digit; ++digit ) {
				if( *digit < '0' || *digit > '9' || result > 10000000000 )
					return false;
				result = result * 10 + ( *digit - '0' );
			}
			if( negative )
				result = -result;
			if( result < minimum || result > maximum )
				return false;

			value = result;
			return true;
		}

		bool parse_int( const char* text, std::int32_t minimum, std::int32_t& value ) noexcept {
			std::int64_t result{ };
			if( !parse_number( text, minimum, 0x7fffffff, result ) )
				return false;

			value = static_cast< std::int32_t >( result );
			return true;
		}

		bool parse_id( const char* text, std::uint32_t& value ) noexcept {
			std::int64_t result{ };
			if( !parse_number( text, 1, 0xffffffff, result ) )
				return false;

			value = static_cast< std::uint32_t >( result );
			return true;
		}

		// a PB time as a line carries it: -1 for none.
		std::int32_t line_time( std::int32_t ticks ) noexcept {
			return ticks == no_time || ticks < 0 ? -1 : ticks;
		}

		std::int32_t time_from_line( std::int32_t ticks ) noexcept {
			return ticks < 0 ? no_time : ticks;
		}
	}

	std::size_t encode_token( const char* text, char* buffer, std::size_t size ) noexcept {
		bool whole{ };
		return encode( text, buffer, size, whole );
	}

	bool decode_token( const char* token, char* buffer, std::size_t size ) noexcept {
		if( !token || !buffer || size == 0 )
			return false;

		std::size_t written{ };
		for( const char* character = token; *character; ++character ) {
			char value = *character;
			if( value == '%' ) {
				const int high = hex_value( character[ 1 ] );
				const int low  = high < 0 ? -1 : hex_value( character[ 2 ] );
				if( low < 0 )
					return false;
				value = static_cast< char >( high * 16 + low );
				character += 2;
			} else if( !plain_character( static_cast< unsigned char >( value ) ) ) {
				return false;
			}
			if( written + 1 >= size || value == '\0' )
				return false;
			buffer[ written++ ] = value;
		}

		buffer[ written ] = '\0';
		return true;
	}

	std::size_t format_sync_line( const sync_line_t& line, char* buffer, std::size_t size ) noexcept {
		if( !buffer || size == 0 )
			return 0;

		// the channel takes max_coop_line characters at most.
		const std::size_t limit   = size < max_coop_line + 1 ? size : max_coop_line + 1;
		int               written = -1;
		switch( line.m_kind ) {
		case sync_kind_t::start:
			written = std::snprintf( buffer, limit, "start %u %u %d %d", static_cast< unsigned >( line.m_session ), static_cast< unsigned >( line.m_attempt ), line.m_tick,
			                         line_time( line.m_pb_ticks ) );
			break;
		case sync_kind_t::split: {
			written = std::snprintf( buffer, limit, "split %u %u %d %d %d ", static_cast< unsigned >( line.m_session ), static_cast< unsigned >( line.m_attempt ), line.m_index,
			                         line.m_ticks, line_time( line.m_pb_ticks ) );
			if( written < 0 || static_cast< std::size_t >( written ) >= limit )
				break;
			const std::size_t name = encode_token( line.m_name, buffer + written, limit - static_cast< std::size_t >( written ) );
			written                = name ? written + static_cast< int >( name ) : -1;
			break;
		}
		case sync_kind_t::stop:
			written = std::snprintf( buffer, limit, "stop %u %u %d %d %d", static_cast< unsigned >( line.m_session ), static_cast< unsigned >( line.m_attempt ), line.m_ticks,
			                         line.m_finished ? 1 : 0, line.m_splits );
			break;
		}

		if( written < 0 || static_cast< std::size_t >( written ) >= limit ) {
			buffer[ 0 ] = '\0';
			return 0;
		}

		return static_cast< std::size_t >( written );
	}

	bool parse_sync_line( std::int32_t count, const char* const* arguments, sync_line_t& line ) noexcept {
		if( !arguments || count < 3 || !arguments[ 0 ] )
			return false;

		sync_line_t parsed{ };
		parsed.m_pb_ticks = no_time;
		if( !parse_id( arguments[ 1 ], parsed.m_session ) || !parse_id( arguments[ 2 ], parsed.m_attempt ) )
			return false;

		std::int32_t pb{ };
		std::int32_t finished{ };
		if( std::strcmp( arguments[ 0 ], "start" ) == 0 ) {
			parsed.m_kind = sync_kind_t::start;
			if( count != 5 || !parse_int( arguments[ 3 ], 0, parsed.m_tick ) || !parse_int( arguments[ 4 ], -1, pb ) )
				return false;
		} else if( std::strcmp( arguments[ 0 ], "split" ) == 0 ) {
			parsed.m_kind = sync_kind_t::split;
			if( count != 7 || !parse_int( arguments[ 3 ], 0, parsed.m_index ) || parsed.m_index >= static_cast< std::int32_t >( max_store_splits ) ||
			    !parse_int( arguments[ 4 ], 0, parsed.m_ticks ) || !parse_int( arguments[ 5 ], -1, pb ) ||
			    !decode_token( arguments[ 6 ], parsed.m_name, sizeof( parsed.m_name ) ) || !parsed.m_name[ 0 ] )
				return false;
		} else if( std::strcmp( arguments[ 0 ], "stop" ) == 0 ) {
			parsed.m_kind = sync_kind_t::stop;
			if( count != 6 || !parse_int( arguments[ 3 ], 0, parsed.m_ticks ) || !parse_int( arguments[ 4 ], 0, finished ) || finished > 1 ||
			    !parse_int( arguments[ 5 ], 0, parsed.m_splits ) || parsed.m_splits > static_cast< std::int32_t >( max_store_splits ) )
				return false;
			parsed.m_finished = finished == 1;
		} else {
			return false;
		}

		parsed.m_pb_ticks = time_from_line( pb );
		line              = parsed;
		return true;
	}

	std::size_t format_pb_setting( const char* map, std::int32_t pb_ticks, const split_t* splits, std::size_t count, char* buffer, std::size_t size ) noexcept {
		if( !buffer || size == 0 )
			return 0;

		const std::size_t limit = size < max_pb_setting + 1 ? size : max_pb_setting + 1;
		bool              whole{ };
		std::size_t       written = encode( map, buffer, limit, whole );
		const int         pb      = written && whole ? std::snprintf( buffer + written, limit - written, ",%d", line_time( pb_ticks ) ) : -1;
		if( pb < 0 || written + static_cast< std::size_t >( pb ) >= limit ) {
			buffer[ 0 ] = '\0';
			return 0;
		}

		written += static_cast< std::size_t >( pb );
		for( std::size_t index = 0; splits && index < count; ++index ) {
			char      time[ 16 ];
			const int length = std::snprintf( time, sizeof( time ), ",%d", line_time( splits[ index ].m_ticks ) );
			if( length < 0 || written + static_cast< std::size_t >( length ) >= limit )
				break;
			std::memcpy( buffer + written, time, static_cast< std::size_t >( length ) + 1 );
			written += static_cast< std::size_t >( length );
		}

		return written;
	}

	bool parse_pb_setting( const char* value, const char* map, std::int32_t& pb_ticks, std::int32_t* splits, std::size_t capacity, std::size_t& count ) noexcept {
		if( !value || !map || !map[ 0 ] )
			return false;

		// the map, then the times, comma separated.
		char        field[ max_pb_setting + 1 ];
		char        name[ max_store_map ];
		const char* cursor = value;
		std::size_t length = std::strcspn( cursor, "," );
		if( !cursor[ length ] || length >= sizeof( field ) )
			return false;
		std::memcpy( field, cursor, length );
		field[ length ] = '\0';
		if( !decode_token( field, name, sizeof( name ) ) || std::strcmp( name, map ) != 0 )
			return false;

		std::int32_t times[ max_store_splits + 1 ];
		std::size_t  parsed{ };
		cursor += length + 1;
		for( ;; ) {
			length = std::strcspn( cursor, "," );
			if( length == 0 || length >= 16 )
				return false;
			std::memcpy( field, cursor, length );
			field[ length ] = '\0';
			std::int32_t time{ };
			if( !parse_int( field, -1, time ) )
				return false;
			if( parsed < max_store_splits + 1 )
				times[ parsed++ ] = time_from_line( time );
			if( !cursor[ length ] )
				break;
			cursor += length + 1;
		}

		pb_ticks = times[ 0 ];
		count    = 0;
		for( std::size_t index = 1; index < parsed && count < capacity && splits; ++index )
			splits[ count++ ] = times[ index ];
		return true;
	}

	// ---- Link ------------------------------------------------------------------

	Link::~Link( ) {
		remove( );
	}

	bool Link::install( const link_sources_t& sources ) {
		remove( );
		if( !sources.m_events || !sources.m_timer || !sources.m_role || !sources.m_partner || !sources.m_send || !sources.m_set_setting || !sources.m_partner_setting )
			return false;

		m_sources = sources;
		if( !m_sources.m_session ) {
			// a new number each time the host's client starts; never 0.
			const auto now      = static_cast< std::uint32_t >( unix_time( ) );
			m_sources.m_session = now ? now : 1;
		}

		Events&    events = *m_sources.m_events;
		const bool added  = events.add_listener< map_loaded_event_t >( &on_map_loaded, this ) && events.add_listener< level_end_event_t >( &on_level_end, this ) &&
		                   events.add_listener< timer_start_event_t >( &on_timer_start, this ) && events.add_listener< timer_split_event_t >( &on_timer_split, this ) &&
		                   events.add_listener< timer_finish_event_t >( &on_timer_finish, this ) && events.add_listener< timer_reset_event_t >( &on_timer_reset, this );
		if( !added )
			remove( );

		return added;
	}

	void Link::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		m_sources        = { };
		m_role           = coop_role_t::none;
		m_host           = { };
		m_guest          = { };
		m_in_level       = false;
		m_lines          = 0;
		m_dropped        = 0;
		m_published[ 0 ] = '\0';
		clear_partner_pb( );
	}

	std::int32_t Link::partner_delta( std::size_t index ) const noexcept {
		const timer::Timer* timer = m_sources.m_timer;
		if( !timer || index >= timer->split_count( ) )
			return no_time;

		return timer::delta( timer->splits( )[ index ].m_split.m_ticks, partner_pb_split( index ) );
	}

	bool Link::linked( coop_role_t role ) const {
		return m_sources.m_events && m_enabled.load( std::memory_order_relaxed ) && m_sources.m_role( m_sources.m_context ) == role &&
		       m_sources.m_partner( m_sources.m_context ) == coop_partner_t::p2sr;
	}

	void Link::follow_role( ) {
		const coop_role_t role = m_sources.m_role( m_sources.m_context );
		if( role == m_role )
			return;

		// a new connection: nothing of the last one's attempts carries over,
		// but the host's attempt numbers keep counting up.
		m_role                      = role;
		const std::uint32_t attempt = m_host.m_attempt;
		m_host                      = { };
		m_host.m_attempt            = attempt;
		m_guest                     = { };
		clear_partner_pb( );
	}

	void Link::clear_partner_pb( ) {
		m_partner_pb          = no_time;
		m_partner_split_count = 0;
	}

	// ---- the host ------------------------------------------------------------------

	bool Link::host_send( const sync_line_t& line ) {
		char text[ max_coop_line + 1 ];
		if( !format_sync_line( line, text, sizeof( text ) ) || !m_sources.m_send( m_sources.m_context, text ) )
			return false;

		++m_lines;
		return true;
	}

	// the guest gets the attempt from its start on: a start the guest
	// couldn't have yet (the partner wasn't known) goes out with the next
	// line, while the attempt still runs.
	void Link::host_flush( ) {
		if( !linked( coop_role_t::host ) || !m_host.m_attempt )
			return;

		const timer::Timer& timer = *m_sources.m_timer;
		sync_line_t         line{ };
		line.m_session = m_sources.m_session;
		line.m_attempt = m_host.m_attempt;
		if( !m_host.m_start_sent ) {
			if( !m_host.m_running )
				return;
			line.m_kind     = sync_kind_t::start;
			line.m_tick     = m_host.m_start_tick;
			line.m_pb_ticks = m_host.m_pb_ticks;
			if( !host_send( line ) )
				return;
			m_host.m_start_sent = true;
		}

		for( ; m_host.m_splits_sent < timer.split_count( ); ++m_host.m_splits_sent ) {
			const timer::live_split_t& split = timer.splits( )[ m_host.m_splits_sent ];
			line.m_kind                      = sync_kind_t::split;
			line.m_index                     = static_cast< std::int32_t >( m_host.m_splits_sent );
			line.m_ticks                     = split.m_split.m_ticks;
			line.m_pb_ticks                  = split.m_pb_delta == no_time ? no_time : split.m_split.m_ticks - split.m_pb_delta;
			copy_text( line.m_name, split.m_split.m_name );
			if( !host_send( line ) )
				return;
		}
	}

	void Link::host_stop( std::int32_t ticks, bool finished ) {
		// an attempt the guest never got the start of stays the guest's own:
		// sent now, it would only arrive after the guest recorded it.
		if( !m_host.m_running )
			return;

		m_host.m_running = false;
		if( !m_host.m_start_sent || m_host.m_stop_sent )
			return;

		host_flush( );
		if( !linked( coop_role_t::host ) )
			return;

		sync_line_t line{ };
		line.m_kind        = sync_kind_t::stop;
		line.m_session     = m_sources.m_session;
		line.m_attempt     = m_host.m_attempt;
		line.m_ticks       = ticks;
		line.m_finished    = finished;
		line.m_splits      = static_cast< std::int32_t >( m_host.m_splits_sent );
		m_host.m_stop_sent = host_send( line );
	}

	// ---- the guest -----------------------------------------------------------------

	bool Link::receive( std::int32_t count, const char* const* arguments ) {
		if( !m_sources.m_events )
			return false;

		follow_role( );
		sync_line_t line{ };
		if( !linked( coop_role_t::guest ) || !parse_sync_line( count, arguments, line ) )
			return false;

		// the run id: a new host session starts over, an older attempt's
		// line, or one of an attempt whose level already ended, is stale.
		guest_attempt_t& attempt = m_guest;
		if( !attempt.m_known || line.m_session != attempt.m_session || line.m_attempt > attempt.m_attempt ) {
			attempt           = { };
			attempt.m_known   = true;
			attempt.m_session = line.m_session;
			attempt.m_attempt = line.m_attempt;
			clear_partner_pb( );
		} else if( line.m_attempt < attempt.m_attempt || attempt.m_closed ) {
			++m_dropped;
			return false;
		}

		switch( line.m_kind ) {
		case sync_kind_t::start:
			attempt.m_start      = true;
			attempt.m_start_tick = line.m_tick;
			m_partner_pb         = line.m_pb_ticks;
			break;
		case sync_kind_t::split: {
			const auto     index = static_cast< std::size_t >( line.m_index );
			guest_split_t& split = attempt.m_splits[ index ];
			split.m_received     = true;
			split.m_ticks        = line.m_ticks;
			copy_text( split.m_name, line.m_name );
			for( ; m_partner_split_count < index; ++m_partner_split_count )
				m_partner_splits[ m_partner_split_count ] = no_time;
			m_partner_splits[ index ] = line.m_pb_ticks;
			if( m_partner_split_count < index + 1 )
				m_partner_split_count = index + 1;
			break;
		}
		case sync_kind_t::stop:
			attempt.m_stop          = true;
			attempt.m_stop_ticks    = line.m_ticks;
			attempt.m_stop_finished = line.m_finished;
			attempt.m_stop_splits   = line.m_splits;
			break;
		}

		++m_lines;
		guest_advance( );
		return true;
	}

	void Link::guest_advance( ) {
		guest_attempt_t& attempt = m_guest;
		timer::Timer&    timer   = *m_sources.m_timer;
		if( !attempt.m_known || attempt.m_closed )
			return;

		// a start that came while the guest was still loading waits for its level.
		if( attempt.m_start && !attempt.m_start_applied ) {
			if( !m_in_level )
				return;
			attempt.m_start_applied = true;
			timer.follow_start( attempt.m_start_tick );
		}
		if( !attempt.m_start_applied )
			return;

		for( ; attempt.m_applied < attempt.m_splits.size( ) && attempt.m_splits[ attempt.m_applied ].m_received; ++attempt.m_applied )
			timer.follow_split( attempt.m_splits[ attempt.m_applied ].m_name, attempt.m_splits[ attempt.m_applied ].m_ticks );

		if( attempt.m_stop && !attempt.m_stop_applied && attempt.m_applied >= static_cast< std::size_t >( attempt.m_stop_splits ) ) {
			attempt.m_stop_applied = true;
			timer.follow_stop( attempt.m_stop_ticks, attempt.m_stop_finished );
		}
	}

	// ---- the PB --------------------------------------------------------------------

	void Link::publish_pb( ) {
		const timer::Timer& timer = *m_sources.m_timer;
		const coop_role_t   role  = m_sources.m_role( m_sources.m_context );
		if( !timer.map( )[ 0 ] || !linked( role ) )
			return;

		char value[ max_pb_setting + 1 ];
		if( !format_pb_setting( timer.map( ), timer.pb_ticks( ), timer.pb_splits( ), timer.pb_split_count( ), value, sizeof( value ) ) ||
		    std::strcmp( value, m_published ) == 0 )
			return;
		if( m_sources.m_set_setting( m_sources.m_context, pb_setting, value ) )
			copy_text( m_published, value );
	}

	void Link::read_partner_pb( ) {
		const timer::Timer& timer = *m_sources.m_timer;
		if( !linked( coop_role_t::host ) || !timer.map( )[ 0 ] )
			return;

		std::int32_t pb{ };
		std::size_t  count{ };
		if( parse_pb_setting( m_sources.m_partner_setting( m_sources.m_context, pb_setting ), timer.map( ), pb, m_partner_splits.data( ), m_partner_splits.size( ), count ) ) {
			m_partner_pb          = pb;
			m_partner_split_count = count;
		} else {
			clear_partner_pb( );
		}
	}

	// ---- events --------------------------------------------------------------------

	void Link::on_map_loaded( void* context, const map_loaded_event_t& ) {
		auto* link = static_cast< Link* >( context );
		link->follow_role( );
		link->m_in_level = true;
		link->guest_advance( );
	}

	void Link::on_level_end( void* context, const level_end_event_t& ) {
		auto* link = static_cast< Link* >( context );
		link->follow_role( );
		link->m_in_level = false;

		// the guest's timer ended the attempt with the level; whatever of it
		// still comes is stale. a start still waiting for its level stays.
		if( link->m_guest.m_start_applied )
			link->m_guest.m_closed = true;
	}

	void Link::on_timer_start( void* context, const timer_start_event_t& event ) {
		auto* link = static_cast< Link* >( context );
		if( event.m_timer != timer_kind_t::challenge_mode )
			return;

		link->follow_role( );
		link->publish_pb( );
		if( link->m_role != coop_role_t::host )
			return;

		// every attempt of the host gets the next number, linked or not, so
		// the guest never takes a line of an older one.
		host_attempt_t& host = link->m_host;
		++host.m_attempt;
		host.m_running     = true;
		host.m_start_tick  = event.m_tick;
		host.m_pb_ticks    = link->m_sources.m_timer->pb_ticks( );
		host.m_start_sent  = false;
		host.m_splits_sent = 0;
		host.m_stop_sent   = false;
		link->read_partner_pb( );
		link->host_flush( );
	}

	void Link::on_timer_split( void* context, const timer_split_event_t& event ) {
		auto* link = static_cast< Link* >( context );
		if( event.m_timer != timer_kind_t::challenge_mode || link->m_role != coop_role_t::host )
			return;

		link->publish_pb( );
		link->read_partner_pb( );
		link->host_flush( );
	}

	void Link::on_timer_finish( void* context, const timer_finish_event_t& event ) {
		auto* link = static_cast< Link* >( context );
		if( event.m_timer == timer_kind_t::challenge_mode && link->m_role == coop_role_t::host )
			link->host_stop( event.m_ticks, true );
	}

	void Link::on_timer_reset( void* context, const timer_reset_event_t& event ) {
		auto* link = static_cast< Link* >( context );
		if( event.m_timer == timer_kind_t::challenge_mode && link->m_role == coop_role_t::host )
			link->host_stop( event.m_ticks, false );
	}

	void Link::print_status( print_fn_t print, void* context ) const {
		if( !print || !m_sources.m_events )
			return;

		const coop_role_t    role    = m_sources.m_role( m_sources.m_context );
		const coop_partner_t partner = m_sources.m_partner( m_sources.m_context );
		char                 line[ 200 ];
		if( role == coop_role_t::none )
			std::snprintf( line, sizeof( line ), "[p2sr]   coop link: not in coop" );
		else if( partner != coop_partner_t::p2sr )
			std::snprintf( line, sizeof( line ), "[p2sr]   coop link: partner %s, each player times alone", coop_partner_name( partner ) );
		else if( !m_enabled.load( std::memory_order_relaxed ) )
			std::snprintf( line, sizeof( line ), "[p2sr]   coop link: off, each player times alone" );
		else if( role == coop_role_t::host )
			std::snprintf( line, sizeof( line ), "[p2sr]   coop link: host, attempt %u, %u lines sent, partner PB %s", static_cast< unsigned >( m_host.m_attempt ),
			               static_cast< unsigned >( m_lines ), m_partner_pb == no_time ? "unknown" : "known" );
		else
			std::snprintf( line, sizeof( line ), "[p2sr]   coop link: guest, following the host's attempt %u, %u lines taken, %u stale, partner PB %s",
			               static_cast< unsigned >( m_guest.m_attempt ), static_cast< unsigned >( m_lines ), static_cast< unsigned >( m_dropped ),
			               m_partner_pb == no_time ? "unknown" : "known" );
		print( context, line );
	}
}
