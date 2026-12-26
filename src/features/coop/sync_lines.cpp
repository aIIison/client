#include "coop_link.h"
#include "text.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

// the coop link's protocol as text: each line and setting written and read.
namespace p2sr::coop {
	namespace {
		// the characters a token keeps as they are.
		bool plain_character( unsigned char value ) noexcept {
			const bool letter = ( value >= 'a' && value <= 'z' ) || ( value >= 'A' && value <= 'Z' );
			const bool digit  = value >= '0' && value <= '9';

			return letter || digit || value == '_' || value == '.' || value == '-';
		}

		// a hex digit's value; -1 for anything else.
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

			// character by character, until one doesn't fit.
			std::size_t written{ };
			const char* character = text ? text : "";

			for( ; *character; ++character ) {
				const auto        value = static_cast< unsigned char >( *character );
				const std::size_t need  = plain_character( value ) ? 1 : 3;
				if( written + need >= size )
					break;

				// a plain one stays, any other becomes %XX.
				if( need == 1 ) {
					buffer[ written++ ] = *character;
				}
				else {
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

			// a sign, then digits.
			const bool   negative = text[ 0 ] == '-';
			const char*  digit    = negative ? text + 1 : text;
			std::int64_t result{ };

			if( !*digit )
				return false;

			// digit by digit, stopping long before it overflows.
			for( ; *digit; ++digit ) {
				if( *digit < '0' || *digit > '9' || result > 10000000000 )
					return false;

				result = result * 10 + ( *digit - '0' );
			}

			// is it in range?
			if( negative )
				result = -result;
			if( result < minimum || result > maximum )
				return false;

			value = result;
			return true;
		}

		// the same as a 32 bit number, without an upper limit.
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

		// the split a line is about, from 0.
		bool parse_split_index( const char* text, std::int32_t& index ) noexcept {
			return parse_int( text, 0, index ) && index < static_cast< std::int32_t >( max_store_splits );
		}

		// how many splits a run had.
		bool parse_split_count( const char* text, std::int32_t& count ) noexcept {
			return parse_int( text, 0, count ) && count <= static_cast< std::int32_t >( max_store_splits );
		}

		bool parse_pb( const char* text, std::int32_t& ticks ) noexcept {
			if( !parse_int( text, -1, ticks ) )
				return false;

			ticks = time_from_line( ticks );
			return true;
		}

		// a name or a map: one token, never empty.
		template < std::size_t size >
		bool parse_name( const char* text, char ( &name )[ size ] ) noexcept {
			return decode_token( text, name, size ) && name[ 0 ];
		}

		// 0 or 1.
		bool parse_flag( const char* text, bool& flag ) noexcept {
			std::int32_t number{ };
			if( !parse_int( text, 0, number ) || number > 1 )
				return false;

			flag = number == 1;
			return true;
		}

		// the kinds as their lines name them, and a line's words with its kind.
		struct line_word_t {
			const char*  m_word;
			sync_kind_t  m_kind;
			std::int32_t m_count;
		};
		constexpr line_word_t line_words[]{
		    { "start", sync_kind_t::start, 5 },
		    { "split", sync_kind_t::split, 7 },
		    { "stop", sync_kind_t::stop, 6 },
		    { "fullgame_start", sync_kind_t::fullgame_start, 5 },
		    { "fullgame_split", sync_kind_t::fullgame_split, 6 },
		    { "fullgame_level", sync_kind_t::fullgame_level, 7 },
		    { "fullgame_resume", sync_kind_t::fullgame_resume, 7 },
		    { "fullgame_stop", sync_kind_t::fullgame_stop, 6 },
		    { "reset_progress", sync_kind_t::reset_progress, 3 },
		    { "fullgame_id", sync_kind_t::fullgame_id, 4 },
		};

		// what follows a line's kind, session and attempt.
		bool parse_line_values( const char* const* words, sync_line_t& line ) noexcept {
			switch( line.m_kind ) {
			case sync_kind_t::start:
				return parse_int( words[ 0 ], 0, line.m_tick ) && parse_pb( words[ 1 ], line.m_pb_ticks );

			case sync_kind_t::split:
				if( !parse_split_index( words[ 0 ], line.m_index ) || !parse_int( words[ 1 ], 0, line.m_ticks ) )
					return false;

				return parse_pb( words[ 2 ], line.m_pb_ticks ) && parse_name( words[ 3 ], line.m_name );

			case sync_kind_t::stop:
			case sync_kind_t::fullgame_stop:
				return parse_int( words[ 0 ], 0, line.m_ticks ) && parse_flag( words[ 1 ], line.m_finished ) &&
				       parse_split_count( words[ 2 ], line.m_splits );

			case sync_kind_t::fullgame_start:
				return parse_int( words[ 0 ], 0, line.m_tick ) && parse_name( words[ 1 ], line.m_name );

			case sync_kind_t::fullgame_split:
				return parse_split_index( words[ 0 ], line.m_index ) && parse_int( words[ 1 ], 0, line.m_ticks ) &&
				       parse_name( words[ 2 ], line.m_name );

			case sync_kind_t::fullgame_level:
			case sync_kind_t::fullgame_resume:
				if( !parse_split_count( words[ 0 ], line.m_splits ) || !parse_int( words[ 1 ], 0, line.m_ticks ) )
					return false;

				return parse_int( words[ 2 ], 0, line.m_tick ) && parse_name( words[ 3 ], line.m_map );

			case sync_kind_t::fullgame_id:
				return parse_hex( words[ 0 ], std::strlen( words[ 0 ] ), line.m_run_id.data( ), line.m_run_id.size( ) );

			case sync_kind_t::reset_progress:
				return true;
			}

			return false;
		}

		// what a line says before its last word; the characters written, or -1.
		int format_line_values( const sync_line_t& line, char* buffer, std::size_t limit ) noexcept {
			const auto session = static_cast< unsigned >( line.m_session );
			const auto attempt = static_cast< unsigned >( line.m_attempt );
			const int  pb      = line_time( line.m_pb_ticks );
			const int  done    = line.m_finished ? 1 : 0;

			switch( line.m_kind ) {
			case sync_kind_t::start:
				return std::snprintf( buffer, limit, "start %u %u %d %d", session, attempt, line.m_tick, pb );

			case sync_kind_t::split:
				return std::snprintf( buffer, limit, "split %u %u %d %d %d ", session, attempt, line.m_index,
				                      line.m_ticks, pb );

			case sync_kind_t::stop:
				return std::snprintf( buffer, limit, "stop %u %u %d %d %d", session, attempt, line.m_ticks, done,
				                      line.m_splits );

			case sync_kind_t::fullgame_start:
				return std::snprintf( buffer, limit, "fullgame_start %u %u %d ", session, attempt, line.m_tick );

			case sync_kind_t::fullgame_split:
				return std::snprintf( buffer, limit, "fullgame_split %u %u %d %d ", session, attempt, line.m_index,
				                      line.m_ticks );

			case sync_kind_t::fullgame_level:
				return std::snprintf( buffer, limit, "fullgame_level %u %u %d %d %d ", session, attempt, line.m_splits,
				                      line.m_ticks, line.m_tick );

			case sync_kind_t::fullgame_resume:
				return std::snprintf( buffer, limit, "fullgame_resume %u %u %d %d %d ", session, attempt, line.m_splits,
				                      line.m_ticks, line.m_tick );

			case sync_kind_t::fullgame_stop:
				return std::snprintf( buffer, limit, "fullgame_stop %u %u %d %d %d", session, attempt, line.m_ticks,
				                      done, line.m_splits );

			case sync_kind_t::reset_progress:
				return std::snprintf( buffer, limit, "reset_progress %u %u", session, attempt );

			case sync_kind_t::fullgame_id:
				return std::snprintf( buffer, limit, "fullgame_id %u %u %s", session, attempt,
				                      hex_text( line.m_run_id.data( ), line.m_run_id.size( ) ).c_str( ) );
			}

			return -1;
		}

		// the name or map a line ends with; null for a kind without one.
		const char* last_word( const sync_line_t& line ) noexcept {
			switch( line.m_kind ) {
			case sync_kind_t::split:
			case sync_kind_t::fullgame_start:
			case sync_kind_t::fullgame_split:
				return line.m_name;

			case sync_kind_t::fullgame_level:
			case sync_kind_t::fullgame_resume:
				return line.m_map;

			default:
				return nullptr;
			}
		}

		// a line's last word as one token after what is written so far. the new length, or -1 when nothing
		// of it fits.
		int append_token( const char* text, char* buffer, std::size_t limit, int written ) noexcept {
			if( written < 0 || static_cast< std::size_t >( written ) >= limit )
				return -1;

			// a split's name is cut to fit instead.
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

		// character by character.
		std::size_t written{ };
		for( const char* character = token; *character; ++character ) {
			char value = *character;

			// an escape: two hex digits.
			if( value == '%' ) {
				const int high = hex_value( character[ 1 ] );
				const int low  = high < 0 ? -1 : hex_value( character[ 2 ] );
				if( low < 0 )
					return false;

				value = static_cast< char >( high * 16 + low );
				character += 2;
			}
			else if( !plain_character( static_cast< unsigned char >( value ) ) ) {
				return false;
			}

			// is there room for it?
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
		int               written = format_line_values( line, buffer, limit );

		// the name or map it ends with.
		if( const char* word = last_word( line ) )
			written = append_token( word, buffer, limit, written );

		// a line that doesn't fit isn't sent.
		if( written < 0 || static_cast< std::size_t >( written ) >= limit ) {
			buffer[ 0 ] = '\0';
			return 0;
		}

		return static_cast< std::size_t >( written );
	}

	bool parse_sync_line( std::int32_t count, const char* const* arguments, sync_line_t& line ) noexcept {
		if( !arguments || count < 3 || !arguments[ 0 ] )
			return false;

		// every line names its session and attempt.
		sync_line_t parsed{ };
		if( !parse_id( arguments[ 1 ], parsed.m_session ) || !parse_id( arguments[ 2 ], parsed.m_attempt ) )
			return false;

		// which kind is it, and does it have that kind's words?
		for( const line_word_t& word : line_words ) {
			if( std::strcmp( arguments[ 0 ], word.m_word ) != 0 )
				continue;

			parsed.m_kind = word.m_kind;
			if( count != word.m_count || !parse_line_values( arguments + 3, parsed ) )
				return false;

			line = parsed;
			return true;
		}

		return false;
	}

	std::size_t format_pb_setting( const char* map, std::int32_t pb_ticks, const split_t* splits, std::size_t count,
	                               char* buffer, std::size_t size ) noexcept {
		if( !buffer || size == 0 )
			return 0;

		// the map and its time come first.
		const std::size_t limit = size < max_pb_setting + 1 ? size : max_pb_setting + 1;
		bool              whole{ };
		std::size_t       written = encode( map, buffer, limit, whole );
		const int         pb =
            written && whole ? std::snprintf( buffer + written, limit - written, ",%d", line_time( pb_ticks ) ) : -1;
		if( pb < 0 || written + static_cast< std::size_t >( pb ) >= limit ) {
			buffer[ 0 ] = '\0';
			return 0;
		}

		// then the splits, as many as fit.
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

		// is it for this map?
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

		// the times follow, comma separated.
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

		// the first is the PB, the rest are its splits.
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
		constexpr coop_teleport_answer_t answers[]{ coop_teleport_answer_t::done, coop_teleport_answer_t::refused,
		                                            coop_teleport_answer_t::run_mode, coop_teleport_answer_t::off,
		                                            coop_teleport_answer_t::busy, coop_teleport_answer_t::failed };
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

		// "teleport <id> <where> <looking> <how fast>".
		const int written = std::snprintf( buffer, size, "%s %s %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f",
		                                   teleport_line_kind, id ? id : "", static_cast< double >( position.m_x ),
		                                   static_cast< double >( position.m_y ), static_cast< double >( position.m_z ),
		                                   static_cast< double >( angles.m_x ), static_cast< double >( angles.m_y ),
		                                   static_cast< double >( angles.m_z ), static_cast< double >( velocity.m_x ),
		                                   static_cast< double >( velocity.m_y ),
		                                   static_cast< double >( velocity.m_z ) );

		// does the whole of it fit?
		const auto length = static_cast< std::size_t >( written > 0 ? written : 0 );
		const bool fits   = length > 0 && length < size && length <= max_coop_line;

		if( !id || !fits ) {
			if( size > 0 )
				buffer[ 0 ] = '\0';

			return 0;
		}

		return length;
	}

	// digits, one dot, digits.
	bool request_id( const char* text ) noexcept {
		const std::size_t before = std::strspn( text, "0123456789" );
		if( before == 0 || text[ before ] != '.' )
			return false;

		const char* after = text + before + 1;
		return after[ 0 ] && std::strspn( after, "0123456789" ) == std::strlen( after );
	}

	namespace {
		// one number, the whole word (strtof would skip spaces).
		bool parse_coordinate( const char* word, float& value ) noexcept {
			if( !word || !word[ 0 ] || !std::strchr( "+-.0123456789", word[ 0 ] ) )
				return false;

			char* end{ };

			value = std::strtof( word, &end );
			if( end == word || *end )
				return false;

			return std::isfinite( value ) && std::fabs( value ) <= max_teleport_value;
		}
	}

	bool parse_teleport_request( std::int32_t count, const char* const* arguments, char* id, std::size_t id_size,
	                             teleport_request_t& request ) noexcept {
		// the id and nine numbers, nothing else.
		if( count != 10 || !arguments || !arguments[ 0 ] || !id || id_size == 0 )
			return false;

		const std::size_t length = std::strlen( arguments[ 0 ] );
		if( !request_id( arguments[ 0 ] ) || length >= id_size )
			return false;

		// the numbers.
		float numbers[ 9 ]{ };
		for( std::size_t index = 0; index < 9; ++index ) {
			if( !parse_coordinate( arguments[ index + 1 ], numbers[ index ] ) )
				return false;
		}

		// all of it was good: hand it over.
		std::memcpy( id, arguments[ 0 ], length + 1 );
		request.m_position = { numbers[ 0 ], numbers[ 1 ], numbers[ 2 ] };
		request.m_angles   = { numbers[ 3 ], numbers[ 4 ], numbers[ 5 ] };
		request.m_velocity = { numbers[ 6 ], numbers[ 7 ], numbers[ 8 ] };

		return true;
	}
}
