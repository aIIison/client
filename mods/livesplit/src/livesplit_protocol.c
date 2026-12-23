#include "livesplit_protocol.h"

#include <stdio.h>
#include <string.h>

size_t livesplit_format_time( int32_t ticks, float interval_per_tick, char* out, size_t size ) {
	// a whole tick rate (Portal 2's 60) divides exactly: 1/60 as a float is a
	// little off, which would show after hours. Integer milliseconds also
	// keep the text independent of the C locale.
	const double  rate         = interval_per_tick > 0.0f ? 1.0 / (double)interval_per_tick : 0.0;
	const int64_t whole_rate   = (int64_t)( rate + 0.5 );
	const double  off          = rate - (double)whole_rate;
	int64_t       milliseconds = 0;
	int64_t       hours;
	int           minutes;
	int           whole;
	int           thousandths;
	int           written;

	if( !out || size == 0 )
		return 0;

	// exact for a whole tick rate, rounded otherwise.
	const int exact = whole_rate > 0 && off < 0.001 && off > -0.001;

	if( ticks > 0 && exact )
		milliseconds = ( (int64_t)ticks * 1000 + whole_rate / 2 ) / whole_rate;
	else if( ticks > 0 && rate > 0.0 )
		milliseconds = (int64_t)( (double)ticks * (double)interval_per_tick * 1000.0 + 0.5 );

	// cut into hours, minutes, seconds and milliseconds.
	hours       = milliseconds / 3600000;
	minutes     = (int)( milliseconds / 60000 % 60 );
	whole       = (int)( milliseconds / 1000 % 60 );
	thousandths = (int)( milliseconds % 1000 );
	written     = snprintf( out, size, "%lld:%02d:%02d.%03d", (long long)hours, minutes, whole, thousandths );
	if( written < 0 || (size_t)written >= size ) {
		out[ 0 ] = '\0';
		return 0;
	}
	return (size_t)written;
}

size_t livesplit_message( livesplit_flavour_t flavour, livesplit_command_t command, int32_t ticks,
                          float interval_per_tick, char* out, size_t size ) {
	// LiveSplit Server's command names, then LiveSplit One's (livesplit-core's
	// server protocol, camelCase).
	static const char* const server[] = { "starttimer",   "split",       "reset",
	                                      "initgametime", "setgametime", "pausegametime" };
	static const char* const one[]    = { "start",       "split",        "reset", "initializeGameTime",
	                                      "setGameTime", "pauseGameTime" };
	char                     time[ 32 ];
	int                      written;

	const int known = command >= LIVESPLIT_START && command <= LIVESPLIT_PAUSE_GAME_TIME;

	if( !out || size == 0 || !known )
		return 0;

	// only setting the game time carries one.
	time[ 0 ] = '\0';
	if( command == LIVESPLIT_SET_GAME_TIME && !livesplit_format_time( ticks, interval_per_tick, time, sizeof( time ) ) )
		return 0;

	// JSON for LiveSplit One, a text line for the server.
	if( flavour == LIVESPLIT_ONE ) {
		if( command == LIVESPLIT_SET_GAME_TIME )
			written = snprintf( out, size, "{\"command\":\"%s\",\"time\":\"%s\"}", one[ command ], time );
		else
			written = snprintf( out, size, "{\"command\":\"%s\"}", one[ command ] );
	}
	else {
		// "\r\n" ends a line for both the current server and the old component.
		written = snprintf( out, size, "%s%s%s\r\n", server[ command ], time[ 0 ] ? " " : "", time );
	}

	if( written < 0 || (size_t)written >= size ) {
		out[ 0 ] = '\0';
		return 0;
	}
	return (size_t)written;
}

// ---- SHA-1 (FIPS 180-4) and base64, for the handshake's accept value ----------

static uint32_t rotate( uint32_t value, int bits ) {
	return ( value << bits ) | ( value >> ( 32 - bits ) );
}

static void sha1_block( uint32_t state[ 5 ], const uint8_t block[ 64 ] ) {
	uint32_t words[ 80 ];
	uint32_t a = state[ 0 ], b = state[ 1 ], c = state[ 2 ], d = state[ 3 ], e = state[ 4 ];
	int      index;

	// the block as big-endian words, stretched to 80.
	for( index = 0; index < 16; ++index )
		words[ index ] = (uint32_t)block[ index * 4 ] << 24 | (uint32_t)block[ index * 4 + 1 ] << 16 |
		                 (uint32_t)block[ index * 4 + 2 ] << 8 | block[ index * 4 + 3 ];
	for( index = 16; index < 80; ++index )
		words[ index ] = rotate( words[ index - 3 ] ^ words[ index - 8 ] ^ words[ index - 14 ] ^ words[ index - 16 ],
		                         1 );

	// the 80 rounds.
	for( index = 0; index < 80; ++index ) {
		// the round's mix and constant.
		uint32_t mix;
		uint32_t constant;
		uint32_t next;

		// each quarter has its own mix and constant.
		if( index < 20 ) {
			mix      = ( b & c ) | ( ~b & d );
			constant = 0x5A827999u;
		}
		else if( index < 40 ) {
			mix      = b ^ c ^ d;
			constant = 0x6ED9EBA1u;
		}
		else if( index < 60 ) {
			mix      = ( b & c ) | ( b & d ) | ( c & d );
			constant = 0x8F1BBCDCu;
		}
		else {
			mix      = b ^ c ^ d;
			constant = 0xCA62C1D6u;
		}

		// the five words move down one.
		next = rotate( a, 5 ) + mix + e + constant + words[ index ];
		e    = d;
		d    = c;
		c    = rotate( b, 30 );
		b    = a;
		a    = next;
	}

	// add the block's result to the state.
	state[ 0 ] += a;
	state[ 1 ] += b;
	state[ 2 ] += c;
	state[ 3 ] += d;
	state[ 4 ] += e;
}

// the digest of data, which is at most 119 bytes here (a key and the GUID).
static void sha1( const uint8_t* data, size_t length, uint8_t digest[ 20 ] ) {
	uint32_t       state[ 5 ] = { 0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u };
	uint8_t        padded[ 128 ];
	const size_t   blocks = length + 9 > 64 ? 2 : 1;
	const uint64_t bits   = (uint64_t)length * 8;
	size_t         index;

	// pad: a one bit, zeros, then the length in bits.
	memset( padded, 0, sizeof( padded ) );
	memcpy( padded, data, length );
	padded[ length ] = 0x80;
	for( index = 0; index < 8; ++index )
		padded[ blocks * 64 - 1 - index ] = (uint8_t)( bits >> ( index * 8 ) );

	// hash each block; the state is the digest, big-endian.
	for( index = 0; index < blocks; ++index )
		sha1_block( state, padded + index * 64 );
	for( index = 0; index < 20; ++index )
		digest[ index ] = (uint8_t)( state[ index / 4 ] >> ( 24 - ( index % 4 ) * 8 ) );
}

// base64 of 20 bytes: 28 characters and a terminator.
static void base64_digest( const uint8_t digest[ 20 ], char out[ 29 ] ) {
	static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	size_t            in         = 0;
	size_t            at         = 0;

	// three bytes to four characters.
	for( ; in + 3 <= 18; in += 3 ) {
		// the three bytes as one 24-bit group.
		const uint32_t group = (uint32_t)digest[ in ] << 16 | (uint32_t)digest[ in + 1 ] << 8 | digest[ in + 2 ];
		out[ at++ ]          = alphabet[ group >> 18 & 63 ];
		out[ at++ ]          = alphabet[ group >> 12 & 63 ];
		out[ at++ ]          = alphabet[ group >> 6 & 63 ];
		out[ at++ ]          = alphabet[ group & 63 ];
	}
	// the last two bytes: three characters and one '='.
	{
		const uint32_t group = (uint32_t)digest[ 18 ] << 16 | (uint32_t)digest[ 19 ] << 8;
		out[ at++ ]          = alphabet[ group >> 18 & 63 ];
		out[ at++ ]          = alphabet[ group >> 12 & 63 ];
		out[ at++ ]          = alphabet[ group >> 6 & 63 ];
		out[ at++ ]          = '=';
	}
	out[ at ] = '\0';
}

// ---- WebSocket ---------------------------------------------------------------------

size_t livesplit_ws_request_length( const char* request, size_t length ) {
	size_t index;

	for( index = 0; index + 4 <= length; ++index ) {
		if( memcmp( request + index, "\r\n\r\n", 4 ) == 0 )
			return index + 4;
	}
	return 0;
}

// ASCII case-insensitive prefix test.
static int starts_with( const char* text, size_t length, const char* prefix ) {
	size_t index;

	// letter by letter, both lowered.
	for( index = 0; prefix[ index ]; ++index ) {
		// past the end counts as no match.
		char letter = index < length ? text[ index ] : '\0';
		char wanted = prefix[ index ];
		if( letter >= 'A' && letter <= 'Z' )
			letter = (char)( letter - 'A' + 'a' );
		if( wanted >= 'A' && wanted <= 'Z' )
			wanted = (char)( wanted - 'A' + 'a' );
		if( letter != wanted )
			return 0;
	}
	return 1;
}

static int is_blank( char letter ) {
	return letter == ' ' || letter == '\t';
}

size_t livesplit_ws_request_key( const char* request, size_t length, const char** key ) {
	static const char header[] = "sec-websocket-key:";
	size_t            line     = 0;

	// each header line; the name is case-insensitive.
	while( line < length ) {
		// where the line ends.
		size_t end = line;
		while( end < length && request[ end ] != '\n' )
			++end;

		// the key is the rest of the line, trimmed.
		if( starts_with( request + line, end - line, header ) ) {
			// past the header's name.
			size_t from = line + sizeof( header ) - 1;
			size_t to   = end;

			while( from < to && is_blank( request[ from ] ) )
				++from;

			while( to > from && ( request[ to - 1 ] == '\r' || is_blank( request[ to - 1 ] ) ) )
				--to;
			*key = request + from;
			return to - from;
		}
		line = end + 1;
	}
	return 0;
}

size_t livesplit_ws_handshake( const char* key, size_t key_length, char* out, size_t size ) {
	// RFC 6455 section 1.3: the accept value is base64( SHA-1( key + GUID ) ).
	static const char guid[] = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
	uint8_t           joined[ 128 ];
	uint8_t           digest[ 20 ];
	char              accept[ 29 ];
	int               written;

	// sha1( ) takes 119 bytes at most.
	const int key_fits = key && key_length > 0 && key_length + sizeof( guid ) - 1 <= 119;

	if( !key_fits || !out || size == 0 )
		return 0;

	// hash the two joined, and print it into the answer.
	memcpy( joined, key, key_length );
	memcpy( joined + key_length, guid, sizeof( guid ) - 1 );
	sha1( joined, key_length + sizeof( guid ) - 1, digest );
	base64_digest( digest, accept );

	written = snprintf( out, size,
	                    "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: "
	                    "Upgrade\r\nSec-WebSocket-Accept: %s\r\n\r\n",
	                    accept );
	if( written < 0 || (size_t)written >= size ) {
		out[ 0 ] = '\0';
		return 0;
	}
	return (size_t)written;
}

size_t livesplit_ws_frame( int32_t opcode, const void* payload, size_t length, uint8_t* out, size_t size ) {
	// commands are short: a 7-bit or 16-bit length is all the bridge sends.
	const size_t head = length < 126 ? 2 : 4;

	if( !out || length > 0xFFFF || head + length > size )
		return 0;
	out[ 0 ] = (uint8_t)( 0x80 | ( opcode & 0x0F ) );  // FIN, one frame per message

	// the length, then the payload unmasked: a server never masks.

	if( length < 126 ) {
		out[ 1 ] = (uint8_t)length;
	}
	else {
		out[ 1 ] = 126;
		out[ 2 ] = (uint8_t)( length >> 8 );
		out[ 3 ] = (uint8_t)length;
	}
	if( length > 0 )
		memcpy( out + head, payload, length );
	return head + length;
}

size_t livesplit_ws_read_frame( const uint8_t* data, size_t length, int32_t* opcode, uint8_t* payload, size_t capacity,
                                size_t* payload_length ) {
	size_t   head = 2;
	uint64_t size;
	size_t   index;

	if( length < 2 )
		return 0;
	// a client always masks its frames (RFC 6455 section 5.1).
	if( !( data[ 1 ] & 0x80 ) )
		return (size_t)-1;

	// the length: 7 bits, or the 16 that follow.
	size = data[ 1 ] & 0x7F;
	if( size == 126 ) {
		if( length < 4 )
			return 0;
		size = (uint64_t)data[ 2 ] << 8 | data[ 3 ];
		head = 4;
	}
	else if( size == 127 ) {
		// LiveSplit One's answers are tiny; anything this large is refused.
		return (size_t)-1;
	}
	if( size > 0x10000 )
		return (size_t)-1;
	if( length < head + 4 + (size_t)size )
		return 0;

	// four mask bytes follow, then the payload XORed with them.
	*opcode         = data[ 0 ] & 0x0F;
	*payload_length = (size_t)size;
	for( index = 0; index < (size_t)size && index < capacity; ++index )
		payload[ index ] = data[ head + 4 + index ] ^ data[ head + index % 4 ];
	return head + 4 + (size_t)size;
}
