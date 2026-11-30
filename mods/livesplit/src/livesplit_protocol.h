#pragma once

// the bytes the LiveSplit bridge sends, as pure functions the tests check
// byte for byte (tests/test_livesplit.cpp):
// - LiveSplit's Server component (Control > Start TCP Server, port 16834 by
//   default): one text command per line, e.g. "starttimer\r\n".
// - LiveSplit One's server connection: LiveSplit One is a WebSocket client
//   that connects to us, so the bridge is a small WebSocket server sending
//   JSON commands, e.g. {"command":"start"}.
// Every function writes into the caller's buffer, never allocates, returns
// the bytes written and 0 when the buffer is too small.

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// which program the bridge talks to.
typedef int32_t livesplit_flavour_t;
#define LIVESPLIT_SERVER 0  // LiveSplit's TCP server: text lines
#define LIVESPLIT_ONE    1  // LiveSplit One: JSON in WebSocket text frames

// what the bridge asks LiveSplit to do.
typedef int32_t livesplit_command_t;
#define LIVESPLIT_START           0  // start the timer
#define LIVESPLIT_SPLIT           1  // split (the last split ends the run)
#define LIVESPLIT_RESET           2  // reset the timer
#define LIVESPLIT_INIT_GAME_TIME  3  // switch on game time for this run
#define LIVESPLIT_SET_GAME_TIME   4  // set game time to the given time
#define LIVESPLIT_PAUSE_GAME_TIME 5  // stop LiveSplit's own game time clock: the client's ticks drive it

// a time as LiveSplit parses it, "H:MM:SS.mmm" (e.g. "0:01:05.433"), from
// a tick count, rounded to the nearest millisecond. Negative times are 0.
size_t livesplit_format_time( int32_t ticks, float interval_per_tick, char* out, size_t size );

// one command's message: a text line ending in "\r\n" for LIVESPLIT_SERVER,
// a JSON object for LIVESPLIT_ONE (frame it with livesplit_ws_frame). ticks
// and interval_per_tick are read by LIVESPLIT_SET_GAME_TIME only. The text
// is zero-terminated; the count excludes the zero.
size_t livesplit_message( livesplit_flavour_t flavour, livesplit_command_t command, int32_t ticks, float interval_per_tick, char* out, size_t size );

// ---- WebSocket (RFC 6455), the server side only ----------------------------

// the length of a complete HTTP request head (through "\r\n\r\n"); 0 while
// more is needed.
size_t livesplit_ws_request_length( const char* request, size_t length );

// the Sec-WebSocket-Key header's value in a request head; 0 when missing.
size_t livesplit_ws_request_key( const char* request, size_t length, const char** key );

// the handshake answer for a key: "HTTP/1.1 101 Switching Protocols" with
// its Sec-WebSocket-Accept header.
size_t livesplit_ws_handshake( const char* key, size_t key_length, char* out, size_t size );

// one unmasked frame from the server, with this opcode and payload.
#define LIVESPLIT_WS_TEXT  0x1
#define LIVESPLIT_WS_CLOSE 0x8
#define LIVESPLIT_WS_PING  0x9
#define LIVESPLIT_WS_PONG  0xA
size_t livesplit_ws_frame( int32_t opcode, const void* payload, size_t length, uint8_t* out, size_t size );

// reads one frame from the client (masked, as RFC 6455 requires): the bytes
// it spans, 0 while more is needed, or (size_t)-1 when it is malformed or
// longer than 64 KiB. The unmasked payload is copied into payload, cut to
// capacity; *payload_length is its full length.
size_t livesplit_ws_read_frame( const uint8_t* data, size_t length, int32_t* opcode, uint8_t* payload, size_t capacity, size_t* payload_length );

#ifdef __cplusplus
}
#endif
