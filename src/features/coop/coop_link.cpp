#include "coop_link.h"

#include "clock.h"
#include "host_swap.h"
#include "text.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace p2sr::coop {
	namespace {
		bool plain_character( unsigned char value ) noexcept {
			return ( value >= 'a' && value <= 'z' ) || ( value >= 'A' && value <= 'Z' ) ||
			       ( value >= '0' && value <= '9' ) || value == '_' || value == '.' || value == '-';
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
		bool parse_number( const char* text, std::int64_t minimum, std::int64_t maximum,
		                   std::int64_t& value ) noexcept {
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

		// a line's last word, text as one token, after the written characters
		// of buffer; the new length, or -1 when nothing of it fits (a split's
		// name is cut to fit instead).
		int append_token( const char* text, char* buffer, std::size_t limit, int written ) noexcept {
			if( written < 0 || static_cast< std::size_t >( written ) >= limit )
				return -1;

			const std::size_t token = encode_token( text, buffer + written,
			                                        limit - static_cast< std::size_t >( written ) );
			return token ? written + static_cast< int >( token ) : -1;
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
			written = std::snprintf( buffer, limit, "start %u %u %d %d", static_cast< unsigned >( line.m_session ),
			                         static_cast< unsigned >( line.m_attempt ), line.m_tick,
			                         line_time( line.m_pb_ticks ) );
			break;
		case sync_kind_t::split:
			written = std::snprintf( buffer, limit, "split %u %u %d %d %d ", static_cast< unsigned >( line.m_session ),
			                         static_cast< unsigned >( line.m_attempt ), line.m_index, line.m_ticks,
			                         line_time( line.m_pb_ticks ) );
			written = append_token( line.m_name, buffer, limit, written );
			break;
		case sync_kind_t::stop:
			written = std::snprintf( buffer, limit, "stop %u %u %d %d %d", static_cast< unsigned >( line.m_session ),
			                         static_cast< unsigned >( line.m_attempt ), line.m_ticks, line.m_finished ? 1 : 0,
			                         line.m_splits );
			break;
		case sync_kind_t::fullgame_start:
			written = std::snprintf( buffer, limit, "fullgame_start %u %u %d ",
			                         static_cast< unsigned >( line.m_session ),
			                         static_cast< unsigned >( line.m_attempt ), line.m_tick );
			written = append_token( line.m_name, buffer, limit, written );
			break;
		case sync_kind_t::fullgame_split:
			written = std::snprintf( buffer, limit, "fullgame_split %u %u %d %d ",
			                         static_cast< unsigned >( line.m_session ),
			                         static_cast< unsigned >( line.m_attempt ), line.m_index, line.m_ticks );
			written = append_token( line.m_name, buffer, limit, written );
			break;
		case sync_kind_t::fullgame_level:
		case sync_kind_t::fullgame_resume:
			written = std::snprintf( buffer, limit, "%s %u %u %d %d %d ",
			                         line.m_kind == sync_kind_t::fullgame_level ? "fullgame_level" : "fullgame_resume",
			                         static_cast< unsigned >( line.m_session ),
			                         static_cast< unsigned >( line.m_attempt ), line.m_splits, line.m_ticks,
			                         line.m_tick );
			written = append_token( line.m_map, buffer, limit, written );
			break;
		case sync_kind_t::fullgame_stop:
			written = std::snprintf(
			    buffer, limit, "fullgame_stop %u %u %d %d %d", static_cast< unsigned >( line.m_session ),
			    static_cast< unsigned >( line.m_attempt ), line.m_ticks, line.m_finished ? 1 : 0, line.m_splits );
			break;
		case sync_kind_t::reset_progress:
			written = std::snprintf( buffer, limit, "reset_progress %u %u", static_cast< unsigned >( line.m_session ),
			                         static_cast< unsigned >( line.m_attempt ) );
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
			if( count != 7 || !parse_int( arguments[ 3 ], 0, parsed.m_index ) ||
			    parsed.m_index >= static_cast< std::int32_t >( max_store_splits ) ||
			    !parse_int( arguments[ 4 ], 0, parsed.m_ticks ) || !parse_int( arguments[ 5 ], -1, pb ) ||
			    !decode_token( arguments[ 6 ], parsed.m_name, sizeof( parsed.m_name ) ) || !parsed.m_name[ 0 ] )
				return false;
		} else if( std::strcmp( arguments[ 0 ], "stop" ) == 0 ) {
			parsed.m_kind = sync_kind_t::stop;
			if( count != 6 || !parse_int( arguments[ 3 ], 0, parsed.m_ticks ) ||
			    !parse_int( arguments[ 4 ], 0, finished ) || finished > 1 ||
			    !parse_int( arguments[ 5 ], 0, parsed.m_splits ) ||
			    parsed.m_splits > static_cast< std::int32_t >( max_store_splits ) )
				return false;
			parsed.m_finished = finished == 1;
		} else if( std::strcmp( arguments[ 0 ], "fullgame_start" ) == 0 ) {
			parsed.m_kind = sync_kind_t::fullgame_start;
			if( count != 5 || !parse_int( arguments[ 3 ], 0, parsed.m_tick ) ||
			    !decode_token( arguments[ 4 ], parsed.m_name, sizeof( parsed.m_name ) ) || !parsed.m_name[ 0 ] )
				return false;
		} else if( std::strcmp( arguments[ 0 ], "fullgame_split" ) == 0 ) {
			parsed.m_kind = sync_kind_t::fullgame_split;
			if( count != 6 || !parse_int( arguments[ 3 ], 0, parsed.m_index ) ||
			    parsed.m_index >= static_cast< std::int32_t >( max_store_splits ) ||
			    !parse_int( arguments[ 4 ], 0, parsed.m_ticks ) ||
			    !decode_token( arguments[ 5 ], parsed.m_name, sizeof( parsed.m_name ) ) || !parsed.m_name[ 0 ] )
				return false;
		} else if( std::strcmp( arguments[ 0 ], "fullgame_level" ) == 0 ||
		           std::strcmp( arguments[ 0 ], "fullgame_resume" ) == 0 ) {
			parsed.m_kind = std::strcmp( arguments[ 0 ], "fullgame_level" ) == 0 ? sync_kind_t::fullgame_level
			                                                                     : sync_kind_t::fullgame_resume;
			if( count != 7 || !parse_int( arguments[ 3 ], 0, parsed.m_splits ) ||
			    parsed.m_splits > static_cast< std::int32_t >( max_store_splits ) ||
			    !parse_int( arguments[ 4 ], 0, parsed.m_ticks ) || !parse_int( arguments[ 5 ], 0, parsed.m_tick ) ||
			    !decode_token( arguments[ 6 ], parsed.m_map, sizeof( parsed.m_map ) ) || !parsed.m_map[ 0 ] )
				return false;
		} else if( std::strcmp( arguments[ 0 ], "fullgame_stop" ) == 0 ) {
			parsed.m_kind = sync_kind_t::fullgame_stop;
			if( count != 6 || !parse_int( arguments[ 3 ], 0, parsed.m_ticks ) ||
			    !parse_int( arguments[ 4 ], 0, finished ) || finished > 1 ||
			    !parse_int( arguments[ 5 ], 0, parsed.m_splits ) ||
			    parsed.m_splits > static_cast< std::int32_t >( max_store_splits ) )
				return false;
			parsed.m_finished = finished == 1;
		} else if( std::strcmp( arguments[ 0 ], "reset_progress" ) == 0 ) {
			parsed.m_kind = sync_kind_t::reset_progress;
			if( count != 3 )
				return false;
		} else {
			return false;
		}

		parsed.m_pb_ticks = time_from_line( pb );
		line              = parsed;
		return true;
	}

	std::size_t format_pb_setting( const char* map, std::int32_t pb_ticks, const split_t* splits, std::size_t count,
	                               char* buffer, std::size_t size ) noexcept {
		if( !buffer || size == 0 )
			return 0;

		const std::size_t limit = size < max_pb_setting + 1 ? size : max_pb_setting + 1;
		bool              whole{ };
		std::size_t       written = encode( map, buffer, limit, whole );
		const int         pb =
            written && whole ? std::snprintf( buffer + written, limit - written, ",%d", line_time( pb_ticks ) ) : -1;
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

	bool parse_pb_setting( const char* value, const char* map, std::int32_t& pb_ticks, std::int32_t* splits,
	                       std::size_t capacity, std::size_t& count ) noexcept {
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

	// ---- the restart request ---------------------------------------------------

	const char* restart_answer_name( restart_answer_t answer ) noexcept {
		switch( answer ) {
		case restart_answer_t::done:
			return "done";
		case restart_answer_t::busy:
			return "busy";
		default:
			return "refused";
		}
	}

	bool parse_restart_answer( const char* text, restart_answer_t& answer ) noexcept {
		constexpr restart_answer_t answers[]{ restart_answer_t::done, restart_answer_t::busy,
		                                      restart_answer_t::refused };
		for( const restart_answer_t candidate : answers ) {
			if( text && std::strcmp( text, restart_answer_name( candidate ) ) == 0 ) {
				answer = candidate;
				return true;
			}
		}
		return false;
	}

	// ---- the guest's bookmark -------------------------------------------------

	const char* teleport_answer_name( coop_teleport_answer_t answer ) noexcept {
		switch( answer ) {
		case coop_teleport_answer_t::done:
			return "done";
		case coop_teleport_answer_t::refused:
			return "refused";
		case coop_teleport_answer_t::run_mode:
			return "run";
		case coop_teleport_answer_t::busy:
			return "busy";
		case coop_teleport_answer_t::failed:
			return "failed";
		default:
			return "off";
		}
	}

	bool parse_teleport_answer( const char* text, coop_teleport_answer_t& answer ) noexcept {
		constexpr coop_teleport_answer_t answers[]{ coop_teleport_answer_t::done,     coop_teleport_answer_t::refused,
		                                            coop_teleport_answer_t::run_mode, coop_teleport_answer_t::off,
		                                            coop_teleport_answer_t::busy,     coop_teleport_answer_t::failed };
		for( const coop_teleport_answer_t candidate : answers ) {
			if( text && std::strcmp( text, teleport_answer_name( candidate ) ) == 0 ) {
				answer = candidate;
				return true;
			}
		}
		return false;
	}

	std::size_t format_teleport_request( const char* id, const teleport_request_t& request, char* buffer,
	                                     std::size_t size ) noexcept {
		const vector_t& position = request.m_position;
		const vector_t& angles   = request.m_angles;
		const vector_t& velocity = request.m_velocity;
		const int       written  = std::snprintf( buffer, size, "%s %s %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f",
		                                          teleport_line_kind, id ? id : "", static_cast< double >( position.m_x ),
		                                          static_cast< double >( position.m_y ), static_cast< double >( position.m_z ),
		                                          static_cast< double >( angles.m_x ), static_cast< double >( angles.m_y ),
		                                          static_cast< double >( angles.m_z ), static_cast< double >( velocity.m_x ),
		                                          static_cast< double >( velocity.m_y ),
		                                          static_cast< double >( velocity.m_z ) );
		if( !id || written <= 0 || static_cast< std::size_t >( written ) >= size ||
		    static_cast< std::size_t >( written ) > max_coop_line ) {
			if( size > 0 )
				buffer[ 0 ] = '\0';
			return 0;
		}
		return static_cast< std::size_t >( written );
	}

	bool parse_teleport_request( std::int32_t count, const char* const* arguments, char* id, std::size_t id_size,
	                             teleport_request_t& request ) noexcept {
		if( count != 10 || !arguments || !arguments[ 0 ] || !id || id_size == 0 )
			return false;

		// the id: digits, one dot, digits.
		const char*       text   = arguments[ 0 ];
		const std::size_t length = std::strlen( text );
		const std::size_t before = std::strspn( text, "0123456789" );
		if( before == 0 || text[ before ] != '.' ||
		    std::strspn( text + before + 1, "0123456789" ) != length - before - 1 || before + 1 == length ||
		    length >= id_size )
			return false;

		float numbers[ 9 ]{ };
		for( std::size_t index = 0; index < 9; ++index ) {
			const char* word = arguments[ index + 1 ];
			// the number itself, the whole word (strtof would skip spaces).
			if( !word || !word[ 0 ] || !std::strchr( "+-.0123456789", word[ 0 ] ) )
				return false;
			char* end{ };
			numbers[ index ] = std::strtof( word, &end );
			if( end == word || *end || !std::isfinite( numbers[ index ] ) ||
			    std::fabs( numbers[ index ] ) > max_teleport_value )
				return false;
		}

		std::memcpy( id, text, length + 1 );
		request = { { numbers[ 0 ], numbers[ 1 ], numbers[ 2 ] },
		            { numbers[ 3 ], numbers[ 4 ], numbers[ 5 ] },
		            { numbers[ 6 ], numbers[ 7 ], numbers[ 8 ] } };
		return true;
	}

	// ---- Link ------------------------------------------------------------------

	Link::~Link( ) {
		remove( );
	}

	bool Link::install( const link_sources_t& sources ) {
		remove( );
		if( !sources.m_events || !sources.m_timer || !sources.m_role || !sources.m_partner || !sources.m_send ||
		    !sources.m_set_setting || !sources.m_partner_setting )
			return false;

		m_sources = sources;
		if( !m_sources.m_session ) {
			// a new number each time the host's client starts; never 0.
			const auto now      = static_cast< std::uint32_t >( unix_time( ) );
			m_sources.m_session = now ? now : 1;
		}

		Events&    events = *m_sources.m_events;
		const bool added  = events.add_listener< map_loaded_event_t >( &on_map_loaded, this ) &&
		                   events.add_listener< level_start_event_t >( &on_level_start, this ) &&
		                   events.add_listener< level_end_event_t >( &on_level_end, this ) &&
		                   events.add_listener< coop_level_resume_event_t >( &on_coop_resume, this ) &&
		                   events.add_listener< timer_start_event_t >( &on_timer_start, this ) &&
		                   events.add_listener< timer_split_event_t >( &on_timer_split, this ) &&
		                   events.add_listener< timer_finish_event_t >( &on_timer_finish, this ) &&
		                   events.add_listener< timer_reset_event_t >( &on_timer_reset, this ) &&
		                   events.add_listener< frame_event_t >( &on_frame, this );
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
		m_host_fullgame  = { };
		m_guest_fullgame = { };
		m_in_level       = false;
		m_lines          = 0;
		m_dropped        = 0;
		m_published[ 0 ] = '\0';
		m_mode_role      = coop_role_t::none;
		m_mode_sent      = false;
		m_mode_wait      = 0;
		m_host_mode      = false;
		m_mode_pending   = false;
		// the restart request.
		m_restart_ready        = false;
		m_restart_known        = false;
		m_restart_wait         = 0;
		m_restarts             = 0;
		m_restart_seen[ 0 ]    = '\0';
		m_restart_pending[ 0 ] = '\0';
		// the guest's bookmark.
		m_teleport_window       = 0.0f;
		m_teleport_window_count = 0;
		m_teleport_role         = coop_role_t::none;
		m_teleports             = 0;
		m_teleport_pending[ 0 ] = '\0';
		clear_partner_pb( );
	}

	std::int32_t Link::partner_delta( std::size_t index ) const noexcept {
		const timer::Timer* timer = m_sources.m_timer;
		if( !timer || index >= timer->split_count( ) )
			return no_time;

		return timer::delta( timer->splits( )[ index ].m_split.m_ticks, partner_pb_split( index ) );
	}

	bool Link::linked( coop_role_t role ) const {
		return m_enabled.load( std::memory_order_relaxed ) && connected( role );
	}

	bool Link::connected( coop_role_t role ) const {
		return m_sources.m_events && m_sources.m_role( m_sources.m_context ) == role &&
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
		fullgame_role_changed( );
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
			line.m_pb_ticks = split.m_pb_delta == no_time ? no_time : split.m_split.m_ticks - split.m_pb_delta;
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
		// the host's mode line, the link on or not.
		if( count >= 1 && arguments && arguments[ 0 ] && std::strcmp( arguments[ 0 ], mode_line_kind ) == 0 ) {
			if( !guest_take_mode( count - 1, arguments + 1 ) )
				return false;
			++m_lines;
			return true;
		}
		// the host's answer to a restart request, the link on or not.
		if( count >= 1 && arguments && arguments[ 0 ] && std::strcmp( arguments[ 0 ], restart_line_kind ) == 0 ) {
			if( !guest_take_restart( count - 1, arguments + 1 ) )
				return false;
			++m_lines;
			return true;
		}
		// the host's answer to a bookmark load, the link on or not.
		if( count >= 1 && arguments && arguments[ 0 ] && std::strcmp( arguments[ 0 ], teleport_line_kind ) == 0 ) {
			if( !guest_take_teleport( count - 1, arguments + 1 ) )
				return false;
			++m_lines;
			return true;
		}
		// a host spawn line goes to the spawn fix as it is, the link on or not.
		if( count >= 1 && arguments && arguments[ 0 ] && std::strcmp( arguments[ 0 ], spawn_line_kind ) == 0 ) {
			if( !connected( coop_role_t::guest ) || !m_spawn_listener ||
			    !m_spawn_listener( m_spawn_context, count - 1, arguments + 1 ) )
				return false;
			++m_lines;
			return true;
		}
		if( !linked( coop_role_t::guest ) )
			return false;
		// a host swap line goes to the swap as it is.
		if( count >= 1 && arguments && arguments[ 0 ] && std::strcmp( arguments[ 0 ], swap_line_kind ) == 0 ) {
			if( !m_swap_listener || !m_swap_listener( m_swap_context, count - 1, arguments + 1 ) )
				return false;
			++m_lines;
			return true;
		}
		sync_line_t line{ };
		if( !parse_sync_line( count, arguments, line ) )
			return false;
		// a reset belongs to no attempt: it is answered whenever it comes.
		if( line.m_kind == sync_kind_t::reset_progress ) {
			char answer[ 32 ];
			reset_answer( line.m_session, line.m_attempt, answer, sizeof( answer ) );
			m_sources.m_set_setting( m_sources.m_context, reset_setting, answer );
			if( m_reset_listener )
				m_reset_listener( m_reset_context );
			++m_lines;
			return true;
		}
		if( line.m_kind >= sync_kind_t::fullgame_start )
			return guest_fullgame_receive( line );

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
		default:
			return false;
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

		for( ; attempt.m_applied < attempt.m_splits.size( ) && attempt.m_splits[ attempt.m_applied ].m_received;
		     ++attempt.m_applied )
			timer.follow_split( attempt.m_splits[ attempt.m_applied ].m_name,
			                    attempt.m_splits[ attempt.m_applied ].m_ticks );

		if( attempt.m_stop && !attempt.m_stop_applied &&
		    attempt.m_applied >= static_cast< std::size_t >( attempt.m_stop_splits ) ) {
			attempt.m_stop_applied = true;
			timer.follow_stop( attempt.m_stop_ticks, attempt.m_stop_finished );
		}
	}

	// ---- fullgame runs ---------------------------------------------------------------

	// as host_flush: a guest known only mid-run gets the start, every split
	// and the latest level line with the next line.
	void Link::host_fullgame_flush( ) {
		const fullgame::Timer* timer = m_sources.m_fullgame;
		host_fullgame_t&       host  = m_host_fullgame;
		if( !timer || !linked( coop_role_t::host ) || !host.m_attempt )
			return;

		sync_line_t line{ };
		line.m_session = m_sources.m_session;
		line.m_attempt = host.m_attempt;
		if( !host.m_start_sent ) {
			if( !host.m_running )
				return;
			line.m_kind = sync_kind_t::fullgame_start;
			line.m_tick = host.m_start_tick;
			copy_text( line.m_name, timer->category( ).m_id );
			if( !host_send( line ) )
				return;
			host.m_start_sent = true;
		}

		for( ; host.m_splits_sent < timer->split_count( ); ++host.m_splits_sent ) {
			const timer::live_split_t& split = timer->splits( )[ host.m_splits_sent ];
			line.m_kind                      = sync_kind_t::fullgame_split;
			line.m_index                     = static_cast< std::int32_t >( host.m_splits_sent );
			line.m_ticks                     = split.m_split.m_ticks;
			copy_text( line.m_name, split.m_split.m_name );
			if( !host_send( line ) )
				return;
		}

		// the level line first: a client without resume lines counts from it.
		if( host_fullgame_send( sync_kind_t::fullgame_level, host.m_level ) )
			host_fullgame_send( sync_kind_t::fullgame_resume, host.m_resume );
	}

	// the run's time and splits now, at tick on map: the next level or resume line.
	void Link::host_fullgame_level( std::int32_t tick, const char* map, host_level_t& level ) {
		const fullgame::Timer* timer = m_sources.m_fullgame;
		if( m_role != coop_role_t::host || !m_host_fullgame.m_running || !timer ||
		    timer->state( ) != timer::timer_state_t::running )
			return;

		level.m_set    = true;
		level.m_sent   = false;
		level.m_splits = static_cast< std::int32_t >( timer->split_count( ) );
		level.m_ticks  = timer->ticks( );
		level.m_tick   = tick;
		copy_text( level.m_map, map );
		host_fullgame_flush( );
	}

	// false while the line waits to go out.
	bool Link::host_fullgame_send( sync_kind_t kind, host_level_t& level ) {
		host_fullgame_t& host = m_host_fullgame;
		if( !level.m_set || level.m_sent )
			return true;
		if( static_cast< std::size_t >( level.m_splits ) > host.m_splits_sent )
			return false;

		sync_line_t line{ };
		line.m_kind    = kind;
		line.m_session = m_sources.m_session;
		line.m_attempt = host.m_attempt;
		line.m_splits  = level.m_splits;
		line.m_ticks   = level.m_ticks;
		line.m_tick    = level.m_tick;
		copy_text( line.m_map, level.m_map );
		level.m_sent = host_send( line );
		return level.m_sent;
	}

	void Link::host_fullgame_stop( std::int32_t ticks, bool finished ) {
		host_fullgame_t& host = m_host_fullgame;
		if( !host.m_running )
			return;

		host.m_running = false;
		if( !host.m_start_sent || host.m_stop_sent )
			return;

		host_fullgame_flush( );
		if( !linked( coop_role_t::host ) )
			return;

		sync_line_t line{ };
		line.m_kind      = sync_kind_t::fullgame_stop;
		line.m_session   = m_sources.m_session;
		line.m_attempt   = host.m_attempt;
		line.m_ticks     = ticks;
		line.m_finished  = finished;
		line.m_splits    = static_cast< std::int32_t >( host.m_splits_sent );
		host.m_stop_sent = host_send( line );
	}

	bool Link::guest_fullgame_receive( const sync_line_t& line ) {
		if( !m_sources.m_fullgame )
			return false;

		// the run id, as for CM attempts; a fullgame run spans levels, so
		// only an older run's lines are stale.
		guest_fullgame_t& run = m_guest_fullgame;
		if( !run.m_known || line.m_session != run.m_session || line.m_attempt > run.m_attempt ) {
			run           = { };
			run.m_known   = true;
			run.m_session = line.m_session;
			run.m_attempt = line.m_attempt;
		} else if( line.m_attempt < run.m_attempt ) {
			++m_dropped;
			return false;
		}

		switch( line.m_kind ) {
		case sync_kind_t::fullgame_start:
			run.m_start      = true;
			run.m_start_tick = line.m_tick;
			copy_text( run.m_category, line.m_name );
			break;
		case sync_kind_t::fullgame_split: {
			guest_split_t& split = run.m_splits[ static_cast< std::size_t >( line.m_index ) ];
			split.m_received     = true;
			split.m_ticks        = line.m_ticks;
			copy_text( split.m_name, line.m_name );
			break;
		}
		case sync_kind_t::fullgame_level:
		case sync_kind_t::fullgame_resume:
			// only the latest level counts: after more splits, or later in
			// the same split (levels between chapter splits). a level's resume
			// line has its level line's time.
			if( static_cast< std::size_t >( line.m_splits ) < run.m_applied ||
			    ( run.m_level && ( line.m_splits < run.m_level_splits ||
			                       ( line.m_splits == run.m_level_splits && line.m_ticks < run.m_level_ticks ) ) ) ) {
				++m_dropped;
				return false;
			}
			run.m_level         = true;
			run.m_level_resume  = line.m_kind == sync_kind_t::fullgame_resume;
			run.m_level_applied = false;
			run.m_level_splits  = line.m_splits;
			run.m_level_ticks   = line.m_ticks;
			run.m_level_tick    = line.m_tick;
			copy_text( run.m_level_map, line.m_map );
			break;
		case sync_kind_t::fullgame_stop:
			run.m_stop          = true;
			run.m_stop_ticks    = line.m_ticks;
			run.m_stop_finished = line.m_finished;
			run.m_stop_splits   = line.m_splits;
			break;
		default:
			return false;
		}

		++m_lines;
		guest_fullgame_advance( );
		return true;
	}

	void Link::guest_fullgame_advance( ) {
		guest_fullgame_t& run   = m_guest_fullgame;
		fullgame::Timer&  timer = *m_sources.m_fullgame;
		if( !run.m_known )
			return;

		if( run.m_start && !run.m_start_applied ) {
			if( !timer.follow_start( run.m_category, run.m_start_tick ) )
				return;
			run.m_start_applied = true;
		}
		if( !run.m_start_applied )
			return;

		for( ; run.m_applied < run.m_splits.size( ) && run.m_splits[ run.m_applied ].m_received; ++run.m_applied )
			timer.follow_split( run.m_splits[ run.m_applied ].m_name, run.m_splits[ run.m_applied ].m_ticks );

		if( run.m_level && !run.m_level_applied && static_cast< std::size_t >( run.m_level_splits ) <= run.m_applied ) {
			run.m_level_applied = true;
			const bool current  = static_cast< std::size_t >( run.m_level_splits ) == run.m_applied;
			if( current && run.m_level_resume )
				timer.follow_resume( run.m_level_ticks, run.m_level_tick, run.m_level_map );
			else if( current )
				timer.follow_level( run.m_level_ticks, run.m_level_tick, run.m_level_map );
		}

		if( run.m_stop && !run.m_stop_applied && run.m_applied >= static_cast< std::size_t >( run.m_stop_splits ) ) {
			run.m_stop_applied = true;
			timer.follow_stop( run.m_stop_ticks, run.m_stop_finished );
		}
	}

	void Link::fullgame_role_changed( ) {
		// the host is gone (or this player hosts now): a followed run gets
		// no more lines, so it ends here as a reset.
		fullgame::Timer* timer = m_sources.m_fullgame;
		if( timer && timer->following( ) && timer->state( ) == timer::timer_state_t::running )
			timer->follow_stop( timer->ticks( ), false );

		const std::uint32_t attempt = m_host_fullgame.m_attempt;
		m_host_fullgame             = { };
		m_host_fullgame.m_attempt   = attempt;
		m_guest_fullgame            = { };
	}

	// ---- the progress reset --------------------------------------------------------

	void Link::reset_answer( std::uint32_t session, std::uint32_t request, char* buffer, std::size_t size ) const {
		std::snprintf( buffer, size, "%u.%u", static_cast< unsigned >( session ), static_cast< unsigned >( request ) );
	}

	bool Link::send_reset( std::uint32_t request ) {
		if( !m_sources.m_events )
			return false;

		follow_role( );
		if( !request || !linked( coop_role_t::host ) )
			return false;

		// the host sets the same setting first: the engine only reads a
		// guest's setting of a name the host has itself.
		char answer[ 32 ];
		reset_answer( m_sources.m_session, request, answer, sizeof( answer ) );
		m_sources.m_set_setting( m_sources.m_context, reset_setting, answer );

		sync_line_t line{ };
		line.m_kind    = sync_kind_t::reset_progress;
		line.m_session = m_sources.m_session;
		line.m_attempt = request;
		return host_send( line );
	}

	bool Link::reset_confirmed( std::uint32_t request ) const {
		if( !request || !linked( coop_role_t::host ) )
			return false;

		char answer[ 32 ];
		reset_answer( m_sources.m_session, request, answer, sizeof( answer ) );
		const char* value = m_sources.m_partner_setting( m_sources.m_context, reset_setting );
		return value && std::strcmp( value, answer ) == 0;
	}

	// ---- the host swap -------------------------------------------------------------

	bool Link::send_swap( const char* message ) {
		if( !m_sources.m_events || !message )
			return false;

		follow_role( );
		char      text[ max_coop_line + 1 ];
		const int written = std::snprintf( text, sizeof( text ), "%s %s", swap_line_kind, message );
		if( !linked( coop_role_t::host ) || written <= 0 || static_cast< std::size_t >( written ) >= sizeof( text ) ||
		    !m_sources.m_send( m_sources.m_context, text ) )
			return false;

		++m_lines;
		return true;
	}

	bool Link::post_swap( const char* value ) {
		if( !m_sources.m_events || !value )
			return false;

		follow_role( );
		const coop_role_t role = m_sources.m_role( m_sources.m_context );
		return role != coop_role_t::none && linked( role ) &&
		       m_sources.m_set_setting( m_sources.m_context, swap_setting, value );
	}

	const char* Link::partner_swap( ) const {
		if( !m_sources.m_events || !linked( coop_role_t::host ) )
			return "";

		const char* value = m_sources.m_partner_setting( m_sources.m_context, swap_setting );
		return value ? value : "";
	}

	// ---- the host's mode ------------------------------------------------------------

	void Link::mode_follow_role( ) {
		const coop_role_t role = m_sources.m_role( m_sources.m_context );
		if( role == m_mode_role )
			return;

		m_mode_role    = role;
		m_mode_sent    = false;
		m_mode_wait    = 0;
		m_host_mode    = false;
		m_mode_pending = false;
	}

	void Link::host_send_mode( ) {
		// a guest that left is told again when one comes back.
		if( !connected( coop_role_t::host ) ) {
			m_mode_sent = false;
			return;
		}

		const run_mode_t mode = m_sources.m_mode( m_sources.m_context );
		if( m_mode_sent && mode == m_sent_mode )
			return;
		if( m_mode_wait > 0 ) {
			--m_mode_wait;
			return;
		}

		char text[ 32 ];
		std::snprintf( text, sizeof( text ), "%s %s", mode_line_kind, run_mode_name( mode ) );
		if( !m_sources.m_send( m_sources.m_context, text ) ) {
			// about a second between tries, so a failing send costs nothing per frame.
			m_mode_wait = mode_retry_frames;
			return;
		}

		m_mode_sent = true;
		m_sent_mode = mode;
		++m_lines;
	}

	bool Link::guest_take_mode( std::int32_t count, const char* const* arguments ) {
		mode_follow_role( );
		if( count != 1 || !arguments[ 0 ] || !connected( coop_role_t::guest ) || !m_mode_listener )
			return false;

		run_mode_t mode{ };
		if( std::strcmp( arguments[ 0 ], run_mode_name( run_mode_t::run ) ) == 0 )
			mode = run_mode_t::run;
		else if( std::strcmp( arguments[ 0 ], run_mode_name( run_mode_t::practice ) ) == 0 )
			mode = run_mode_t::practice;
		else
			return false;

		// applied on the next frame: the line runs as a command the server
		// sent, and the engine refuses commands the switch runs from inside
		// it (a guest's noclip 0 when it leaves practice).
		m_host_mode    = true;
		m_pending_mode = mode;
		m_mode_pending = true;
		return true;
	}

	bool Link::host_leads_mode( ) const {
		return m_host_mode && m_sources.m_events && m_sources.m_role( m_sources.m_context ) == m_mode_role &&
		       connected( coop_role_t::guest );
	}

	void Link::on_frame( void* context, const frame_event_t& event ) {
		auto* link = static_cast< Link* >( context );
		link->teleport_follow_role( );
		// the guest's requests in the second that runs.
		link->m_teleport_window += event.m_frame_time;
		if( link->m_teleport_window >= 1.0f ) {
			link->m_teleport_window       = 0.0f;
			link->m_teleport_window_count = 0;
		}
		if( !link->m_sources.m_mode ) {
			link->host_poll_restart( );
			return;
		}
		link->mode_follow_role( );
		if( link->m_mode_role == coop_role_t::host )
			link->host_send_mode( );
		link->host_poll_restart( );
		if( link->m_mode_pending && link->host_leads_mode( ) && link->m_mode_listener ) {
			link->m_mode_pending = false;
			link->m_mode_listener( link->m_mode_context, link->m_pending_mode );
		}
	}

	// ---- the guest's restart request ----------------------------------------------

	bool Link::request_restart( ) {
		if( !m_sources.m_events || !connected( coop_role_t::guest ) )
			return false;

		char id[ sizeof( m_restart_pending ) ];
		std::snprintf( id, sizeof( id ), "%u.%u", static_cast< unsigned >( m_sources.m_session ),
		               static_cast< unsigned >( m_restart_request + 1 ) );
		if( !m_sources.m_set_setting( m_sources.m_context, restart_setting, id ) )
			return false;

		++m_restart_request;
		++m_restarts;
		copy_text( m_restart_pending, id );
		return true;
	}

	void Link::host_poll_restart( ) {
		// a guest that left is set up again when one comes back.
		if( !connected( coop_role_t::host ) ) {
			m_restart_ready = false;
			return;
		}
		if( m_restart_wait > 0 ) {
			--m_restart_wait;
			return;
		}
		m_restart_wait = restart_poll_frames;

		// the host sets the same setting first: the engine only reads a
		// guest's setting of a name the host has itself, once its queued
		// setinfo ran. what the guest has at the next read is an older
		// connection's request, never acted on.
		if( !m_restart_ready ) {
			m_restart_ready = m_sources.m_set_setting( m_sources.m_context, restart_setting, "0" );
			m_restart_known = false;
			return;
		}

		const char* value = m_sources.m_partner_setting( m_sources.m_context, restart_setting );
		if( !m_restart_known ) {
			m_restart_known = true;
			copy_text( m_restart_seen, value ? value : "" );
			return;
		}
		if( !value || !value[ 0 ] || std::strcmp( value, m_restart_seen ) == 0 )
			return;

		// each request is acted on once, whatever the answer.
		copy_text( m_restart_seen, value );
		const char* dot = std::strchr( value, '.' );
		if( !dot || dot == value || !dot[ 1 ] || std::strspn( value, "0123456789." ) != std::strlen( value ) ||
		    std::strchr( dot + 1, '.' ) )
			return;

		const restart_answer_t answer = m_restart_listener ? m_restart_listener( m_restart_context )
		                                                   : restart_answer_t::refused;
		if( answer == restart_answer_t::done )
			++m_restarts;
		char      text[ 64 ];
		const int written = std::snprintf( text, sizeof( text ), "%s %s %s", restart_line_kind, value,
		                                   restart_answer_name( answer ) );
		if( written > 0 && static_cast< std::size_t >( written ) < sizeof( text ) &&
		    m_sources.m_send( m_sources.m_context, text ) )
			++m_lines;
	}

	bool Link::guest_take_restart( std::int32_t count, const char* const* arguments ) {
		restart_answer_t answer{ };
		if( count != 2 || !arguments[ 0 ] || !connected( coop_role_t::guest ) ||
		    !parse_restart_answer( arguments[ 1 ], answer ) )
			return false;
		// only the latest request's answer counts, and only once.
		if( !m_restart_pending[ 0 ] || std::strcmp( arguments[ 0 ], m_restart_pending ) != 0 )
			return false;

		m_restart_pending[ 0 ] = '\0';
		if( m_restart_answer_listener )
			m_restart_answer_listener( m_restart_answer_context, answer );
		return true;
	}

	// ---- the guest's bookmark ------------------------------------------------------

	std::int32_t Link::partner_protocol( ) const {
		return m_sources.m_protocol ? m_sources.m_protocol( m_sources.m_context ) : 0;
	}

	void Link::teleport_follow_role( ) {
		const coop_role_t role = m_sources.m_role( m_sources.m_context );
		if( role == m_teleport_role )
			return;

		// a new connection has no answer to wait for.
		m_teleport_role         = role;
		m_teleports             = 0;
		m_teleport_window_count = 0;
		m_teleport_pending[ 0 ] = '\0';
	}

	const char* Link::teleport_problem( ) const {
		if( !m_sources.m_events || !m_sources.m_ask || !connected( coop_role_t::guest ) )
			return "your host doesn't run P2SR, and only the host's game can move a player";
		if( partner_protocol( ) < coop_teleport_protocol )
			return "your host's P2SR is older; both players need this version";
		if( m_teleport_window_count >= max_teleports_per_second )
			return "more than 10 loads in one second; wait a moment";
		return nullptr;
	}

	bool Link::request_teleport( const teleport_request_t& request ) {
		if( !m_sources.m_events )
			return false;

		teleport_follow_role( );
		if( teleport_problem( ) )
			return false;

		char id[ sizeof( m_teleport_pending ) ];
		char line[ max_coop_line + 1 ];
		std::snprintf( id, sizeof( id ), "%u.%u", static_cast< unsigned >( m_sources.m_session ),
		               static_cast< unsigned >( m_teleport_request + 1 ) );
		if( !format_teleport_request( id, request, line, sizeof( line ) ) ||
		    !m_sources.m_ask( m_sources.m_context, line ) )
			return false;

		++m_teleport_request;
		++m_teleports;
		++m_teleport_window_count;
		copy_text( m_teleport_pending, id );
		return true;
	}

	bool Link::receive_ask( std::int32_t count, const char* const* arguments ) {
		// only a guest of the teleport protocol asks; anything else is dropped.
		if( !m_sources.m_events || !connected( coop_role_t::host ) || partner_protocol( ) < coop_teleport_protocol ||
		    count < 1 || !arguments || !arguments[ 0 ] || std::strcmp( arguments[ 0 ], teleport_line_kind ) != 0 )
			return false;

		teleport_follow_role( );
		char               id[ sizeof( m_teleport_pending ) ];
		teleport_request_t request{ };
		if( !parse_teleport_request( count - 1, arguments + 1, id, sizeof( id ), request ) )
			return false;

		const coop_teleport_answer_t answer = m_teleport_listener ? m_teleport_listener( m_teleport_context, request )
		                                                          : coop_teleport_answer_t::off;
		if( answer == coop_teleport_answer_t::done )
			++m_teleports;
		char      text[ 64 ];
		const int written = std::snprintf( text, sizeof( text ), "%s %s %s", teleport_line_kind, id,
		                                   teleport_answer_name( answer ) );
		if( written > 0 && static_cast< std::size_t >( written ) < sizeof( text ) &&
		    m_sources.m_send( m_sources.m_context, text ) )
			++m_lines;
		return true;
	}

	bool Link::guest_take_teleport( std::int32_t count, const char* const* arguments ) {
		coop_teleport_answer_t answer{ };
		if( count != 2 || !arguments[ 0 ] || !connected( coop_role_t::guest ) ||
		    !parse_teleport_answer( arguments[ 1 ], answer ) )
			return false;
		// only the latest request's answer counts, and only once.
		teleport_follow_role( );
		if( !m_teleport_pending[ 0 ] || std::strcmp( arguments[ 0 ], m_teleport_pending ) != 0 )
			return false;

		m_teleport_pending[ 0 ] = '\0';
		if( m_teleport_answer_listener )
			m_teleport_answer_listener( m_teleport_answer_context, answer );
		return true;
	}

	// ---- the coop spawn fix --------------------------------------------------------

	bool Link::send_spawn( const char* message ) {
		if( !m_sources.m_events || !message )
			return false;

		follow_role( );
		char      text[ max_coop_line + 1 ];
		const int written = std::snprintf( text, sizeof( text ), "%s %s", spawn_line_kind, message );
		if( !connected( coop_role_t::host ) || written <= 0 ||
		    static_cast< std::size_t >( written ) >= sizeof( text ) || !m_sources.m_send( m_sources.m_context, text ) )
			return false;

		++m_lines;
		return true;
	}

	bool Link::post_spawn( const char* value ) {
		if( !m_sources.m_events || !value )
			return false;

		follow_role( );
		const coop_role_t role = m_sources.m_role( m_sources.m_context );
		return role != coop_role_t::none && connected( role ) &&
		       m_sources.m_set_setting( m_sources.m_context, spawn_setting, value );
	}

	const char* Link::partner_spawn( ) const {
		if( !connected( coop_role_t::host ) )
			return "";

		const char* value = m_sources.m_partner_setting( m_sources.m_context, spawn_setting );
		return value ? value : "";
	}

	// ---- the PB --------------------------------------------------------------------

	void Link::publish_pb( ) {
		const timer::Timer& timer = *m_sources.m_timer;
		const coop_role_t   role  = m_sources.m_role( m_sources.m_context );
		if( !timer.map( )[ 0 ] || !linked( role ) )
			return;

		char value[ max_pb_setting + 1 ];
		if( !format_pb_setting( timer.map( ), timer.pb_ticks( ), timer.pb_splits( ), timer.pb_split_count( ), value,
		                        sizeof( value ) ) ||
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
		if( parse_pb_setting( m_sources.m_partner_setting( m_sources.m_context, pb_setting ), timer.map( ), pb,
		                      m_partner_splits.data( ), m_partner_splits.size( ), count ) ) {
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

	void Link::on_level_start( void* context, const level_start_event_t& event ) {
		auto* link = static_cast< Link* >( context );
		link->follow_role( );

		// the host's fullgame run goes on in this level: the guest counts
		// from the host's time here, whenever its own load ends.
		link->host_fullgame_level( event.m_tick, event.m_map, link->m_host_fullgame.m_level );
	}

	void Link::on_coop_resume( void* context, const coop_level_resume_event_t& event ) {
		auto* link = static_cast< Link* >( context );
		link->follow_role( );

		// a level timed by the rules counts from here on: the guest's from
		// this tick too, not from the level start.
		const fullgame::Timer* timer = link->m_sources.m_fullgame;
		if( timer && timer->coop_rules( ) )
			link->host_fullgame_level( event.m_tick, event.m_map, link->m_host_fullgame.m_resume );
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
		if( event.m_timer == timer_kind_t::fullgame ) {
			link->follow_role( );
			if( link->m_role != coop_role_t::host || !link->m_sources.m_fullgame )
				return;

			// numbered apart from CM attempts; the guest drops an older run's lines.
			host_fullgame_t&    host    = link->m_host_fullgame;
			const std::uint32_t attempt = host.m_attempt + 1;
			host                        = { };
			host.m_attempt              = attempt;
			host.m_running              = true;
			host.m_start_tick           = event.m_tick;
			link->host_fullgame_flush( );
			return;
		}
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
		if( event.m_timer == timer_kind_t::fullgame && link->m_role == coop_role_t::host )
			link->host_fullgame_flush( );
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
		else if( event.m_timer == timer_kind_t::fullgame && link->m_role == coop_role_t::host )
			link->host_fullgame_stop( event.m_ticks, true );
	}

	void Link::on_timer_reset( void* context, const timer_reset_event_t& event ) {
		auto* link = static_cast< Link* >( context );
		if( event.m_timer == timer_kind_t::challenge_mode && link->m_role == coop_role_t::host )
			link->host_stop( event.m_ticks, false );
		else if( event.m_timer == timer_kind_t::fullgame && link->m_role == coop_role_t::host )
			link->host_fullgame_stop( event.m_ticks, false );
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
			std::snprintf( line, sizeof( line ), "[p2sr]   coop link: partner %s, each player times alone",
			               coop_partner_name( partner ) );
		else if( !m_enabled.load( std::memory_order_relaxed ) )
			std::snprintf( line, sizeof( line ), "[p2sr]   coop link: off, each player times alone" );
		else if( role == coop_role_t::host )
			std::snprintf( line, sizeof( line ),
			               "[p2sr]   coop link: host, attempt %u, fullgame run %u, %u lines sent, partner PB %s",
			               static_cast< unsigned >( m_host.m_attempt ),
			               static_cast< unsigned >( m_host_fullgame.m_attempt ), static_cast< unsigned >( m_lines ),
			               m_partner_pb == no_time ? "unknown" : "known" );
		else
			std::snprintf( line, sizeof( line ),
			               "[p2sr]   coop link: guest, following the host's attempt %u and fullgame run %u, %u lines "
			               "taken, %u stale, partner PB %s",
			               static_cast< unsigned >( m_guest.m_attempt ),
			               static_cast< unsigned >( m_guest_fullgame.m_attempt ), static_cast< unsigned >( m_lines ),
			               static_cast< unsigned >( m_dropped ), m_partner_pb == no_time ? "unknown" : "known" );
		print( context, line );

		// who restarts what: either player restarts a chamber through
		// the host's server; a run only through the host's client.
		if( role == coop_role_t::host && partner == coop_partner_t::p2sr )
			std::snprintf( line, sizeof( line ),
			               "[p2sr]   coop restart: the guest's Restart asks this client, %u taken",
			               static_cast< unsigned >( m_restarts ) );
		else if( role == coop_role_t::guest && partner == coop_partner_t::p2sr )
			std::snprintf( line, sizeof( line ),
			               "[p2sr]   coop restart: a chamber through the host's server, a run asked of the host's "
			               "client, %u asked",
			               static_cast< unsigned >( m_restarts ) );
		else if( role == coop_role_t::guest )
			std::snprintf( line, sizeof( line ),
			               "[p2sr]   coop restart: a chamber through the host's server; only the host resets a run, "
			               "their game doesn't run P2SR Client" );
		else
			return;
		print( context, line );
	}
}
